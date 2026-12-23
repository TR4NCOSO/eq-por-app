#include "../src/audio.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <psapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

#pragma pack(push, 1)
struct WavHeader {
    char riff[4] = {'R','I','F','F'};
    std::uint32_t size = 36;
    char wave[4] = {'W','A','V','E'};
    char fmt[4] = {'f','m','t',' '};
    std::uint32_t fmtSize = 16;
    std::uint16_t format = 3, channels = 2;
    std::uint32_t rate = 48000, byteRate = 384000;
    std::uint16_t align = 8, bits = 32;
    char data[4] = {'d','a','t','a'};
    std::uint32_t bytes = 0;
};
#pragma pack(pop)
static_assert(sizeof(WavHeader) == 44, "canonical float WAV header");

struct Stereo { float l = 0, r = 0; };
constexpr unsigned kRate = 48000;
constexpr double kAmplitude = 0.0031622776601683794; // -50 dBFS
constexpr unsigned kDurationSeconds = 9;
constexpr std::size_t kCapacityFrames = std::size_t(kRate) * kDurationSeconds;

static std::wstring trim(std::wstring value) {
    const auto first = value.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return {};
    const auto last = value.find_last_not_of(L" \t\r\n");
    return value.substr(first, last - first + 1);
}

struct DeviceMap {
    std::array<std::wstring, 4> sources{}; // Spotify, Discord, Game, System render IDs
    std::array<std::wstring, 2> busRender{}; // B1, B2 virtual cable render IDs
    std::array<std::wstring, 2> busCapture{}; // paired B1, B2 consumer capture IDs
    std::array<std::wstring, 2> microphones{}; // optional mic captures, both or neither
    std::array<std::wstring, 2> physicalRender{}; // optional A1/A2 physical render endpoints
    bool hasPhysicalOutputs = false;
};

static bool readMap(const fs::path& path, DeviceMap& map, std::wstring& error) {
    std::wifstream in(path);
    if (!in) { error = L"Cannot open EQ driver map: " + path.wstring(); return false; }
    std::vector<std::wstring> rows;
    std::wstring line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (!line.empty() && line[0] != L'#') rows.push_back(line);
    }
    static const wchar_t* keys[] = {L"Spotify", L"Discord", L"Game", L"System",
        L"B1Render", L"B2Render", L"B1Capture", L"B2Capture", L"Mic1", L"Mic2",
        L"A1Render", L"A2Render"};
    std::array<std::wstring, 12> values{};
    bool labelled = false;
    for (const auto& row : rows) labelled |= row.find(L'=') != std::wstring::npos;
    if (labelled) {
        if (rows.size() != 8 && rows.size() != 10 && rows.size() != 12) {
            error = L"Audio map needs 8 required entries, with optional paired mic and/or A1/A2 render entries"; return false;
        }
        for (const auto& row : rows) {
            const auto equals = row.find(L'=');
            if (equals == std::wstring::npos) { error = L"Do not mix labelled and positional map rows"; return false; }
            const auto key = trim(row.substr(0, equals));
            const auto value = trim(row.substr(equals + 1));
            auto found = std::find_if(std::begin(keys), std::end(keys), [&](const wchar_t* k) { return key == k; });
            if (found == std::end(keys) || value.empty()) { error = L"Unknown key or empty endpoint ID in EQ driver map"; return false; }
            const auto index = std::size_t(found - std::begin(keys));
            if (!values[index].empty()) { error = L"Duplicate EQ driver map key: " + key; return false; }
            values[index] = value;
        }
        for (std::size_t i = 0; i < 8; ++i) if (values[i].empty()) {
            error = L"Missing required EQ driver map key: " + std::wstring(keys[i]); return false;
        }
        if (values[8].empty() != values[9].empty()) {
            error = L"Optional microphones must be supplied as both Mic1 and Mic2"; return false;
        }
        if (values[10].empty() != values[11].empty()) {
            error = L"Optional physical outputs must be supplied as both A1Render and A2Render"; return false;
        }
    } else {
        if (rows.size() != 8 && rows.size() != 10) {
            error = L"Positional maps support 8 required IDs, or 10 including two microphones; use labels for physical outputs"; return false;
        }
        for (std::size_t i = 0; i < rows.size(); ++i) values[i] = rows[i];
    }
    std::copy_n(values.begin(), 4, map.sources.begin());
    std::copy_n(values.begin() + 4, 2, map.busRender.begin());
    std::copy_n(values.begin() + 6, 2, map.busCapture.begin());
    map.microphones = {values[8], values[9]};
    map.physicalRender = {values[10], values[11]};
    map.hasPhysicalOutputs = !values[10].empty();
    return true;
}

static std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), int(text.size()), result.data(), size, nullptr, nullptr);
    return result;
}
static std::string jsonEscape(const std::wstring& text) {
    const auto bytes = utf8(text);
    std::string result;
    for (unsigned char c : bytes) {
        if (c == '\\' || c == '"') { result.push_back('\\'); result.push_back(char(c)); }
        else if (c >= 32) result.push_back(char(c));
    }
    return result;
}

