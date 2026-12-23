#include "../src/audio.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <audioclientactivationparams.h>
#include <psapi.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

static const char* stageName(int stage);
static void writeBenchStage(const char* phase, const char* detail = "");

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
static_assert(sizeof(WavHeader) == 44, "canonical WAV header must be 44 bytes");

struct Sample { float l, r; };

static bool writeWav(const fs::path& path, const std::vector<Sample>& samples) {
    WavHeader h;
    h.bytes = static_cast<std::uint32_t>(samples.size() * sizeof(Sample));
    h.size = 36 + h.bytes;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(&h), sizeof(h));
    if (!samples.empty()) out.write(reinterpret_cast<const char*>(samples.data()), h.bytes);
    return static_cast<bool>(out);
}

static bool readWav(const fs::path& path, std::vector<Sample>& samples) {
    std::ifstream in(path, std::ios::binary);
    WavHeader h;
    in.read(reinterpret_cast<char*>(&h), sizeof(h));
    if (!in || std::string(h.riff, 4) != "RIFF" || std::string(h.wave, 4) != "WAVE" ||
        h.format != 3 || h.channels != 2 || h.rate != 48000 || h.bits != 32 ||
        h.align != 8 || h.bytes % sizeof(Sample) != 0) return false;
    samples.resize(h.bytes / sizeof(Sample));
    if (!samples.empty()) in.read(reinterpret_cast<char*>(samples.data()), h.bytes);
    return static_cast<bool>(in);
}

static double toneAmplitude(const std::vector<Sample>& samples, int hz, double skipSeconds = .25) {
    const std::size_t begin = std::min(samples.size(), static_cast<std::size_t>(skipSeconds * 48000));
    const std::size_t n = samples.size() - begin;
    if (n < 4800) return 0;
    double re = 0, im = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double phase = 6.283185307179586 * hz * i / 48000.0;
        const double x = (static_cast<double>(samples[begin + i].l) + samples[begin + i].r) * .5;
        re += x * std::cos(phase);
        im -= x * std::sin(phase);
    }
    return 2.0 * std::hypot(re, im) / n;
}

static std::vector<float> makeMarker(std::size_t frames, std::uint32_t seed, double amplitude) {
    std::vector<float> marker(frames);
    std::uint32_t state = seed;
    for (std::size_t i = 0; i < frames; ++i) {
        if ((i & 3u) == 0) {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
        }
        marker[i] = (state & 1u) ? static_cast<float>(amplitude) : -static_cast<float>(amplitude);
    }
    return marker;
}

struct MatchResult { int lag = -1; double gain = 0; };

static MatchResult findMarkerMatch(const std::vector<Sample>& capture,
                                   const std::vector<float>& marker,
                                   bool allowNegativeLag = false) {
    constexpr std::size_t first = 4000, last = 28000, step = 4;
    if (marker.size() <= last || capture.size() <= last) return {};
    double energy = 0;
    for (std::size_t i = first; i < last; i += step) energy += double(marker[i]) * marker[i];
    if (energy <= 0) return {};
    auto score = [&](int lag) {
        const long long captureStart = static_cast<long long>(lag) + static_cast<long long>(first);
        const long long captureEnd = static_cast<long long>(lag) + static_cast<long long>(last);
        if (captureStart < 0 || captureEnd >= static_cast<long long>(capture.size())) return 0.0;
        double dot = 0;
        for (std::size_t i = first; i < last; i += step) {
            const auto& sample = capture[static_cast<std::size_t>(lag) + i];
            const double side = (double(sample.l) - sample.r) * .5;
            dot += side * marker[i];
        }
        return dot / energy;
    };
    MatchResult best;
    double bestAbs = 0;
    const int firstLag = allowNegativeLag ? -48000 : 0;
    for (int lag = firstLag; lag <= 48000; lag += 4) {
        const double gain = score(lag);
        if (std::fabs(gain) > bestAbs) { best = {lag, gain}; bestAbs = std::fabs(gain); }
    }
    const int coarse = best.lag;
    for (int lag = std::max(0, coarse - 3); lag <= coarse + 3; ++lag) {
        const double gain = score(lag);
        if (std::fabs(gain) > bestAbs) { best = {lag, gain}; bestAbs = std::fabs(gain); }
    }
    return best;
}

static bool finiteNonzero(const std::vector<Sample>& samples, double& peak) {
    peak = 0;
    bool nonzero = false;
    for (const auto& s : samples) {
        if (!std::isfinite(s.l) || !std::isfinite(s.r)) return false;
        peak = std::max(peak, static_cast<double>(std::max(std::fabs(s.l), std::fabs(s.r))));
        nonzero |= s.l != 0 || s.r != 0;
    }
    return nonzero;
}

static std::string jsonEscape(const std::wstring& value);

static std::vector<eq::Endpoint> exactDevices(const std::vector<eq::Endpoint>& endpoints,
                                              const std::wstring& name, bool capture) {
    std::vector<eq::Endpoint> matches;
    for (const auto& e : endpoints)
        if (e.capture == capture && e.name == name) matches.push_back(e);
    return matches;
}

