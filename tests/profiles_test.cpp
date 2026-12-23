#include "../src/profiles.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(condition) do { if (!(condition)) { std::cerr << "FAIL line " << __LINE__ << ": " #condition "\n"; ++failures; } } while (false)

static eq::Strip effectStrip() {
    eq::Strip strip;
    strip.preamp = 4.5f;
    strip.mic[eq::NoiseReduction]=12;strip.mic[eq::CompAttack]=7;
    strip.graphic = true;
    strip.parametric = true;
    strip.bypass = false;
    strip.eq[3] = -7.25f;
    strip.eq[8] = 2.5f;
    strip.peq[0] = {321.f, 5.f, .75f, 1, true};
    strip.peq[1] = {780.f, -2.f, 2.2f, 2, false};
    strip.compressor = 2.5f;
    strip.gate = -52.f;
    strip.ceiling = -3.f;
    eq::prepare(strip);
    return strip;
}

static bool sameEffects(const eq::Strip& a, const eq::Strip& b) {
    if (a.preamp != b.preamp || a.graphic != b.graphic || a.parametric != b.parametric || a.bypass != b.bypass ||
        a.mic != b.mic || a.eq != b.eq || a.compressor != b.compressor || a.gate != b.gate || a.ceiling != b.ceiling) return false;
    for (std::size_t i = 0; i < a.peq.size(); ++i) {
        const auto& x = a.peq[i]; const auto& y = b.peq[i];
        if (x.enabled != y.enabled || x.hz != y.hz || x.db != y.db || x.q != y.q || x.type != y.type) return false;
    }
    return true;
}

static bool sameStrip(const eq::Strip& a, const eq::Strip& b) {
    if (!sameEffects(a, b) || a.enabled != b.enabled || a.mute != b.mute || a.solo != b.solo ||
        a.mono != b.mono || a.monitor != b.monitor || a.db != b.db || a.pan != b.pan ||
        a.send != b.send || a.sendDb != b.sendDb || a.coeff.size() != b.coeff.size()) return false;
    for (std::size_t i = 0; i < a.coeff.size(); ++i) {
        const auto& x = a.coeff[i]; const auto& y = b.coeff[i];
        if (x.b0 != y.b0 || x.b1 != y.b1 || x.b2 != y.b2 || x.a1 != y.a1 || x.a2 != y.a2) return false;
    }
    return true;
}

static std::string readBytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

static bool writeBytes(const fs::path& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return bool(out);
}

static void failurePreservesDestination(const fs::path& path, const std::string& bytes) {
    CHECK(writeBytes(path, bytes));
    auto destination = effectStrip();
    destination.db = -4.25f;
    destination.pan = .3f;
    destination.send[2] = true;
    destination.sendDb[2] = -9.f;
    eq::prepare(destination);
    const auto before = destination;
    CHECK(!eq::loadEffectPreset(path.wstring(), destination));
    CHECK(sameStrip(destination, before));
}

int main() {
    const fs::path folder = L"validation/profile-tests";
    fs::create_directories(folder);
    const fs::path preset = folder / L"音色-presét.eqp";
    auto source = effectStrip();
    CHECK(eq::saveEffectPreset(preset.wstring(), source));
    const std::string serialized = readBytes(preset);
    CHECK(serialized.rfind("EQEFFECTS2\n", 0) == 0);

    // Mutating the original after save cannot alter the stored preset.
    source.eq[3] = 11.f;
    source.peq[0].hz = 10000.f;
    auto destination = eq::Strip{};
    destination.db = 3.75f;
    destination.pan = -.42f;
    destination.mono = true;
    destination.enabled = false;
    destination.mute = true;
    destination.solo = true;
    destination.monitor = true;
    destination.send[1] = true;
    destination.send[4] = true;
    destination.sendDb[1] = -6.f;
    destination.sendDb[4] = -12.f;
    eq::prepare(destination);
    const auto routingBefore = destination;
    CHECK(eq::loadEffectPreset(preset.wstring(), destination));
    const auto expected = effectStrip();
    CHECK(sameEffects(destination, expected));
    CHECK(destination.db == routingBefore.db && destination.pan == routingBefore.pan &&
          destination.mono == routingBefore.mono && destination.enabled == routingBefore.enabled &&
          destination.mute == routingBefore.mute && destination.solo == routingBefore.solo &&
          destination.monitor == routingBefore.monitor && destination.send == routingBefore.send &&
          destination.sendDb == routingBefore.sendDb);
    CHECK(destination.coeff[3].b0 != 1.f); // coefficients were prepared after successful load
    CHECK(destination.coeff[10].b0 != 1.f);

    // Older effect presets receive neutral defaults for the newly added voice fields.
    auto legacy=serialized.substr(0,serialized.find("mic0 "));legacy.replace(0,10,"EQEFFECTS1");
    CHECK(writeBytes(folder / L"legacy-effects.eqp",legacy));auto legacyTarget=effectStrip();
    CHECK(eq::loadEffectPreset((folder / L"legacy-effects.eqp").wstring(),legacyTarget));CHECK(legacyTarget.mic==eq::MicDefaults);
    auto invalidMic=effectStrip();invalidMic.mic[eq::NoiseReduction]=31;CHECK(!eq::saveEffectPreset((folder / L"invalid-mic.eqp").wstring(),invalidMic));
    failurePreservesDestination(folder / L"bad-header.eqp", "BADHEADER\n");
    failurePreservesDestination(folder / L"truncated.eqp", serialized.substr(0, serialized.size() / 2));
    failurePreservesDestination(folder / L"trailing.eqp", serialized + "unexpected trailing data\n");

    auto nanPreset = serialized;
    const auto preamp = nanPreset.find("preamp 4.5");
    CHECK(preamp != std::string::npos);
    if (preamp != std::string::npos) nanPreset.replace(preamp, std::string("preamp 4.5").size(), "preamp nan");
    failurePreservesDestination(folder / L"nan.eqp", nanPreset);

    auto outOfRange = serialized;
    const auto eqBand = outOfRange.find("eq3 -7.25");
    CHECK(eqBand != std::string::npos);
    if (eqBand != std::string::npos) outOfRange.replace(eqBand, std::string("eq3 -7.25").size(), "eq3 12.01");
    failurePreservesDestination(folder / L"out-of-range.eqp", outOfRange);

    auto badType = serialized;
    const auto peq = badType.find("peq0 1 321 5 0.75 1");
    CHECK(peq != std::string::npos);
    if (peq != std::string::npos) badType.replace(peq, std::string("peq0 1 321 5 0.75 1").size(), "peq0 1 321 5 0.75 3");
    failurePreservesDestination(folder / L"bad-peq-type.eqp", badType);

    // Invalid save leaves an existing valid destination file unchanged.
    const auto beforeInvalidSave = readBytes(preset);
    auto invalidSource = effectStrip();
    invalidSource.eq[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!eq::saveEffectPreset(preset.wstring(), invalidSource));
    CHECK(readBytes(preset) == beforeInvalidSave);

    if (failures) {
        std::cerr << failures << " profile test(s) failed\n";
        return 1;
    }
    std::cout << "All profile tests passed\n";
    return 0;
}