static bool writeWav(const fs::path& path, const Stereo* samples, std::size_t frames) {
    WavHeader header;
    if (frames > 0xFFFFFFFFu / sizeof(Stereo)) return false;
    header.bytes = static_cast<std::uint32_t>(frames * sizeof(Stereo));
    header.size = 36 + header.bytes;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(&header), sizeof(header));
    if (frames) out.write(reinterpret_cast<const char*>(samples), header.bytes);
    return bool(out);
}

class ToneRender {
    std::wstring id_;
    double hz_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<long> result_{S_OK};
    std::atomic<std::uint64_t> frames_{0};
public:
    ToneRender(std::wstring id, double hz) : id_(std::move(id)), hz_(hz) {}
    bool start() {
        auto ready = std::make_shared<std::promise<bool>>();
        auto future = ready->get_future();
        thread_ = std::thread([this, ready] {
            HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (FAILED(co)) { result_ = co; ready->set_value(false); return; }
            ComPtr<IMMDeviceEnumerator> enumerator;
            ComPtr<IMMDevice> device;
            ComPtr<IAudioClient> client;
            ComPtr<IAudioRenderClient> render;
            HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
            if (SUCCEEDED(hr)) hr = enumerator->GetDevice(id_.c_str(), &device);
            if (SUCCEEDED(hr)) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
            WAVEFORMATEX format{WAVE_FORMAT_IEEE_FLOAT, 2, kRate, kRate * 8, 8, 32, 0};
            const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            if (SUCCEEDED(hr)) hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 200000, 0, &format, nullptr);
            UINT capacity = 0;
            if (SUCCEEDED(hr)) hr = client->GetBufferSize(&capacity);
            HANDLE event = nullptr;
            if (SUCCEEDED(hr)) { event = CreateEventW(nullptr, FALSE, FALSE, nullptr); if (!event) hr = HRESULT_FROM_WIN32(GetLastError()); }
            if (SUCCEEDED(hr)) hr = client->SetEventHandle(event);
            if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&render));
            if (SUCCEEDED(hr)) hr = client->Start();
            result_ = hr;
            ready->set_value(SUCCEEDED(hr));
            if (SUCCEEDED(hr)) {
                double phase = 0;
                const double phaseStep = 6.283185307179586 * hz_ / kRate;
                while (!stop_.load(std::memory_order_acquire)) {
                    const DWORD wait = WaitForSingleObject(event, 100);
                    if (wait == WAIT_FAILED) { result_ = HRESULT_FROM_WIN32(GetLastError()); break; }
                    if (wait != WAIT_OBJECT_0) continue;
                    UINT padding = 0;
                    hr = client->GetCurrentPadding(&padding);
                    if (FAILED(hr)) { result_ = hr; break; }
                    const UINT count = capacity - padding;
                    if (!count) continue;
                    BYTE* raw = nullptr;
                    hr = render->GetBuffer(count, &raw);
                    if (FAILED(hr)) { result_ = hr; break; }
                    auto* samples = reinterpret_cast<Stereo*>(raw);
                    for (UINT i = 0; i < count; ++i) {
                        const float value = static_cast<float>(kAmplitude * std::sin(phase));
                        samples[i] = {value, value};
                        phase += phaseStep;
                        if (phase >= 6.283185307179586) phase -= 6.283185307179586;
                    }
                    hr = render->ReleaseBuffer(count, 0);
                    if (FAILED(hr)) { result_ = hr; break; }
                    frames_.fetch_add(count, std::memory_order_relaxed);
                }
                client->Stop();
            }
            if (event) CloseHandle(event);
            CoUninitialize();
        });
        return future.get();
    }
    void stop() { stop_.store(true, std::memory_order_release); if (thread_.joinable()) thread_.join(); }
    ~ToneRender() { stop(); }
    long result() const { return result_.load(); }
    std::uint64_t frames() const { return frames_.load(); }
};