static bool runCaptureValidation(const std::vector<eq::Endpoint>& endpoints,
                                 const std::wstring& outputId,
                                 const std::wstring& outputName) {
    const std::wstring micNames[] = {L"Microfone (MCHOSE V9 Pro 2)", L"Microfone (4- HD-II)"};
    auto mic0 = exactDevices(endpoints, micNames[0], true);
    auto mic1 = exactDevices(endpoints, micNames[1], true);
    if (mic0.size() != 1 || mic1.size() != 1 || mic0[0].id == mic1[0].id) {
        std::wcerr << L"Capture endpoints must each exact-match one distinct present endpoint. Matches: "
                   << mic0.size() << L", " << mic1.size() << L". Present capture endpoints:\n";
        for (const auto& e : endpoints) if (e.capture) std::wcerr << L"  " << e.name << L"\n";
        return false;
    }
    eq::Audio audio;
    eq::Connections connections;
    connections.input[0] = mic0[0].id;
    connections.input[1] = mic1[0].id;
    connections.output[0] = outputId;
    eq::Settings settings;
    settings.source[0].monitor = false;
    settings.source[1].monitor = false;
    for (auto& source : settings.source) source.send.fill(false);
    eq::prepare(settings);
    if (!audio.start(connections, settings)) {
        std::wcerr << L"Dual-microphone Audio.start failed: " << audio.status() << L"\n";
        return false;
    }
    const auto startupDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!audio.running() && std::chrono::steady_clock::now() < startupDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (!audio.running()) {
        std::wcerr << L"Dual-microphone engine did not start: " << audio.status() << L"\n";
        audio.stop();
        return false;
    }
    eq::Metrics metrics;
    const auto begin = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - begin < std::chrono::seconds(5)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        metrics = audio.metrics();
    }
    metrics = audio.metrics();
    const std::wstring status = audio.status();
    audio.stop();
    std::ofstream report("validation/capture-device-bench.json", std::ios::binary | std::ios::trunc);
    report << std::fixed << std::setprecision(8)
        << "{\n  \"capture_0_name\": \"" << jsonEscape(mic0[0].name) << "\",\n"
        << "  \"capture_1_name\": \"" << jsonEscape(mic1[0].name) << "\",\n"
        << "  \"silent_output_name\": \"" << jsonEscape(outputName) << "\",\n"
        << "  \"inputs_mask\": " << metrics.inputsMask << ",\n"
        << "  \"capture_0_frames\": " << metrics.capturedFrames[0] << ",\n"
        << "  \"capture_1_frames\": " << metrics.capturedFrames[1] << ",\n"
        << "  \"blocks\": " << metrics.blocks << ",\n"
        << "  \"dsp_p999_budget_percent\": " << metrics.dspP999BudgetPercent << ",\n"
        << "  \"dsp_max_budget_percent\": " << metrics.dspMaxBudgetPercent << ",\n"
        << "  \"engine_status\": \"" << jsonEscape(status) << "\",\n"
        << "  \"mic_monitoring\": false,\n  \"mic_output_sends\": false,\n"
        << "  \"microphone_pcm_written\": false\n}\n";
    report.close();
    const bool passed = report && (metrics.inputsMask & 3u) == 3u &&
        metrics.capturedFrames[0] > 0 && metrics.capturedFrames[1] > 0 && metrics.blocks > 0;
    if (!passed) std::wcerr << L"Dual-microphone capture validation failed; inspect validation/capture-device-bench.json\n";
    return passed;
}

class LoopbackCapture {
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<long> result_{S_OK};
    std::atomic<int> stage_{0};
    std::vector<Sample> samples_;
public:
    bool start(const std::wstring& endpointId) { return startImpl(endpointId, 0); }
    bool startCapture(const std::wstring& endpointId) { return startImpl(endpointId, 0, false); }
    bool startProcess(DWORD processId) { return startImpl({}, processId); }
private:
    bool startImpl(const std::wstring& endpointId, DWORD processId, bool loopback = true) {
        auto ready = std::make_shared<std::promise<bool>>();
        auto future = ready->get_future();
        worker_ = std::thread([this, endpointId, processId, ready, loopback] {
            HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (FAILED(co)) { result_ = co; ready->set_value(false); return; }
            stage_ = 1;
            ComPtr<IMMDeviceEnumerator> en;
            ComPtr<IMMDevice> device;
            ComPtr<IAudioClient> client;
            ComPtr<IAudioCaptureClient> capture;
            HRESULT hr = S_OK;
            if (processId) {
                HANDLE activated = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                if (!activated) hr = HRESULT_FROM_WIN32(GetLastError());
                class ActivationHandler final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject {
                    std::atomic<ULONG> refs_{1};
                    HANDLE ready_;
                    std::atomic<int>* stage_;
                    HRESULT result_ = E_PENDING;
                    ComPtr<IAudioClient> client_;
                public:
                    explicit ActivationHandler(HANDLE ready, std::atomic<int>* stage) : ready_(ready), stage_(stage) {}
                    ~ActivationHandler() { if (ready_) CloseHandle(ready_); }
                    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
                        if (!out) return E_POINTER;
                        if (iid == __uuidof(IUnknown) || iid == __uuidof(IActivateAudioInterfaceCompletionHandler)) {
                            *out = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
                            AddRef(); return S_OK;
                        }
                        if (iid == __uuidof(IAgileObject)) { *out = static_cast<IAgileObject*>(this); AddRef(); return S_OK; }
                        *out = nullptr; return E_NOINTERFACE;
                    }
                    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
                    ULONG STDMETHODCALLTYPE Release() override {
                        const ULONG left = --refs_; if (!left) delete this; return left;
                    }
                    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) override {
                        *stage_ = 3;
                        ComPtr<IUnknown> activatedInterface;
                        HRESULT activationResult = E_PENDING;
                        const HRESULT callResult = op->GetActivateResult(&activationResult, &activatedInterface);
                        result_ = FAILED(callResult) ? callResult : activationResult;
                        if (SUCCEEDED(result_)) result_ = activatedInterface.As(&client_);
                        if (SUCCEEDED(result_)) *stage_ = 4;
                        SetEvent(ready_);
                        return S_OK;
                    }
                    HRESULT result() const { return result_; }
                    ComPtr<IAudioClient> client() const { return client_; }
                };
                if (SUCCEEDED(hr)) {
                    stage_ = 2;
                    AUDIOCLIENT_ACTIVATION_PARAMS params{};
                    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
                    params.ProcessLoopbackParams.TargetProcessId = processId;
                    params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
                    PROPVARIANT prop; PropVariantInit(&prop);
                    prop.vt = VT_BLOB;
                    prop.blob.cbSize = sizeof(params);
                    prop.blob.pBlobData = static_cast<BYTE*>(CoTaskMemAlloc(sizeof(params)));
                    bool handlerOwnsEvent = false;
                    if (!prop.blob.pBlobData) hr = E_OUTOFMEMORY;
                    else {
                        memcpy(prop.blob.pBlobData, &params, sizeof(params));
                        auto* completion = new (std::nothrow) ActivationHandler(activated, &stage_);
                        if (!completion) hr = E_OUTOFMEMORY;
                        else {
                            handlerOwnsEvent = true;
                            ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
                            hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
                                __uuidof(IAudioClient), &prop, completion, &operation);
                            if (SUCCEEDED(hr) && WaitForSingleObject(activated, 5000) == WAIT_OBJECT_0) {
                                hr = completion->result();
                                if (SUCCEEDED(hr)) client = completion->client();
                            } else if (SUCCEEDED(hr)) hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
                            completion->Release();
                        }
                    }
                    PropVariantClear(&prop);
                    if (!handlerOwnsEvent && activated) CloseHandle(activated);
                }
            } else {
                hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      IID_PPV_ARGS(&en));
                if (SUCCEEDED(hr)) hr = en->GetDevice(endpointId.c_str(), &device);
                if (SUCCEEDED(hr)) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
            }
            WAVEFORMATEX format{WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 48000 * 8, 8, 32, 0};
            const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | (loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0) |
                AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            if (SUCCEEDED(hr)) { stage_ = 5; hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags,
                processId ? 0 : 200000, 0, &format, nullptr); }
            HANDLE event = nullptr;
            if (SUCCEEDED(hr)) {
                stage_ = 6;
                event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
                if (!event) hr = HRESULT_FROM_WIN32(GetLastError());
            }
            if (SUCCEEDED(hr)) { stage_ = 7; hr = client->SetEventHandle(event); }
            if (SUCCEEDED(hr)) { stage_ = 8; hr = client->GetService(IID_PPV_ARGS(&capture)); }
            if (SUCCEEDED(hr)) { stage_ = 9; hr = client->Start(); }
            if (SUCCEEDED(hr)) stage_ = 10;
            result_ = hr;
            ready->set_value(SUCCEEDED(hr));
            if (SUCCEEDED(hr)) {
                while (!stop_.load(std::memory_order_acquire)) {
                    const DWORD wait = WaitForSingleObject(event, 100);
                    if (wait == WAIT_FAILED) { result_ = HRESULT_FROM_WIN32(GetLastError()); break; }
                    if (wait != WAIT_OBJECT_0) continue;
                    UINT32 packet = 0;
                    hr = capture->GetNextPacketSize(&packet);
                    while (SUCCEEDED(hr) && packet) {
                        BYTE* data = nullptr;
                        UINT32 frames = 0;
                        DWORD flagsRead = 0;
                        hr = capture->GetBuffer(&data, &frames, &flagsRead, nullptr, nullptr);
                        if (FAILED(hr)) break;
                        if (flagsRead & AUDCLNT_BUFFERFLAGS_SILENT) {
                            samples_.insert(samples_.end(), frames, Sample{0, 0});
                        } else {
                            auto* values = reinterpret_cast<const Sample*>(data);
                            samples_.insert(samples_.end(), values, values + frames);
                        }
                        capture->ReleaseBuffer(frames);
                        hr = capture->GetNextPacketSize(&packet);
                    }
                    if (FAILED(hr)) { result_ = hr; break; }
                }
                client->Stop();
            }
            if (event) CloseHandle(event);
            CoUninitialize();
        });
        std::atomic<bool> observerStop{false};
        std::thread observer([this, &observerStop] {
            int previous = -1;
            while (!observerStop.load(std::memory_order_acquire)) {
                const int current = stage_.load(std::memory_order_acquire);
                if (current != previous) {
                    writeBenchStage("process_loopback.start", stageName(current));
                    previous = current;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        });
        const bool started = future.get();
        observerStop.store(true, std::memory_order_release);
        if (observer.joinable()) observer.join();
        writeBenchStage("process_loopback.start.complete", started ? "ready" : stageName(stage_.load()));
        return started;
    }
public:
    void stop() {
        writeBenchStage("process_loopback.stop.begin");
        stop_.store(true, std::memory_order_release);
        if (worker_.joinable()) worker_.join();
        writeBenchStage("process_loopback.stop.complete");
    }
    ~LoopbackCapture() { stop(); }
    const std::vector<Sample>& samples() const { return samples_; }
    long result() const { return result_.load(); }
    int stage() const { return stage_.load(); }
};

