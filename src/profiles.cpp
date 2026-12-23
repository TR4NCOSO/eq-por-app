#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "profiles.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace eq {
namespace {
constexpr const char* kHeader = "EQEFFECTS2";
constexpr DWORD kMaxPresetBytes = 8192;
std::atomic<unsigned long> gTempCounter{0};

bool finiteRange(float value, float minimum, float maximum) {
    return std::isfinite(value) && value >= minimum && value <= maximum;
}

bool validEffects(const Strip& strip) {
    for(int i=0;i<MicParamCount;i++) if(!finiteRange(strip.mic[i],MicMin[i],MicMax[i])) return false;
    if (!finiteRange(strip.preamp, -24.f, 24.f) ||
        !finiteRange(strip.compressor, 1.f, 10.f) ||
        !finiteRange(strip.gate, -90.f, 0.f) ||
        !finiteRange(strip.ceiling, -24.f, 0.f)) return false;
    for (float gain : strip.eq) if (!finiteRange(gain, -12.f, 12.f)) return false;
    for (const auto& band : strip.peq) {
        if (!finiteRange(band.hz, 10.f, Rate * .49f) ||
            !finiteRange(band.db, -12.f, 12.f) ||
            !finiteRange(band.q, .1f, 20.f) || band.type < 0 || band.type > 2) return false;
    }
    return true;
}

void appendBool(std::ostringstream& out, const char* name, bool value) {
    out << name << ' ' << (value ? 1 : 0) << '\n';
}
void appendFloat(std::ostringstream& out, const char* name, float value) {
    out << name << ' ' << value << '\n';
}

std::string serialize(const Strip& strip) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << kHeader << '\n' << std::setprecision(std::numeric_limits<float>::max_digits10);
    appendFloat(out, "preamp", strip.preamp);
    appendBool(out, "graphic", strip.graphic);
    appendBool(out, "parametric", strip.parametric);
    appendBool(out, "bypass", strip.bypass);
    for (std::size_t i = 0; i < strip.eq.size(); ++i) {
        const std::string name = "eq" + std::to_string(i);
        appendFloat(out, name.c_str(), strip.eq[i]);
    }
    for (std::size_t i = 0; i < strip.peq.size(); ++i) {
        const auto& band = strip.peq[i];
        out << "peq" << i << ' ' << (band.enabled ? 1 : 0) << ' ' << band.hz << ' '
            << band.db << ' ' << band.q << ' ' << band.type << '\n';
    }
    appendFloat(out, "compressor", strip.compressor);
    appendFloat(out, "gate", strip.gate);
    appendFloat(out, "ceiling", strip.ceiling);
    for(int i=0;i<MicParamCount;i++) appendFloat(out,("mic"+std::to_string(i)).c_str(),strip.mic[i]);
    return out.str();
}

bool readFile(const std::wstring& path, std::string& text) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart >= 0 && size.QuadPart <= kMaxPresetBytes;
    if (ok) {
        text.resize(static_cast<std::size_t>(size.QuadPart));
        DWORD read = 0;
        if (!text.empty()) ok = ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr) && read == text.size();
    }
    CloseHandle(file);
    if (!ok) text.clear();
    return ok;
}