class BusCapture {
    std::wstring id_;
    bool loopback_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<long> result_{S_OK};
    std::atomic<std::size_t> frames_{0};
    std::atomic<std::uint64_t> overflows_{0};
    std::vector<Stereo> samples_ = std::vector<Stereo>(kCapacityFrames);
public:
    explicit BusCapture(std::wstring id, bool loopback = false) : id_(std::move(id)), loopback_(loopback) {}
    bool start() {
        auto ready = std::make_shared<std::promise<bool>>();
        auto future = ready->get_future();
        thread_ = std::thread([this, ready] {
            HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (FAILED(co)) { result_ = co; ready->set_value(false); return; }
            ComPtr<IMMDeviceEnumerator> enumerator;
            ComPtr<IMMDevice> device;
            ComPtr<IAudioClient> client;
            ComPtr<IAudioCaptureClient> capture;
            HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
            if (SUCCEEDED(hr)) hr = enumerator->GetDevice(id_.c_str(), &device);
            if (SUCCEEDED(hr)) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
            WAVEFORMATEX format{WAVE_FORMAT_IEEE_FLOAT, 2, kRate, kRate * 8, 8, 32, 0};
            const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY | (loopback_ ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0);
            if (SUCCEEDED(hr)) hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 200000, 0, &format, nullptr);
            UINT capacity = 0;
            if (SUCCEEDED(hr)) hr = client->GetBufferSize(&capacity);
            HANDLE event = nullptr;
            if (SUCCEEDED(hr)) { event = CreateEventW(nullptr, FALSE, FALSE, nullptr); if (!event) hr = HRESULT_FROM_WIN32(GetLastError()); }
            if (SUCCEEDED(hr)) hr = client->SetEventHandle(event);
            if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&capture));
            if (SUCCEEDED(hr)) hr = client->Start();
            result_ = hr;
            ready->set_value(SUCCEEDED(hr));
            if (SUCCEEDED(hr)) {
                while (!stop_.load(std::memory_order_acquire)) {
                    const DWORD wait = WaitForSingleObject(event, 100);
                    if (wait == WAIT_FAILED) { result_ = HRESULT_FROM_WIN32(GetLastError()); break; }
                    if (wait != WAIT_OBJECT_0) continue;
                    UINT packet = 0;
                    hr = capture->GetNextPacketSize(&packet);
                    while (SUCCEEDED(hr) && packet) {
                        BYTE* raw = nullptr;
                        UINT count = 0;
                        DWORD flagsRead = 0;
                        hr = capture->GetBuffer(&raw, &count, &flagsRead, nullptr, nullptr);
                        if (FAILED(hr)) break;
                        const auto start = frames_.load(std::memory_order_relaxed);
                        const auto writable = start < samples_.size() ? std::min<std::size_t>(count, samples_.size() - start) : 0;
                        if (flagsRead & AUDCLNT_BUFFERFLAGS_SILENT) {
                            std::fill_n(samples_.data() + start, writable, Stereo{});
                        } else if (writable) {
                            const auto* source = reinterpret_cast<const Stereo*>(raw);
                            std::copy_n(source, writable, samples_.data() + start);
                        }
                        if (writable < count) overflows_.fetch_add(count - writable, std::memory_order_relaxed);
                        frames_.fetch_add(count, std::memory_order_relaxed);
                        capture->ReleaseBuffer(count);
                        hr = capture->GetNextPacketSize(&packet);
                    }
                    if (FAILED(hr)) { result_ = hr; break; }
                }
                client->Stop();
            }
            if (event) CloseHandle(event);
            CoUninitialize();
        });
        return future.get();
    }
    void stop() { stop_.store(true, std::memory_order_release); if (thread_.joinable()) thread_.join(); }
    ~BusCapture() { stop(); }
    long result() const { return result_.load(); }
    std::size_t frames() const { return std::min(frames_.load(), samples_.size()); }
    std::uint64_t overflows() const { return overflows_.load(); }
    const Stereo* data() const { return samples_.data(); }
};

struct ExactDeviceSet {
    std::array<eq::Endpoint, 4> sources, sourceCapture;
    std::array<eq::Endpoint, 2> busRender;
    std::array<eq::Endpoint, 2> busCapture;
    std::array<eq::Endpoint, 2> microphones;
    bool hasMicrophones = false;
    std::array<eq::Endpoint, 2> physicalRender;
    bool hasPhysicalOutputs = false;
};

static bool resolveMap(const DeviceMap& map, ExactDeviceSet& resolved, std::wstring& error) {
    const auto endpoints = eq::enumerate();
    std::set<std::wstring> used;
    auto one = [&](const std::wstring& id, bool capture, eq::Endpoint& result) {
        auto it = std::find_if(endpoints.begin(), endpoints.end(), [&](const auto& e) { return e.id == id; });
        if (it == endpoints.end() || it->capture != capture || !used.insert(id).second) return false;
        result = *it;
        return true;
    };
    for (std::size_t i = 0; i < 4; ++i) {
        if (!one(map.sources[i], false, resolved.sources[i]) || resolved.sources[i].eqPair != i+1) {
            error = L"Expected an active EQ source render endpoint"; return false;
        }
        const auto matches = [&](const auto& e) { return e.capture && e.eqPair == i+1; };
        const auto capture = std::find_if(endpoints.begin(), endpoints.end(), matches);
        if (std::count_if(endpoints.begin(), endpoints.end(), matches) != 1 ||
            !one(capture->id, true, resolved.sourceCapture[i])) {
            error = L"Expected one active EQ source capture endpoint"; return false;
        }
    }
    for (std::size_t i = 0; i < 2; ++i) {
        if (!one(map.busRender[i], false, resolved.busRender[i]) || resolved.busRender[i].eqPair != i+5 ||
            !one(map.busCapture[i], true, resolved.busCapture[i]) || resolved.busCapture[i].eqPair != i+5) {
            error = L"Expected an active EQ B1/B2 render and capture pair"; return false;
        }
    }
    resolved.hasMicrophones = !map.microphones[0].empty();
    if (resolved.hasMicrophones) for (std::size_t i = 0; i < 2; ++i) if (!one(map.microphones[i], true, resolved.microphones[i])) {
        error = L"Optional microphone capture ID is absent, duplicated, or not a capture endpoint"; return false;
    }
    resolved.hasPhysicalOutputs = map.hasPhysicalOutputs;
    static const wchar_t* physicalNames[] = {
        L"Alto-falantes (MCHOSE V9 Pro 2)", L"Alto-falantes (HyperX Cloud Alpha S Game)"
    };
    if (resolved.hasPhysicalOutputs) for (std::size_t i = 0; i < 2; ++i) {
        if (!one(map.physicalRender[i], false, resolved.physicalRender[i])) {
            error = L"A1/A2 physical render ID is absent, duplicated, or not a render endpoint"; return false;
        }
        const auto& endpoint = resolved.physicalRender[i];
        if (endpoint.name != physicalNames[i] || endpoint.name.find(L"Virtual Audio Cable") != std::wstring::npos ||
            endpoint.instanceId.empty()) {
            error = L"A1/A2 render endpoints must match the exact active physical MCHOSE and HyperX Game names"; return false;
        }
    }
    return true;
}