static const char* stageName(int stage) {
    switch (stage) {
    case 1: return "COM_initialized";
    case 2: return "ActivateAudioInterfaceAsync";
    case 3: return "activation_callback_GetActivateResult";
    case 4: return "activation_interface_ready";
    case 5: return "IAudioClient_Initialize";
    case 6: return "CreateEvent";
    case 7: return "SetEventHandle";
    case 8: return "GetService";
    case 9: return "IAudioClient_Start";
    case 10: return "capturing";
    default: return "not_started";
    }
}

static std::mutex stageFileMutex;
static void writeBenchStage(const char* phase, const char* detail) {
    std::lock_guard<std::mutex> lock(stageFileMutex);
    std::ofstream out("validation/bench-stage.txt", std::ios::binary | std::ios::trunc);
    if (!out) return;
    out << phase << '\n' << detail << '\n' << GetTickCount64() << '\n';
    out.flush();
}

static std::string utf8(const std::wstring& value) {
    if (value.empty()) return {};
    const int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return "";
    std::string out(static_cast<std::size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), out.data(), bytes, nullptr, nullptr);
    return out;
}
static std::string jsonEscape(const std::wstring& value) {
    const std::string encoded = utf8(value);
    std::string out;
    for (unsigned char c : encoded) {
        if (c == '\\' || c == '"') { out.push_back('\\'); out.push_back(static_cast<char>(c)); }
        else if (c >= 32) out.push_back(static_cast<char>(c));
    }
    return out;
}

static bool processTimes(FILETIME& kernel, FILETIME& user) {
    FILETIME creation{}, exit{};
    return GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user) != FALSE;
}
static std::uint64_t fileTime(const FILETIME& t) {
    ULARGE_INTEGER value{}; value.LowPart = t.dwLowDateTime; value.HighPart = t.dwHighDateTime; return value.QuadPart;
}