bool writeAtomically(const std::wstring& path, const std::string& text) {
    if (path.empty() || text.size() > kMaxPresetBytes) return false;
    std::wstring tempPath;
    HANDLE file = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const auto nonce = gTempCounter.fetch_add(1, std::memory_order_relaxed);
        tempPath = path + L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(nonce);
        file = CreateFileW(tempPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
        if (file != INVALID_HANDLE_VALUE) break;
        if (GetLastError() != ERROR_FILE_EXISTS && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    }
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = text.empty() || (WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size());
    if (ok) ok = FlushFileBuffers(file) != FALSE;
    CloseHandle(file);
    if (ok) ok = MoveFileExW(tempPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    if (!ok) DeleteFileW(tempPath.c_str());
    return ok;
}

bool parseValueLine(std::istringstream& in, const std::string& expected, double& value) {
    std::string line;
    if (!std::getline(in, line)) return false;
    std::istringstream row(line);
    row.imbue(std::locale::classic());
    std::string label;
    if (!(row >> label >> value) || label != expected || !std::isfinite(value)) return false;
    row >> std::ws;
    return row.eof();
}

bool parseIntLine(std::istringstream& in, const std::string& expected, int& value) {
    std::string line;
    if (!std::getline(in, line)) return false;
    std::istringstream row(line);
    row.imbue(std::locale::classic());
    std::string label;
    if (!(row >> label >> value) || label != expected) return false;
    row >> std::ws;
    return row.eof();
}

bool parseBoolLine(std::istringstream& in, const std::string& expected, bool& value) {
    int raw = 0;
    if (!parseIntLine(in, expected, raw) || (raw != 0 && raw != 1)) return false;
    value = raw != 0;
    return true;
}

bool parsePreset(const std::string& text, Strip& effects) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    std::string header;
    if (!std::getline(in, header) || (header != kHeader && header != "EQEFFECTS1")) return false;
    effects.mic=MicDefaults;
    double numeric = 0;
    auto readFloat = [&](const std::string& key, float& out) {
        if (!parseValueLine(in, key, numeric) || numeric < -std::numeric_limits<float>::max() ||
            numeric > std::numeric_limits<float>::max()) return false;
        out = static_cast<float>(numeric);
        return std::isfinite(out);
    };
    if (!readFloat("preamp", effects.preamp) ||
        !parseBoolLine(in, "graphic", effects.graphic) ||
        !parseBoolLine(in, "parametric", effects.parametric) ||
        !parseBoolLine(in, "bypass", effects.bypass)) return false;
    for (std::size_t i = 0; i < effects.eq.size(); ++i) {
        if (!readFloat("eq" + std::to_string(i), effects.eq[i])) return false;
    }
    for (std::size_t i = 0; i < effects.peq.size(); ++i) {
        std::string line;
        if (!std::getline(in, line)) return false;
        std::istringstream row(line);
        row.imbue(std::locale::classic());
        std::string label;
        int enabled = 0, type = 0;
        double hz = 0, db = 0, q = 0;
        if (!(row >> label >> enabled >> hz >> db >> q >> type) ||
            label != "peq" + std::to_string(i) || (enabled != 0 && enabled != 1) || !std::isfinite(hz) ||
            !std::isfinite(db) || !std::isfinite(q)) return false;
        row >> std::ws;
        if (!row.eof() || hz < -std::numeric_limits<float>::max() || hz > std::numeric_limits<float>::max() ||
            db < -std::numeric_limits<float>::max() || db > std::numeric_limits<float>::max() ||
            q < -std::numeric_limits<float>::max() || q > std::numeric_limits<float>::max()) return false;
        effects.peq[i] = {static_cast<float>(hz), static_cast<float>(db), static_cast<float>(q), type, enabled != 0};
    }
    if (!readFloat("compressor", effects.compressor) ||
        !readFloat("gate", effects.gate) || !readFloat("ceiling", effects.ceiling) || !validEffects(effects)) return false;
    if(header==kHeader)for(int i=0;i<MicParamCount;i++)if(!readFloat("mic"+std::to_string(i),effects.mic[i]))return false;
    if(!validEffects(effects))return false;
    in >> std::ws;
    return in.eof();
}
} // namespace

bool saveEffectPreset(const std::wstring& path, const Strip& strip) {
    if (!validEffects(strip)) return false;
    return writeAtomically(path, serialize(strip));
}

bool loadEffectPreset(const std::wstring& path, Strip& destination) {
    std::string text;
    if (!readFile(path, text)) return false;
    Strip candidate = destination;
    if (!parsePreset(text, candidate)) return false;
    prepare(candidate);
    destination = candidate;
    return true;
}

} // namespace eq