static double amplitudeAt(const BusCapture& capture, std::size_t start, std::size_t count, double hz) {
    constexpr std::size_t settleFrames = kRate / 4;
    if (start + count > capture.frames() || count <= settleFrames + 4096) return 0;
    // RBJ band-pass with unity peak at center frequency, calculated once before
    // processing this segment. The three-second analysis window tolerates small
    // resampling drift; the narrow bandwidth rejects the other separated tones.
    const double omega = 6.283185307179586 * hz / kRate;
    const double cosine = std::cos(omega);
    const double alpha = std::sin(omega) / (2.0 * 30.0);
    const double a0 = 1.0 + alpha;
    const double b0 = alpha / a0, b2 = -alpha / a0;
    const double a1 = -2.0 * cosine / a0, a2 = (1.0 - alpha) / a0;
    double z1 = 0, z2 = 0, sumSquares = 0;
    std::size_t measured = 0;
    const Stereo* samples = capture.data() + start;
    for (std::size_t i = 0; i < count; ++i) {
        const double x = (double(samples[i].l) + samples[i].r) * 0.5;
        const double y = b0 * x + z1;
        z1 = -a1 * y + z2;
        z2 = b2 * x - a2 * y;
        if (i >= settleFrames) { sumSquares += y * y; ++measured; }
    }
    return measured ? std::sqrt(2.0 * sumSquares / measured) : 0;
}

