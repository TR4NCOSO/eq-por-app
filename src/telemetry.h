#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace eq {

struct Telemetry {
    bool receiverPresent = false;
    bool responded = false;
    bool asleep = false;
    int battery = -1;
    bool charging = false;
    std::wstring headsetFirmware;
    std::wstring dongleFirmware;
    std::wstring status;
};

// Queries the fixed V9 Pro 2 battery command. Firmware versions are queried
// only when requested. The caller owns scheduling (for example, every 30 s).
Telemetry queryTelemetry(bool firmware);

// Returns current Windows WLAN connection details, or an explicit unavailable
// message. This reports Wi-Fi state only; it is not headset radio telemetry.
std::wstring queryWifi();

namespace detail {
// Parses a single 64-byte Windows HID report. Exposed to allow offline parser QA.
bool parseTelemetryReport(const std::array<std::uint8_t, 64>& report,
                          bool firmwareQuery, bool dongleTarget,
                          Telemetry& telemetry);
}

} // namespace eq