static bool runProcessOnlyBench(const std::wstring& deviceName) {
    writeBenchStage("process_only.begin");
    const auto endpoints = eq::enumerate();
    const auto matches = exactDevices(endpoints, deviceName, false);
    if (matches.size() != 1) {
        std::wcerr << L"Exact output name must resolve to one present endpoint; matches=" << matches.size() << L"\n";
        for (const auto& e : endpoints) if (!e.capture) std::wcerr << L"  " << e.name << L"\n";
        return false;
    }
    fs::create_directories(L"validation");
    constexpr double amplitude = 0.0005011872336272722;
    std::vector<Sample> source(6u * 48000u);
    const auto marker = makeMarker(source.size(), 0x13579BDFu, amplitude);
    const auto wrongMarker = makeMarker(source.size(), 0xA5A5A5A5u, amplitude);
    for (std::size_t i = 0; i < source.size(); ++i) {
        const double t = double(i) / 48000.0;
        const float tone = static_cast<float>(amplitude *
            (std::sin(6.283185307179586 * 500 * t) + std::sin(6.283185307179586 * 4000 * t)));
        source[i] = {tone + marker[i], tone - marker[i]};
    }
    if (!writeWav(L"validation/bench-input.wav", source)) return false;
    writeBenchStage("process_loopback.start.call");
    LoopbackCapture processLoopback;
    if (!processLoopback.startProcess(GetCurrentProcessId())) {
        std::ofstream failed("validation/process-output-bench.json", std::ios::trunc);
        failed << "{\n  \"process_loopback_initialized\": false,\n  \"hresult\": " << processLoopback.result()
               << ",\n  \"stage\": \"" << stageName(processLoopback.stage()) << "\"\n}\n";
        return false;
    }
    eq::Audio audio;
    writeBenchStage("audio.play.begin");
    if (!audio.play(L"validation/bench-input.wav")) { processLoopback.stop(); return false; }
    writeBenchStage("audio.play.complete");
    eq::Connections connections;
    connections.output[0] = matches[0].id;
    eq::Settings settings;
    settings.source[7].send[0] = true;
    settings.source[7].send[4] = true;
    eq::prepare(settings);
    writeBenchStage("audio.start.begin");
    if (!audio.start(connections, settings)) { processLoopback.stop(); return false; }
    writeBenchStage("audio.start.complete");
    const auto startupDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    writeBenchStage("audio.running.wait");
    while (!audio.running() && std::chrono::steady_clock::now() < startupDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    writeBenchStage("audio.running.ready", audio.running() ? "true" : "false");
    writeBenchStage("audio.record.begin");
    if (!audio.running() || !audio.record(L"validation/internal-bus.wav", 4)) {
        audio.stop(); processLoopback.stop(); return false;
    }
    writeBenchStage("capture.window.begin");
    eq::Metrics metrics;
    const auto begin = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - begin < std::chrono::seconds(5)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        metrics = audio.metrics();
    }
    metrics = audio.metrics();
    const bool runningAtEnd = audio.running();
    writeBenchStage("audio.stop.begin");
    audio.stop();
    writeBenchStage("audio.stop.complete");
    processLoopback.stop();
    writeBenchStage("capture.analysis.begin");
    if (!writeWav(L"validation/process-only-loopback.wav", processLoopback.samples())) return false;
    std::vector<Sample> internal, captured;
    const bool internalOk = readWav(L"validation/internal-bus.wav", internal);
    const bool captureOk = readWav(L"validation/process-only-loopback.wav", captured);
    double internalPeak = 0, capturePeak = 0;
    const bool internalSignal = internalOk && finiteNonzero(internal, internalPeak);
    const bool captureSignal = captureOk && finiteNonzero(captured, capturePeak);
    const auto internalMatch = internalSignal ? findMarkerMatch(internal, marker, true) : MatchResult{};
    const auto internalWrong = internalSignal ? findMarkerMatch(internal, wrongMarker, true) : MatchResult{};
    const auto processMatch = captureSignal ? findMarkerMatch(captured, marker) : MatchResult{};
    const auto processWrong = captureSignal ? findMarkerMatch(captured, wrongMarker) : MatchResult{};
    const double internalRatio = internalMatch.gain / std::max(std::fabs(internalWrong.gain), 1e-12);
    const double processRatio = processMatch.gain / std::max(std::fabs(processWrong.gain), 1e-12);
    const bool internalPass = internalMatch.gain > 0 && internalRatio > 6;
    const bool processPass = processMatch.gain > 0 && processRatio > 6;
    std::ofstream report("validation/process-output-bench.json", std::ios::binary | std::ios::trunc);
    report << std::fixed << std::setprecision(8)
        << "{\n  \"device\": \"" << jsonEscape(matches[0].name) << "\",\n"
        << "  \"duration_seconds\": 5,\n  \"blocks\": " << metrics.blocks << ",\n"
        << "  \"dsp_p999_budget_percent\": " << metrics.dspP999BudgetPercent << ",\n"
        << "  \"dsp_max_budget_percent\": " << metrics.dspMaxBudgetPercent << ",\n"
        << "  \"process_loopback_initialized\": true,\n"
        << "  \"process_loopback_stage\": \"" << stageName(processLoopback.stage()) << "\",\n"
        << "  \"process_loopback_hresult\": " << processLoopback.result() << ",\n"
        << "  \"process_loopback_frames\": " << captured.size() << ",\n"
        << "  \"process_loopback_finite_nonzero\": " << (captureSignal ? "true" : "false") << ",\n"
        << "  \"process_marker_gain\": " << processMatch.gain << ",\n"
        << "  \"process_wrong_seed_gain\": " << processWrong.gain << ",\n"
        << "  \"process_marker_ratio\": " << processRatio << ",\n"
        << "  \"process_marker_verified\": " << (processPass ? "true" : "false") << ",\n"
        << "  \"internal_marker_gain\": " << internalMatch.gain << ",\n"
        << "  \"internal_marker_ratio\": " << internalRatio << ",\n"
        << "  \"internal_marker_verified\": " << (internalPass ? "true" : "false") << ",\n"
        << "  \"engine_survived_capture\": " << (runningAtEnd ? "true" : "false") << ",\n"
        << "  \"fifo_underruns\": " << metrics.underruns << ",\n"
        << "  \"fifo_overruns\": " << metrics.overruns << ",\n"
        << "  \"discontinuities\": " << metrics.discontinuities << ",\n"
        << "  \"limits\": \"Process loopback isolates this app's rendered stream, not the physical endpoint mix or acoustic latency.\"\n}\n";
    report.close();
    writeBenchStage("report.complete", report ? "written" : "write_failed");
    return report && metrics.blocks > 0 && runningAtEnd && internalPass && processPass &&
        captureSignal && metrics.underruns == 0 && metrics.overruns == 0 && metrics.discontinuities == 0;
}