static bool writeReport(const fs::path& path, const ExactDeviceSet& devices,
                        const std::array<std::array<double, 4>, 2>& baseline,
                        const std::array<std::array<double, 4>, 2>& equalized,
                        const std::array<std::size_t, 2>& capturedFrames,
                        const std::array<std::uint64_t, 2>& captureOverflows,
                        const std::array<std::uint64_t, 4>& sourceFrames,
                        const std::array<long, 4>& sourceResults,
                        const eq::Metrics& metrics,
                        const std::array<long, 2>& consumerResults,
                        bool pass, bool hasMics, bool hasPhysicalOutputs, const std::wstring& engineStatus) {
    const wchar_t* sourceNames[] = {L"Spotify", L"Discord", L"Game", L"System"};
    const wchar_t* busNames[] = {L"B1", L"B2"};
    const int frequencies[] = {250, 1000, 4000, 8000};
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << std::fixed << std::setprecision(8) << "{\n  \"verified\": " << (pass ? "true" : "false") << ",\n"
        << "  \"engine_status\": \"" << jsonEscape(engineStatus) << "\",\n"
        << "  \"sample_rate_hz\": 48000,\n  \"tone_level_dbfs\": -50,\n"
        << "  \"baseline_seconds\": 4,\n  \"eq_seconds\": 4,\n"
        << "  \"measurement_method\": \"RBJ band-pass, Q=30, unity center peak; discard first 0.25 s; amplitude=sqrt(2*mean(y^2))\",\n"
        << "  \"eq_change\": \"Spotify source graphic band 250 Hz set to -12 dB\",\n"
        << "  \"source_render_endpoints\": [\n";
    for (int i = 0; i < 4; ++i) {
        const auto& e = devices.sources[i];
        out << "    {\"role\": \"" << jsonEscape(sourceNames[i]) << "\", \"id\": \"" << jsonEscape(e.id)
            << "\", \"name\": \"" << jsonEscape(e.name) << "\", \"mix_rate_hz\": " << e.rate
            << ", \"channels\": " << e.channels << ", \"instance_id\": \"" << jsonEscape(e.instanceId)
            << "\", \"frames\": " << sourceFrames[i]
            << ", \"hresult\": " << sourceResults[i] << "}" << (i == 3 ? "\n" : ",\n");
    }
    out << "  ],\n  \"bus_endpoints\": [\n";
    for (int i = 0; i < 2; ++i) {
        const auto& r = devices.busRender[i]; const auto& c = devices.busCapture[i];
        out << "    {\"bus\": \"" << jsonEscape(busNames[i]) << "\", \"render_id\": \"" << jsonEscape(r.id)
            << "\", \"render_name\": \"" << jsonEscape(r.name) << "\", \"render_instance_id\": \"" << jsonEscape(r.instanceId)
            << "\", \"capture_id\": \"" << jsonEscape(c.id)
            << "\", \"capture_name\": \"" << jsonEscape(c.name) << "\", \"capture_instance_id\": \"" << jsonEscape(c.instanceId)
            << "\", \"captured_frames\": " << capturedFrames[i]
            << ", \"capture_overflow_frames\": " << captureOverflows[i] << ", \"capture_hresult\": " << consumerResults[i]
            << "}" << (i == 1 ? "\n" : ",\n");
    }
    out << "  ],\n  \"optional_microphones\": {\"configured\": " << (hasMics ? "true" : "false") << ", \"pcm_saved\": false";
    if (hasMics) out << ", \"mic1_id\": \"" << jsonEscape(devices.microphones[0].id)
                    << "\", \"mic1_name\": \"" << jsonEscape(devices.microphones[0].name)
                    << "\", \"mic2_id\": \"" << jsonEscape(devices.microphones[1].id)
                    << "\", \"mic2_name\": \"" << jsonEscape(devices.microphones[1].name)
                    << "\", \"mic1_frames\": " << metrics.capturedFrames[0]
                    << ", \"mic2_frames\": " << metrics.capturedFrames[1];
    out << "},\n";
    if (hasPhysicalOutputs) {
        out << "  \"physical_outputs\": [\n";
        const wchar_t* physicalRoles[] = {L"A1", L"A2"};
        for (int i = 0; i < 2; ++i) {
            const auto& e = devices.physicalRender[i];
            out << "    {\"role\": \"" << jsonEscape(physicalRoles[i]) << "\", \"id\": \"" << jsonEscape(e.id)
                << "\", \"name\": \"" << jsonEscape(e.name) << "\", \"rendered_frames\": " << metrics.renderedFrames[i]
                << "}" << (i == 1 ? "\n" : ",\n");
        }
        out << "  ],\n";
    }
    out << "  \"matrix\": {\n";
    for (int b = 0; b < 2; ++b) {
        out << "    \"" << jsonEscape(busNames[b]) << "\": {\"baseline_narrowband_amplitude\": {";
        for (int s = 0; s < 4; ++s) out << (s ? ", " : "") << "\"" << jsonEscape(sourceNames[s]) << "_" << frequencies[s] << "Hz\": " << baseline[b][s];
        out << "}, \"eq_narrowband_amplitude\": {";
        for (int s = 0; s < 4; ++s) out << (s ? ", " : "") << "\"" << jsonEscape(sourceNames[s]) << "_" << frequencies[s] << "Hz\": " << equalized[b][s];
        out << "}, \"eq_to_baseline_ratio\": {";
        for (int s = 0; s < 4; ++s) out << (s ? ", " : "") << "\"" << jsonEscape(sourceNames[s]) << "\": "
            << (baseline[b][s] > 1e-12 ? equalized[b][s] / baseline[b][s] : 0);
        out << "}}" << (b == 1 ? "\n" : ",\n");
    }
    out << "  },\n  \"audio_metrics\": {\"blocks\": " << metrics.blocks << ", \"inputs_mask\": " << metrics.inputsMask
        << ", \"outputs_mask\": " << metrics.outputsMask << ", \"dsp_us_max\": " << metrics.dspUs
        << ", \"dsp_p999_budget_percent\": " << metrics.dspP999BudgetPercent
        << ", \"dsp_max_budget_percent\": " << metrics.dspMaxBudgetPercent
        << ", \"b1_rendered_frames\": " << metrics.renderedFrames[3]
        << ", \"b2_rendered_frames\": " << metrics.renderedFrames[4]
        << ", \"underruns\": " << metrics.underruns << ", \"overruns\": " << metrics.overruns
        << ", \"discontinuities\": " << metrics.discontinuities
        << ", \"first_packet_discontinuity_mask\": " << metrics.startupDiscontinuityMask
        << ", \"discontinuities_after_first_packet\": " << metrics.runtimeDiscontinuities << "},\n"
        << "  \"limits\": \"WASAPI virtual cable loopback and consumer capture verify the matrix. Physical render-buffer frame counters do not validate physical-device acoustic output. Microphone monitoring is disabled and microphone PCM is never written. Raw discontinuity flags are retained; first-packet flags are reported separately from flags after capture has begun.\"\n}\n";
    return bool(out);
}

