#include "../src/telemetry.h"

#include <array>
#include <cstdlib>
#include <iostream>
#define REQUIRE(condition) do {if(!(condition)){std::cerr<<"FAIL telemetry line "<<__LINE__<<'\n';std::exit(1);}}while(false)
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>

using Report = std::array<std::uint8_t, 64>;

static Report capture(const char* path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in && "run tests from the EQ project root");
    const std::string json((std::istreambuf_iterator<char>(in)), {});
    const auto key = json.find("\"raw_hex\"");
    REQUIRE(key != std::string::npos);
    const auto quote = json.find('"', json.find(':', key) + 1);
    const auto end = json.find('"', quote + 1);
    REQUIRE(quote != std::string::npos && end != std::string::npos);
    Report bytes{};
    std::size_t count = 0;
    int high = -1;
    for (std::size_t i = quote + 1; i < end; ++i) {
        const unsigned char ch = static_cast<unsigned char>(json[i]);
        if (!std::isxdigit(ch)) continue;
        const int nibble = std::isdigit(ch) ? ch - '0' : std::tolower(ch) - 'a' + 10;
        if (high < 0) high = nibble;
        else {
            REQUIRE(count < bytes.size());
            bytes[count++] = static_cast<std::uint8_t>((high << 4) | nibble);
            high = -1;
        }
    }
    REQUIRE(count == bytes.size() && high < 0);
    return bytes;
}

int main() {
    using eq::Telemetry;
    using eq::detail::parseTelemetryReport;
    Telemetry t;
    auto battery = capture("investigacao/battery-result.json");
    REQUIRE(parseTelemetryReport(battery, false, false, t));
    REQUIRE(t.responded && !t.asleep && t.battery == 81 && !t.charging);

    const auto headset = capture("investigacao/firmware-headset-result.json");
    REQUIRE(parseTelemetryReport(headset, true, false, t));
    REQUIRE(t.headsetFirmware == L"0032");
    const auto dongle = capture("investigacao/firmware-dongle-result.json");
    REQUIRE(parseTelemetryReport(dongle, true, true, t));
    REQUIRE(t.dongleFirmware == L"0033");

    auto damaged = battery;
    damaged[9] ^= 1;
    REQUIRE(!parseTelemetryReport(damaged, false, false, t));
    damaged = battery;
    damaged[0] = 0x54;
    REQUIRE(!parseTelemetryReport(damaged, false, false, t));
    REQUIRE(!parseTelemetryReport(dongle, true, false, t)); // wrong target

    auto sleeping = battery;
    sleeping[8] = 0;
    sleeping[10] = 0;
    for (std::size_t i = 3; i < 10; ++i) sleeping[10] ^= sleeping[i];
    REQUIRE(parseTelemetryReport(sleeping, false, false, t));
    REQUIRE(t.asleep && t.battery == -1 && !t.charging);

    auto invalidBattery = battery;
    invalidBattery[9] = 127;
    invalidBattery[10] = 0;
    for (std::size_t i = 3; i < 10; ++i) invalidBattery[10] ^= invalidBattery[i];
    REQUIRE(!parseTelemetryReport(invalidBattery, false, false, t));
    return 0;
}