static bool runEngineOnlyBench(const std::wstring& deviceName) {
    writeBenchStage("engine_only.begin");
    const auto endpoints = eq::enumerate();
    const auto matches = exactDevices(endpoints, deviceName, false);
    if (matches.size() != 1) {
        std::wcerr << L"Exact output name must resolve to one present endpoint; matches=" << matches.size() << L"\n";
        return false;
    }
    fs::create_directories(L"validation");
    constexpr double amplitude = 0.0005011872336272722;
    std::vector<Sample> source(6u * 48000u);
    const auto marker = makeMarker(source.size(), 0x13579BDFu, amplitude);
    const auto wrongMarker = makeMarker(source.size(), 0xA5A5A5A5u, amplitude);
    for (std::size_t i = 0; i < source.size(); ++i) {
        const double t = double(i) / 48000.0;
        const float tone = static_cast<float>(amplitude *
            (std::sin(6.283185307179586 * 500 * t) + std::sin(6.283185307179586 * 4000 * t)));
        source[i] = {tone + marker[i], tone - marker[i]};
    }
    if (!writeWav(L"validation/bench-input.wav", source)) return false;
    eq::Audio audio;
    writeBenchStage("audio.play.begin");
    if (!audio.play(L"validation/bench-input.wav")) return false;
    writeBenchStage("audio.play.complete");
    eq::Connections connections;
    connections.output[0] = matches[0].id;
    eq::Settings settings;
    settings.source[7].send[0] = true;
    settings.source[7].send[4] = true;
    eq::prepare(settings);
    writeBenchStage("audio.start.begin");
    if (!audio.start(connections, settings)) return false;
    writeBenchStage("audio.start.complete");
    const auto startupDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    writeBenchStage("audio.running.wait");
    while (!audio.running() && std::chrono::steady_clock::now() < startupDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const bool runningReady = audio.running();
    writeBenchStage("audio.running.ready", runningReady ? "true" : "false");
    if (!runningReady) { audio.stop(); return false; }
    writeBenchStage("audio.record.begin");
    if (!audio.record(L"validation/engine-internal-bus.wav", 4)) { audio.stop(); return false; }
    writeBenchStage("capture.window.begin");
    const auto begin = std::chrono::steady_clock::now();
    eq::Metrics metrics;
    bool levelUpdateSent = false;
    while (std::chrono::steady_clock::now() - begin < std::chrono::seconds(5)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        if (!levelUpdateSent && std::chrono::steady_clock::now() - begin >= std::chrono::seconds(2)) {
            settings.source[7].db = -6.0f;
            eq::prepare(settings);
            writeBenchStage("audio.update.begin", "source7_db=-6dB");
            levelUpdateSent = audio.update(settings);
            writeBenchStage("audio.update.complete", levelUpdateSent ? "published" : "failed");
        }
        metrics = audio.metrics();
    }
    metrics = audio.metrics();
    const bool engineSurvived = audio.running();
    const std::wstring status = audio.status();
    writeBenchStage("audio.stop.begin");
    audio.stop();
    writeBenchStage("audio.stop.complete");
    writeBenchStage("capture.analysis.begin");
    std::vector<Sample> internal;
    const bool readOk = readWav(L"validation/engine-internal-bus.wav", internal);
    double peak = 0;
    const bool signal = readOk && finiteNonzero(internal, peak);
    const auto match = signal ? findMarkerMatch(internal, marker, true) : MatchResult{};
    const auto wrong = signal ? findMarkerMatch(internal, wrongMarker, true) : MatchResult{};
    const double ratio = match.gain / std::max(std::fabs(wrong.gain), 1e-12);
    const bool markerVerified = match.gain > 0 && ratio > 6.0;
    auto stereoRms = [&](std::size_t firstFrame, std::size_t lastFrame) {
        if (lastFrame > internal.size() || firstFrame >= lastFrame) return 0.0;
        double energy = 0;
        for (std::size_t i = firstFrame; i < lastFrame; ++i)
            energy += (double(internal[i].l) * internal[i].l + double(internal[i].r) * internal[i].r) * .5;
        return std::sqrt(energy / double(lastFrame - firstFrame));
    };
    const double rmsBefore = stereoRms(48000, 84000);  // 1.0–1.75 s, before the published update
    const double rmsAfter = stereoRms(144000, 180000); // 3.0–3.75 s, after the update settles
    const double rmsRatio = rmsAfter / std::max(rmsBefore, 1e-12);
    const bool rmsUpdateVerified = levelUpdateSent && rmsBefore > 0 && rmsRatio >= .48 && rmsRatio <= .52;
    std::ofstream report("validation/engine-output-bench.json", std::ios::binary | std::ios::trunc);
    report << std::fixed << std::setprecision(8)
        << "{\n  \"mode\": \"engine_only\",\n"
        << "  \"device\": \"" << jsonEscape(matches[0].name) << "\",\n"
        << "  \"duration_seconds\": 5,\n"
        << "  \"process_loopback_used\": false,\n  \"physical_loopback_used\": false,\n"
        << "  \"microphone_capture_used\": false,\n"
        << "  \"rendered_frames_output_0\": " << metrics.renderedFrames[0] << ",\n"
        << "  \"blocks\": " << metrics.blocks << ",\n"
        << "  \"dsp_p999_budget_percent\": " << metrics.dspP999BudgetPercent << ",\n"
        << "  \"dsp_max_budget_percent\": " << metrics.dspMaxBudgetPercent << ",\n"
        << "  \"internal_bus_frames\": " << internal.size() << ",\n"
        << "  \"internal_bus_finite_nonzero\": " << (signal ? "true" : "false") << ",\n"
        << "  \"internal_bus_peak\": " << peak << ",\n"
        << "  \"internal_marker_gain\": " << match.gain << ",\n"
        << "  \"internal_wrong_seed_gain\": " << wrong.gain << ",\n"
        << "  \"internal_marker_ratio\": " << ratio << ",\n"
        << "  \"internal_marker_verified\": " << (markerVerified ? "true" : "false") << ",\n"
        << "  \"level_update_sent\": " << (levelUpdateSent ? "true" : "false") << ",\n"
        << "  \"rms_before_update\": " << rmsBefore << ",\n"
        << "  \"rms_after_update\": " << rmsAfter << ",\n"
        << "  \"rms_ratio_after_before\": " << rmsRatio << ",\n"
        << "  \"rms_ratio_expected_for_minus_6db\": 0.50118723,\n"
        << "  \"level_update_verified\": " << (rmsUpdateVerified ? "true" : "false") << ",\n"
        << "  \"engine_survived_capture\": " << (engineSurvived ? "true" : "false") << ",\n"
        << "  \"engine_status\": \"" << jsonEscape(status) << "\",\n"
        << "  \"fifo_underruns\": " << metrics.underruns << ",\n"
        << "  \"fifo_overruns\": " << metrics.overruns << ",\n"
        << "  \"discontinuities\": " << metrics.discontinuities << ",\n"
        << "  \"limits\": \"Confirms the EQ engine's rendered output and internal B2 recording only; it does not validate physical or process loopback capture.\"\n}\n";
    report.close();
    writeBenchStage("report.complete", report ? "written" : "write_failed");
    return report && metrics.renderedFrames[0] > 0 && metrics.blocks > 0 && signal &&
        markerVerified && rmsUpdateVerified && engineSurvived && metrics.underruns == 0 && metrics.overruns == 0 &&
        metrics.discontinuities == 0;
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring(argv[1]) == L"--engine-only") {
        HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(co)) return 3;
        const bool passed = runEngineOnlyBench(argv[2]);
        CoUninitialize();
        std::wcout << (passed ? L"Engine-only bench passed\n" : L"Engine-only bench failed\n");
        return passed ? 0 : 1;
    }
    if (argc == 3 && std::wstring(argv[1]) == L"--process-only") {
        HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(co)) return 3;
        const bool passed = runProcessOnlyBench(argv[2]);
        CoUninitialize();
        std::wcout << (passed ? L"Process-only loopback passed\n" : L"Process-only loopback failed\n");
        return passed ? 0 : 13;
    }
    if (argc == 2 && std::wstring(argv[1]) == L"--process-probe") {
        LoopbackCapture capture;
        const bool started = capture.startProcess(GetCurrentProcessId());
        if (started) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        capture.stop();
        std::wcout << L"started=" << (started ? 1 : 0) << L" stage=" << capture.stage()
                   << L" (" << stageName(capture.stage()) << L") hresult=0x" << std::hex
                   << static_cast<unsigned long>(capture.result()) << L"\n";
        return started ? 0 : 1;
    }
    if (argc != 4) {
        std::wcerr << L"Usage: audio_bench.exe <exact enumerated output name> <report path> <include-capture 0|1>\n";
        return 2;
    }
    const std::wstring wantedName = argv[1];
    const std::string reportPath = utf8(argv[2]);
    const bool includeCapture = std::wstring(argv[3]) == L"1";
    HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(co)) { std::wcerr << L"CoInitializeEx failed: 0x" << std::hex << co << L"\n"; return 3; }
    auto endpoints = eq::enumerate();
    std::vector<eq::Endpoint> matches;
    for (const auto& e : endpoints) if (!e.capture && e.name == wantedName) matches.push_back(e);
    if (matches.size() != 1) {
        std::wcerr << L"Exact output name must resolve to one present endpoint; matched " << matches.size() << L". Active outputs:\n";
        for (const auto& e : endpoints) if (!e.capture) std::wcerr << L"  " << e.name << L"\n";
        std::wcerr << L"Present capture endpoints:\n";
        for (const auto& e : endpoints) if (e.capture) std::wcerr << L"  " << e.name << L"\n";
        CoUninitialize();
        return 4;
    }
    const auto chosen = matches.front();
    fs::create_directories(L"validation");
    constexpr double duration = 6.0;
    constexpr double amplitude = 0.0005011872336272722; // -66 dBFS, per tone
    std::vector<Sample> source(static_cast<std::size_t>(duration * 48000));
    constexpr std::uint32_t markerSeed = 0x13579BDFu;
    const auto marker = makeMarker(source.size(), markerSeed, amplitude);
    for (std::size_t i = 0; i < source.size(); ++i) {
        const double t = static_cast<double>(i) / 48000.0;
        const float x = static_cast<float>(amplitude * (std::sin(6.283185307179586 * 500 * t) +
                                                       std::sin(6.283185307179586 * 4000 * t)));
        source[i] = {x + marker[i], x - marker[i]};
    }
    const fs::path sourcePath = L"validation/bench-input.wav";
    if (!writeWav(sourcePath, source)) { CoUninitialize(); return 5; }

    // Start endpoint loopback before Audio starts rendering. It buffers samples;
    // no disk writes occur on the loopback or engine callback threads.
    LoopbackCapture processLoopback;
    const bool processLoopbackStarted = processLoopback.startProcess(GetCurrentProcessId());
    LoopbackCapture loopback;
    if (!loopback.start(chosen.id)) {
        std::wcerr << L"WASAPI loopback init failed: 0x" << std::hex << loopback.result() << L"\n";
        std::ofstream failedReport(reportPath, std::ios::binary | std::ios::trunc);
        failedReport << "{\n  \"device\": \"" << jsonEscape(chosen.name) << "\",\n"
            << "  \"device_id\": \"" << jsonEscape(chosen.id) << "\",\n"
            << "  \"loopback_initialized\": false,\n"
            << "  \"loopback_hresult\": " << loopback.result() << ",\n"
            << "  \"loopback_error\": \"" << (loopback.result() == AUDCLNT_E_DEVICE_IN_USE ?
                "AUDCLNT_E_DEVICE_IN_USE" : "WASAPI initialization failure") << "\",\n"
            << "  \"limitation\": \"Physical loopback could not initialize; no output playback was started.\"\n}\n";
        failedReport.close();
        bool capturePassed = false;
        if (includeCapture) {
            const auto quietOutput = exactDevices(endpoints, L"Alto-falantes (MCHOSE V9 Pro 2)", false);
            if (quietOutput.size() == 1) capturePassed = runCaptureValidation(endpoints, quietOutput[0].id, quietOutput[0].name);
            else std::wcerr << L"Cannot exact-select the MCHOSE output for silent capture validation\n";
        }
        if (processLoopbackStarted) processLoopback.stop();
        CoUninitialize();
        return capturePassed ? 6 : (includeCapture ? 12 : 6);
    }
    eq::Audio audio;
    if (!audio.play(sourcePath.wstring())) { std::wcerr << L"Audio.play rejected generated WAV\n"; loopback.stop(); CoUninitialize(); return 7; }
    eq::Connections connections;
    connections.output[0] = chosen.id;
    eq::Settings settings;
    settings.source[7].send[0] = true; // A1 physical output
    settings.source[7].send[4] = true; // B2 virtual bus / recording tap
    eq::prepare(settings);
    if (!audio.start(connections, settings)) { std::wcerr << L"Audio.start rejected route: " << audio.status() << L"\n"; loopback.stop(); CoUninitialize(); return 8; }
    const auto startupDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!audio.running() && std::chrono::steady_clock::now() < startupDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (!audio.running()) { std::wcerr << L"Audio engine did not become ready: " << audio.status() << L"\n"; audio.stop(); loopback.stop(); CoUninitialize(); return 8; }
    if (!audio.record(L"validation/internal-bus.wav", 4)) { audio.stop(); loopback.stop(); CoUninitialize(); return 9; }

    FILETIME k0{}, u0{}, k1{}, u1{};
    const bool cpuOk = processTimes(k0, u0);
    PROCESS_MEMORY_COUNTERS_EX memory{}; memory.cb = sizeof(memory);
    const bool memoryOk = GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) != FALSE;
    const auto begin = std::chrono::steady_clock::now();
    eq::Metrics metrics;
    while (std::chrono::steady_clock::now() - begin < std::chrono::seconds(5)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        metrics = audio.metrics();
    }
    const auto end = std::chrono::steady_clock::now();
    const double wallSeconds = std::chrono::duration<double>(end - begin).count();
    const bool engineSurvived = audio.running();
    metrics = audio.metrics();
    const std::wstring engineStatus = audio.status();
    audio.stop();
    loopback.stop();
    if (processLoopbackStarted) processLoopback.stop();
    const bool loopbackHealthy = SUCCEEDED(loopback.result());
    const bool cpuEndOk = processTimes(k1, u1);
    if (!writeWav(L"validation/physical-loopback.wav", loopback.samples())) {
        std::wcerr << L"Could not save loopback capture\n"; CoUninitialize(); return 10;
    }
    if (processLoopbackStarted && !writeWav(L"validation/process-loopback.wav", processLoopback.samples())) {
        std::wcerr << L"Could not save process loopback capture\n"; CoUninitialize(); return 10;
    }

    std::vector<Sample> internal, physical, processCapture;
    const bool internalRead = readWav(L"validation/internal-bus.wav", internal);
    const bool physicalRead = readWav(L"validation/physical-loopback.wav", physical);
    const bool processRead = processLoopbackStarted && readWav(L"validation/process-loopback.wav", processCapture);
    double internalPeak = 0, physicalPeak = 0;
    const bool internalSignal = internalRead && finiteNonzero(internal, internalPeak);
    const bool physicalSignal = physicalRead && finiteNonzero(physical, physicalPeak);
    double processPeak = 0;
    const bool processSignal = processRead && finiteNonzero(processCapture, processPeak);
    const double internal500 = internalSignal ? toneAmplitude(internal, 500) : 0;
    const double internal4000 = internalSignal ? toneAmplitude(internal, 4000) : 0;
    const double physical500 = physicalSignal ? toneAmplitude(physical, 500) : 0;
    const double physical4000 = physicalSignal ? toneAmplitude(physical, 4000) : 0;
    const auto wrongMarker = makeMarker(source.size(), 0xA5A5A5A5u, amplitude);
    const auto internalMarker = internalSignal ? findMarkerMatch(internal, marker, true) : MatchResult{};
    const auto internalWrongMarker = internalSignal ? findMarkerMatch(internal, wrongMarker, true) : MatchResult{};
    const double internalMarkerRatio = internalMarker.gain / std::max(std::fabs(internalWrongMarker.gain), 1e-12);
    const bool internalMarkerMatched = internalMarker.gain > 0 && internalMarkerRatio > 6.0;
    const auto matched = physicalSignal ? findMarkerMatch(physical, marker) : MatchResult{};
    const auto wrongMatch = physicalSignal ? findMarkerMatch(physical, wrongMarker) : MatchResult{};
    const double markerRatio = matched.gain / std::max(std::fabs(wrongMatch.gain), 1e-12);
    const bool markerMatched = matched.gain > 0 && markerRatio > 6.0;
    const auto processMarker = processSignal ? findMarkerMatch(processCapture, marker) : MatchResult{};
    const auto processWrongMarker = processSignal ? findMarkerMatch(processCapture, wrongMarker) : MatchResult{};
    const double processMarkerRatio = processMarker.gain / std::max(std::fabs(processWrongMarker.gain), 1e-12);
    const bool processMarkerMatched = processMarker.gain > 0 && processMarkerRatio > 6.0;
    const double minTone = 0.00003;
    constexpr double expectedTone = 0.0005011872336272722;
    const double internal500Ratio = internal500 / expectedTone;
    const double internal4000Ratio = internal4000 / expectedTone;
    const bool internalTone = std::fabs(internal500Ratio - 1.0) <= .05 &&
                              std::fabs(internal4000Ratio - 1.0) <= .05;
    const bool physicalTone = physical500 > minTone && physical4000 > minTone;
    const bool requireCleanLoopback = wantedName == L"Alto-falantes (HyperX Cloud Alpha S Game)";
    const double physical500Ratio = physical500 / expectedTone;
    const double physical4000Ratio = physical4000 / expectedTone;
    const bool cleanLoopbackTone = std::fabs(physical500Ratio - 1.0) <= .05 &&
                                   std::fabs(physical4000Ratio - 1.0) <= .05;

    double cpuPercent = -1;
    double cpuSeconds = -1;
    if (cpuOk && cpuEndOk && wallSeconds > 0) {
        cpuSeconds = static_cast<double>((fileTime(k1) - fileTime(k0)) + (fileTime(u1) - fileTime(u0))) / 1e7;
        cpuPercent = cpuSeconds / wallSeconds * 100.0 / std::max(1u, std::thread::hardware_concurrency());
    }
    PROCESS_MEMORY_COUNTERS_EX memoryEnd{}; memoryEnd.cb = sizeof(memoryEnd);
    const bool memoryEndOk = GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memoryEnd), sizeof(memoryEnd)) != FALSE;

    std::ofstream json(reportPath, std::ios::binary | std::ios::trunc);
    const double cpuPerLogical = cpuPercent * std::max(1u, std::thread::hardware_concurrency());
    json << std::fixed << std::setprecision(8)
         << "{\n  \"device\": \"" << jsonEscape(chosen.name) << "\",\n"
         << "  \"device_id\": \"" << jsonEscape(chosen.id) << "\",\n"
         << "  \"duration_seconds\": " << wallSeconds << ",\n"
         << "  \"input_signal\": {\"sample_rate_hz\": 48000, \"duration_seconds\": 6, \"tone_frequencies_hz\": [500, 4000], \"each_tone_dbfs\": -66, \"antiphase_marker_dbfs\": -66, \"marker_hold_samples\": 4},\n"
         << "  \"engine_status\": \"" << jsonEscape(engineStatus) << "\",\n"
         << "  \"blocks\": " << metrics.blocks << ",\n"
         << "  \"inputs_mask\": " << metrics.inputsMask << ",\n"
         << "  \"max_dsp_microseconds_per_block\": " << metrics.dspUs << ",\n"
         << "  \"dsp_p999_budget_percent\": " << metrics.dspP999BudgetPercent << ",\n"
         << "  \"dsp_max_budget_percent\": " << metrics.dspMaxBudgetPercent << ",\n"
         << "  \"fifo_underruns\": " << metrics.underruns << ",\n"
         << "  \"fifo_overruns\": " << metrics.overruns << ",\n"
         << "  \"discontinuities\": " << metrics.discontinuities << ",\n"
         << "  \"engine_survived_capture\": " << (engineSurvived ? "true" : "false") << ",\n"
         << "  \"loopback_healthy\": " << (loopbackHealthy ? "true" : "false") << ",\n"
         << "  \"process_cpu_percent_per_logical_processor\": " << cpuPerLogical << ",\n"
         << "  \"process_cpu_percent_normalized\": " << cpuPercent << ",\n"
         << "  \"process_cpu_seconds\": " << cpuSeconds << ",\n"
         << "  \"logical_processor_count\": " << std::max(1u, std::thread::hardware_concurrency()) << ",\n"
         << "  \"process_times_valid\": " << ((cpuOk && cpuEndOk) ? "true" : "false") << ",\n"
         << "  \"working_set_bytes_before\": " << (memoryOk ? memory.WorkingSetSize : 0) << ",\n"
         << "  \"working_set_bytes_after\": " << (memoryEndOk ? memoryEnd.WorkingSetSize : 0) << ",\n"
         << "  \"private_bytes_after\": " << (memoryEndOk ? memoryEnd.PrivateUsage : 0) << ",\n"
         << "  \"loopback_hresult\": " << loopback.result() << ",\n"
         << "  \"process_loopback_initialized\": " << (processLoopbackStarted ? "true" : "false") << ",\n"
         << "  \"process_loopback_hresult\": " << processLoopback.result() << ",\n"
         << "  \"process_loopback_stage\": \"" << stageName(processLoopback.stage()) << "\",\n"
         << "  \"internal_bus\": {\"frames\": " << internal.size() << ", \"finite_nonzero\": " << (internalSignal ? "true" : "false")
         << ", \"peak\": " << internalPeak << ", \"tone_500_amplitude\": " << internal500 << ", \"tone_500_relative_expected\": " << internal500Ratio
         << ", \"tone_4000_amplitude\": " << internal4000 << ", \"tone_4000_relative_expected\": " << internal4000Ratio
         << ", \"tone_levels_within_5_percent\": " << (internalTone ? "true" : "false")
         << ", \"marker_gain\": " << internalMarker.gain << ", \"wrong_seed_gain\": " << internalWrongMarker.gain
         << ", \"marker_to_wrong_seed_ratio\": " << internalMarkerRatio
         << ", \"marker_verified\": " << (internalMarkerMatched ? "true" : "false") << "},\n"
         << "  \"physical_loopback\": {\"frames\": " << physical.size() << ", \"finite_nonzero\": " << (physicalSignal ? "true" : "false")
         << ", \"peak\": " << physicalPeak << ", \"tone_500_amplitude\": " << physical500 << ", \"tone_500_relative_expected\": " << physical500Ratio
         << ", \"tone_4000_amplitude\": " << physical4000 << ", \"tone_4000_relative_expected\": " << physical4000Ratio
         << ", \"tone_levels_within_5_percent\": " << (cleanLoopbackTone ? "true" : "false")
         << ", \"marker_gain\": " << matched.gain << ", \"marker_lag_frames\": " << matched.lag
         << ", \"wrong_seed_gain\": " << wrongMatch.gain << ", \"marker_to_wrong_seed_ratio\": " << markerRatio
         << ", \"own_output_marker_verified\": " << (markerMatched ? "true" : "false") << "},\n"
         << "  \"process_loopback\": {\"frames\": " << processCapture.size() << ", \"finite_nonzero\": " << (processSignal ? "true" : "false")
         << ", \"peak\": " << processPeak << ", \"marker_gain\": " << processMarker.gain
         << ", \"marker_lag_frames\": " << processMarker.lag << ", \"wrong_seed_gain\": " << processWrongMarker.gain
         << ", \"marker_to_wrong_seed_ratio\": " << processMarkerRatio
         << ", \"own_process_output_marker_verified\": " << (processMarkerMatched ? "true" : "false") << "},\n"
         << "  \"limits\": \"Loopback may include unrelated system audio; the antiphase pseudorandom marker checks correlation with this bench stimulus. No other apps, system volume, or default route were changed. This does not establish audible quality, end-to-end latency, or four independent virtual channels.\"\n}\n";
    json.close();
    const bool physicalPass = !requireCleanLoopback || cleanLoopbackTone;
    const bool capturePass = !includeCapture || runCaptureValidation(endpoints, chosen.id, chosen.name);
    CoUninitialize();
    if (!json || !metrics.blocks || !engineSurvived || !loopbackHealthy ||
        !internalSignal || !physicalSignal || !internalTone || !internalMarkerMatched ||
        !physicalTone || !markerMatched || !physicalPass) {
        std::wcerr << L"Benchmark verification failed; inspect " << argv[2] << L"\n";
        return 11;
    }
    std::wcout << L"Benchmark passed; see " << argv[2] << L"\n";
    if (!capturePass) return 12;
    return 0;
}