// Exercise live updates on the same WASAPI engine used by the mixer. The
// three physical destinations are measured by loopback; B1/B2 by real capture.
static double routeTone(const Stereo* data, unsigned count, double frequency) {
    // A narrow projection distinguishes the known test tone from ambient sounds
    // or other apps in a physical device's shared mix.
    double amplitude = 0;
    for (int offset=-6;offset<=6;offset+=2) {
        double re=0,im=0;
        const double step=6.283185307179586*(frequency+offset)/kRate;
        for (unsigned i=0;i<count;i++) {
            const double sample=(data[i].l+data[i].r)*0.5;
            const double window=0.5-0.5*std::cos(6.283185307179586*i/count);
            re+=sample*window*std::cos(step*i);
            im+=sample*window*std::sin(step*i);
        }
        amplitude=std::max(amplitude,4*std::hypot(re,im)/count);
    }
    return amplitude;
}
static int testRouteSwitches() {
    const auto endpoints = eq::enumerate();
    eq::Connections connections;
    std::array<std::unique_ptr<BusCapture>, eq::Buses> consumers;
    const wchar_t* physical[] = {L"Alto-falantes (MCHOSE V9 Pro 2)",
        L"Alto-falantes (HyperX Cloud Alpha S Game)", L"Headset Earphone (HyperX Cloud Alpha S Chat)"};
    for (int b = 0; b < eq::Buses; ++b) {
        const auto render = std::find_if(endpoints.begin(), endpoints.end(), [&](const auto& e) {
            return !e.capture && (b < 3 ? e.name == physical[b] : e.eqLine == unsigned(b + 2));
        });
        if (render == endpoints.end()) { std::wcerr << L"Missing render for bus " << b << L"\n"; return 20; }
        connections.output[b] = render->id;
        if (b < 3) {
            consumers[b] = std::make_unique<BusCapture>(render->id, true);
        } else {
            const auto capture = std::find_if(endpoints.begin(), endpoints.end(), [&](const auto& e) {
                return e.capture && render->eqPair && e.eqPair == render->eqPair;
            });
            if (capture == endpoints.end()) { std::wcerr << L"Missing capture for bus " << b << L"\n"; return 21; }
            consumers[b] = std::make_unique<BusCapture>(capture->id);
        }
        if (!consumers[b]->start()) {
            std::wcerr << L"Consumer failed for bus " << b << L" HRESULT 0x" << std::hex << consumers[b]->result() << L"\n";
            if (b >= 3 || consumers[b]->result() != AUDCLNT_E_DEVICE_IN_USE) return 22;
            consumers[b].reset();
            connections.output[b].clear();
        }
    }
    constexpr double hz = 1733;
    std::vector<Stereo> tone(9u * kRate);
    for (std::size_t i = 0; i < tone.size(); ++i) {
        const float v = float(kAmplitude * std::sin(6.283185307179586 * hz * double(i) / kRate));
        tone[i] = {v,v};
    }
    const fs::path wav = L"validation/route-switch-tone.wav";
    eq::Audio audio;
    if (!writeWav(wav,tone.data(),tone.size()) || !audio.play(wav.wstring())) return 23;
    eq::Settings settings;
    settings.source[7].send.fill(true);
    eq::prepare(settings);
    if (!audio.start(connections,settings)) return 24;
    const auto ready = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!audio.running() && std::chrono::steady_clock::now() < ready) Sleep(10);
    if (!audio.running()) return 25;
    const char* busNames[] = {"A1","A2","A3","B1","B2"};
    std::ofstream report("validation/route-switch-live.csv");
    report << "phase,A1,A2,A3,B1,B2\n";
    using Levels = std::array<double,eq::Buses>;
    auto measure = [&](const std::string& phase) {
        Sleep(280);
        std::array<std::size_t, eq::Buses> starts{};
        for (int b=0;b<eq::Buses;b++) if (consumers[b]) starts[b] = consumers[b]->frames();
        Sleep(280);
        Levels levels{};
        report << phase;
        for (int b=0;b<eq::Buses;b++) {
            if (!consumers[b]) { report << ",device-in-use"; continue; }
            const auto count = consumers[b]->frames() - starts[b];
            levels[b] = count < kRate/5 ? -1. : routeTone(consumers[b]->data()+starts[b],kRate/5,hz);
            report << ',' << levels[b];
        }
        report << '\n';
        return levels;
    };
    auto baseline = measure("all-on");
    bool pass = true;
    unsigned expectedMask = 0;
    for(int b=0;b<eq::Buses;b++)if(consumers[b]){pass &= baseline[b]>0.00005;expectedMask |= 1u<<b;}
    auto check = [&](const Levels& levels,int off) {
        for (int b=0;b<eq::Buses;b++) {
            if (!consumers[b]) continue;
            if (b == off) pass &= levels[b]>=0 && levels[b] < baseline[b]*0.03;
            else pass &= levels[b] > baseline[b]*0.65 && levels[b] < baseline[b]*1.35;
        }
    };
    for (int off = 0; off < eq::Buses; ++off) {
        settings.source[7].send.fill(true);
        settings.source[7].send[off] = false;
        audio.update(settings);
        check(measure(std::string(busNames[off])+"-send-off"),off);
    }
    settings.source[7].send.fill(true);
    for (int off = 0; off < eq::Buses; ++off) {
        for(auto& bus : settings.bus) bus.mute=false;
        settings.bus[off].mute = true;
        audio.update(settings);
        check(measure(std::string(busNames[off])+"-master-muted"),off);
    }
    for(auto& bus : settings.bus) bus.mute=false;
    audio.update(settings);
    check(measure("all-restored"),-1);
    pass &= audio.running() && audio.metrics().outputsMask == expectedMask;
    for (const auto& consumer:consumers) if(consumer) pass &= consumer->result()==S_OK && consumer->overflows()==0;
    std::cout << (pass ? "PASS" : "FAIL") << " WASAPI sends and masters on available destinations (validation/route-switch-live.csv)\n";
    return pass ? 0 : 26;
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && std::wstring(argv[1]) == L"--route-switches") {
        if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return 4;
        const int result = testRouteSwitches();
        CoUninitialize();
        return result;
    }
    if (argc != 2) { std::wcerr << L"Usage: virtual_matrix_bench.exe <map.txt>\n"; return 2; }
    const fs::path mapPath(argv[1]);
    DeviceMap map;
    std::wstring error;
    if (!readMap(mapPath, map, error)) { std::wcerr << error << L"\n"; return 3; }
    HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(co)) { std::wcerr << L"CoInitializeEx failed 0x" << std::hex << co << L"\n"; return 4; }
    ExactDeviceSet devices{};
    if (!resolveMap(map, devices, error)) { std::wcerr << error << L"\n"; CoUninitialize(); return 5; }
    const double freqs[] = {250, 1000, 4000, 8000};
    std::array<std::unique_ptr<ToneRender>, 4> sources;
    for (int i = 0; i < 4; ++i) {
        sources[i] = std::make_unique<ToneRender>(devices.sources[i].id, freqs[i]);
        if (!sources[i]->start()) {
            std::wcerr << L"Source render failed: " << devices.sources[i].name << L" HRESULT 0x" << std::hex << sources[i]->result() << L"\n";
            CoUninitialize(); return 6;
        }
    }
    std::array<std::unique_ptr<BusCapture>, 2> consumers;
    for (int b = 0; b < 2; ++b) {
        consumers[b] = std::make_unique<BusCapture>(devices.busCapture[b].id);
        if (!consumers[b]->start()) {
            std::wcerr << L"B1/B2 consumer capture failed: " << devices.busCapture[b].name << L" HRESULT 0x" << std::hex << consumers[b]->result() << L"\n";
            CoUninitialize(); return 7;
        }
    }
    eq::Connections connections;
    for (int i = 0; i < 4; ++i) connections.input[3 + i] = devices.sourceCapture[i].id;
    connections.output[3] = devices.busRender[0].id;
    connections.output[4] = devices.busRender[1].id;
    if (devices.hasPhysicalOutputs) {
        connections.output[0] = devices.physicalRender[0].id;
        connections.output[1] = devices.physicalRender[1].id;
    }
    if (devices.hasMicrophones) {
        connections.input[0] = devices.microphones[0].id;
        connections.input[1] = devices.microphones[1].id;
    }
    eq::Settings settings;
    if (devices.hasMicrophones) {
        settings.source[0].send.fill(false);
        settings.source[1].send.fill(false);
    }
    settings.source[3].send[4] = true; // Spotify -> B2
    settings.source[4].send[4] = true; // Discord -> B2
    settings.source[5].send[3] = true; settings.source[5].send[4] = true; // Game -> B1+B2
    settings.source[6].send[3] = true; // System -> B1
    if (devices.hasPhysicalOutputs) {
        for (int source = 3; source <= 6; ++source) {
            settings.source[source].send[0] = true;
            settings.source[source].send[1] = true;
        }
    }
    eq::prepare(settings);
    eq::Audio audio;
    if (!audio.start(connections, settings)) { std::wcerr << L"Audio.start failed: " << audio.status() << L"\n"; CoUninitialize(); return 8; }
    const auto readyDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!audio.running() && std::chrono::steady_clock::now() < readyDeadline) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (!audio.running()) { std::wcerr << L"Audio engine did not start: " << audio.status() << L"\n"; audio.stop(); CoUninitialize(); return 9; }
    eq::Metrics metrics;
    const std::array<std::size_t, 2> engineFrameAtStart = {consumers[0]->frames(), consumers[1]->frames()};
    const auto baselineStart = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - baselineStart < std::chrono::seconds(4)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(40)); metrics = audio.metrics();
    }
    const std::array<std::size_t, 2> equalizedStart = {consumers[0]->frames(), consumers[1]->frames()};
    settings.source[3].eq[3] = -12.f;
    eq::prepare(settings);
    if (!audio.update(settings)) { std::wcerr << L"Audio.update queue full"; audio.stop(); CoUninitialize(); return 10; }
    const auto eqStart = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - eqStart < std::chrono::seconds(4)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(40)); metrics = audio.metrics();
    }
    metrics = audio.metrics();
    const bool engineSurvived = audio.running();
    const std::wstring engineStatus = audio.status();
    audio.stop();
    for (auto& source : sources) source->stop();
    for (auto& consumer : consumers) consumer->stop();
    std::array<std::size_t, 2> frameCounts{};
    std::array<std::uint64_t, 2> captureOverflows{};
    std::array<long, 2> consumerResults{};
    std::array<std::array<double, 4>, 2> baseAmplitude{}, eqAmplitude{};
    constexpr std::size_t measureFrames = 3u * kRate;
    for (int b = 0; b < 2; ++b) {
        frameCounts[b] = consumers[b]->frames();
        captureOverflows[b] = consumers[b]->overflows();
        consumerResults[b] = consumers[b]->result();
        const auto baseAt = std::min(engineFrameAtStart[b] + kRate, frameCounts[b]);
        const auto eqAt = std::min(equalizedStart[b] + kRate, frameCounts[b]);
        for (int s = 0; s < 4; ++s) {
            baseAmplitude[b][s] = amplitudeAt(*consumers[b], baseAt, measureFrames, freqs[s]);
            eqAmplitude[b][s] = amplitudeAt(*consumers[b], eqAt, measureFrames, freqs[s]);
        }
        writeWav(fs::path(devices.hasPhysicalOutputs
                    ? (b == 0 ? L"validation/physical-matrix-b1.wav" : L"validation/physical-matrix-b2.wav")
                    : (b == 0 ? L"validation/matrix-b1.wav" : L"validation/matrix-b2.wav")),
                 consumers[b]->data(), frameCounts[b]);
    }
    std::array<std::uint64_t, 4> sourceFrames{};
    std::array<long, 4> sourceResults{};
    bool sourceRenderOkay = true;
    for (int i = 0; i < 4; ++i) {
        sourceFrames[i] = sources[i]->frames(); sourceResults[i] = sources[i]->result();
        sourceRenderOkay &= sourceResults[i] == S_OK && sourceFrames[i] > 0;
    }
    const double presentThreshold = 0.0005;
    const double absentThreshold = 0.00025;
    bool matrixOkay =
        baseAmplitude[0][0] < absentThreshold && baseAmplitude[0][1] < absentThreshold &&
        baseAmplitude[0][2] > presentThreshold && baseAmplitude[0][3] > presentThreshold &&
        baseAmplitude[1][0] > presentThreshold && baseAmplitude[1][1] > presentThreshold &&
        baseAmplitude[1][2] > presentThreshold && baseAmplitude[1][3] < absentThreshold &&
        eqAmplitude[0][0] < absentThreshold && eqAmplitude[0][1] < absentThreshold &&
        eqAmplitude[0][2] > presentThreshold && eqAmplitude[0][3] > presentThreshold &&
        eqAmplitude[1][0] > presentThreshold && eqAmplitude[1][1] > presentThreshold &&
        eqAmplitude[1][2] > presentThreshold && eqAmplitude[1][3] < absentThreshold;
    const double spotifyRatio = baseAmplitude[1][0] > 1e-12 ? eqAmplitude[1][0] / baseAmplitude[1][0] : 0;
    const bool spotifyEqOkay = spotifyRatio >= 0.18 && spotifyRatio <= 0.35;
    const bool unaffectedOkay =
        baseAmplitude[1][1] > 1e-12 && std::fabs(eqAmplitude[1][1] / baseAmplitude[1][1] - 1) <= .15 &&
        baseAmplitude[1][2] > 1e-12 && std::fabs(eqAmplitude[1][2] / baseAmplitude[1][2] - 1) <= .15 &&
        baseAmplitude[0][2] > 1e-12 && std::fabs(eqAmplitude[0][2] / baseAmplitude[0][2] - 1) <= .15 &&
        baseAmplitude[0][3] > 1e-12 && std::fabs(eqAmplitude[0][3] / baseAmplitude[0][3] - 1) <= .15;
    const unsigned requiredInputMask = devices.hasMicrophones ? (0x78u | 0x03u) : 0x78u;
    unsigned initialFlagCount = 0;
    for (unsigned mask = metrics.startupDiscontinuityMask; mask; mask >>= 1) initialFlagCount += mask & 1u;
    const unsigned requiredOutputMask = devices.hasPhysicalOutputs ? 0x1bu : 0x18u;
    const bool physicalRenderOkay = !devices.hasPhysicalOutputs ||
        (metrics.renderedFrames[0] > 0 && metrics.renderedFrames[1] > 0);
    const bool streamsOkay = engineSurvived && (metrics.inputsMask & requiredInputMask) == requiredInputMask &&
        (metrics.outputsMask & requiredOutputMask) == requiredOutputMask && metrics.blocks > 0 &&
        metrics.capturedFrames[3] && metrics.capturedFrames[4] && metrics.capturedFrames[5] && metrics.capturedFrames[6] &&
        (!devices.hasMicrophones || (metrics.capturedFrames[0] && metrics.capturedFrames[1])) &&
        consumers[0]->result() == S_OK && consumers[1]->result() == S_OK &&
        metrics.renderedFrames[3] > 0 && metrics.renderedFrames[4] > 0 && physicalRenderOkay && sourceRenderOkay &&
        frameCounts[0] >= 7u * kRate && frameCounts[1] >= 7u * kRate &&
        !captureOverflows[0] && !captureOverflows[1] &&
        metrics.underruns == 0 && metrics.overruns == 0 && metrics.runtimeDiscontinuities == 0 &&
        metrics.discontinuities == initialFlagCount;
    const bool pass = matrixOkay && spotifyEqOkay && unaffectedOkay && streamsOkay;
    std::array<std::size_t, 2> savedFrames = frameCounts;
    const wchar_t* reportPath = devices.hasPhysicalOutputs
        ? L"validation/physical-matrix-bench.json" : L"validation/virtual-matrix-bench.json";
    if (!writeReport(reportPath, devices, baseAmplitude, eqAmplitude,
            savedFrames, captureOverflows, sourceFrames, sourceResults, metrics, consumerResults, pass,
            devices.hasMicrophones, devices.hasPhysicalOutputs, engineStatus)) {
        std::wcerr << L"Failed writing " << reportPath << L"\n"; CoUninitialize(); return 11;
    }
    if (!pass) {
        std::wcerr << L"Audio matrix verification failed; see " << reportPath << L"\n";
        CoUninitialize(); return 12;
    }
    std::wcout << L"Audio matrix verified; see " << reportPath << L"\n";
    CoUninitialize();
    return 0;
}
