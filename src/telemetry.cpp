#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <wlanapi.h>

#include "telemetry.h"

#include <algorithm>
#include <cwctype>
#include <cwchar>
#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")
#pragma comment(lib, "wlanapi.lib")

namespace eq {
namespace {
constexpr DWORD kIoTimeoutMs = 1200;

struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE h = INVALID_HANDLE_VALUE) : value(h) {}
    ~Handle() { if (value != INVALID_HANDLE_VALUE && value != nullptr) CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE get() const { return value; }
    explicit operator bool() const { return value != INVALID_HANDLE_VALUE && value != nullptr; }
};
struct EventHandle {
    HANDLE value = nullptr;
    EventHandle() : value(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~EventHandle() { if (value) CloseHandle(value); }
};
struct DevInfo {
    HDEVINFO value;
    explicit DevInfo(HDEVINFO h) : value(h) {}
    ~DevInfo() { if (value != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(value); }
};

struct Target { std::wstring path; };

bool findTarget(Target& target) {
    GUID hidGuid{};
    HidD_GetHidGuid(&hidGuid);
    DevInfo devices(SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr,
                                          DIGCF_PRESENT | DIGCF_DEVICEINTERFACE));
    if (devices.value == INVALID_HANDLE_VALUE) return false;
    unsigned matches = 0;
    std::wstring solePath;
    for (DWORD i = 0;; ++i) {
        SP_DEVICE_INTERFACE_DATA iface{};
        iface.cbSize = sizeof(iface);
        if (!SetupDiEnumDeviceInterfaces(devices.value, nullptr, &hidGuid, i, &iface)) {
            if (GetLastError() != ERROR_NO_MORE_ITEMS) return false;
            break;
        }
        DWORD required = 0;
        SetupDiGetDeviceInterfaceDetailW(devices.value, &iface, nullptr, 0, &required, nullptr);
        if (!required) continue;
        std::vector<BYTE> storage(required);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(devices.value, &iface, detail, required, nullptr, nullptr)) continue;
        std::wstring path(detail->DevicePath);
        std::wstring lower(path);
        std::transform(lower.begin(), lower.end(), lower.begin(), towlower);
        if (lower.find(L"vid_3837&pid_6011") == std::wstring::npos ||
            lower.find(L"mi_03") == std::wstring::npos ||
            lower.find(L"&col03#") == std::wstring::npos) continue;
        Handle h(CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!h) continue;
        HIDD_ATTRIBUTES attributes{};attributes.Size=sizeof(attributes);
        if (!HidD_GetAttributes(h.get(), &attributes) || attributes.VendorID != 0x3837 || attributes.ProductID != 0x6011) continue;
        PHIDP_PREPARSED_DATA ppd = nullptr;
        if (!HidD_GetPreparsedData(h.get(), &ppd)) continue;
        HIDP_CAPS caps{};
        const NTSTATUS result = HidP_GetCaps(ppd, &caps);
        HidD_FreePreparsedData(ppd);
        if (result == HIDP_STATUS_SUCCESS && caps.UsagePage == 0xFF07 && caps.Usage == 0x0222 &&
            caps.InputReportByteLength == 64 && caps.OutputReportByteLength == 64 &&
            caps.FeatureReportByteLength == 0) {
            ++matches;
            solePath = std::move(path);
        }
    }
    if (matches != 1) return false;
    target.path = std::move(solePath);
    return true;
}

bool completeIo(HANDLE device, OVERLAPPED& ov, DWORD timeout, DWORD& transferred) {
    const DWORD wait = WaitForSingleObject(ov.hEvent, timeout);
    if (wait != WAIT_OBJECT_0) {
        CancelIoEx(device, &ov);
        // Drain a pending operation before its OVERLAPPED/event leave scope.
        GetOverlappedResult(device, &ov, &transferred, TRUE);
        return false;
    }
    return GetOverlappedResult(device, &ov, &transferred, FALSE) != FALSE;
}

bool writeQuery(HANDLE device, bool firmware, bool dongle) {
    std::array<BYTE, 64> request{};
    request[0] = 0x55; request[1] = 0xAA; request[2] = 1;
    if (firmware) {
        request[4] = 2; request[6] = 6; request[7] = dongle ? 1 : 0; request[8] = 0x80;
    } else {
        request[4] = 1; request[6] = 1; request[7] = 0x0B;
    }
    EventHandle event;
    if (!event.value) return false;
    OVERLAPPED ov{}; ov.hEvent = event.value;
    DWORD count = 0;
    BOOL ok = WriteFile(device, request.data(), static_cast<DWORD>(request.size()), &count, &ov);
    if (!ok && GetLastError() != ERROR_IO_PENDING) return false;
    if (!ok && !completeIo(device, ov, kIoTimeoutMs, count)) return false;
    return count == request.size();
}

bool transact(HANDLE device, bool firmware, bool dongle, Telemetry& t) {
    // Arm input before writing, then ignore unrelated reports until the bounded
    // transaction deadline. This mirrors the probe's bounded report loop.
    constexpr ULONGLONG deadlineSpanMs = 4000;
    const ULONGLONG deadline = GetTickCount64() + deadlineSpanMs;
    bool sent = false;
    while (GetTickCount64() < deadline) {
        EventHandle event;
        if (!event.value) return false;
        OVERLAPPED ov{}; ov.hEvent = event.value;
        std::array<std::uint8_t, 64> response{};
        DWORD count = 0;
        BOOL readStarted = ReadFile(device, response.data(), 64, &count, &ov);
        if (!readStarted && GetLastError() != ERROR_IO_PENDING) return false;
        if (!sent) {
            sent = true;
            if (!writeQuery(device, firmware, dongle)) {
                CancelIoEx(device, &ov);
                GetOverlappedResult(device, &ov, &count, TRUE);
                return false;
            }
        }
        if (!readStarted) {
            const ULONGLONG now = GetTickCount64();
            if (now >= deadline) { CancelIoEx(device, &ov); GetOverlappedResult(device, &ov, &count, TRUE); return false; }
            if (!completeIo(device, ov,
                    static_cast<DWORD>(std::min<ULONGLONG>(kIoTimeoutMs, deadline - now)), count)) return false;
        }
        if (count == response.size() && detail::parseTelemetryReport(response, firmware, dongle, t)) return true;
    }
    return false;
}

std::wstring errorText(const wchar_t* prefix, DWORD error) {
    return std::wstring(prefix) + L" (Windows error " + std::to_wstring(error) + L")";
}
std::wstring wlanErrorText(const wchar_t* prefix, DWORD error) {
    if (error == ERROR_ACCESS_DENIED)
        return std::wstring(prefix) + L": acesso negado pelo Windows";
    return errorText(prefix, error);
}
std::wstring mbps(ULONG kbps) {
    return std::to_wstring(kbps / 1000) + L"." +
           (kbps % 1000 < 100 ? L"0" : L"") +
           (kbps % 1000 < 10 ? L"0" : L"") + std::to_wstring(kbps % 1000);
}
}

namespace detail {
bool parseTelemetryReport(const std::array<std::uint8_t, 64>& r,
                          bool firmwareQuery, bool dongleTarget, Telemetry& t) {
    if (r[0] != 0x55 || r[1] != 0xAA || r[2] != 1 || r[4] < 1) return false;
    const std::size_t checksumIndex = 7u + r[4];
    if (checksumIndex >= r.size()) return false;
    std::uint8_t checksum = 0;
    if (r[3] == 1) {
        for (std::size_t i = 3; i < checksumIndex; ++i) checksum ^= r[i];
    } else if (r[3] != 0) return false;
    if (r[checksumIndex] != checksum) return false;
    if (firmwareQuery) {
        const std::uint8_t target = dongleTarget ? 1 : 0;
        if (r[5] != 0 || r[6] != 6 || r[7] != target || r[8] != 0x80 || r[4] < 6) return false;
        std::wstring version;
        bool asciiDigits = true;
        for (int i = 9; i <= 12; ++i) {
            if (r[i] < '0' || r[i] > '9') asciiDigits = false;
            version.push_back(static_cast<wchar_t>(r[i]));
        }
        if (!asciiDigits) {
            static constexpr wchar_t hex[] = L"0123456789abcdef";
            version.clear();
            for (int i = 9; i <= 12; ++i) {
                version.push_back(hex[r[i] >> 4]);
                version.push_back(hex[r[i] & 0x0F]);
            }
            if (version.size() > 4) version.erase(0, version.size() - 4);
        }
        if (dongleTarget) t.dongleFirmware = version;
        else t.headsetFirmware = version;
        return true;
    }
    if (!((r[5] == 0 && r[6] == 1 && r[7] == 0x0B) ||
          (r[5] == 0 && r[6] == 4 && r[7] == 0x22)) || r[4] < 3) return false;
    if (r[8] == 0) {
        t.asleep = true; t.battery = -1; t.charging = false; t.responded = true;
        return true;
    }
    const int percent = r[9] & 0x7F;
    if (percent > 100) return false;
    t.asleep = false; t.battery = percent; t.charging = (r[9] & 0x80) != 0;
    t.responded = true;
    return true;
}
}

Telemetry queryTelemetry(bool firmware) {
    Telemetry t;
    Target target;
    if (!findTarget(target)) { t.status = L"Receptor MCHOSE não encontrado"; return t; }
    t.receiverPresent = true;
    Handle device(CreateFileW(target.path.c_str(), GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr));
    if (!device) { t.status = errorText(L"Não foi possível abrir o receptor", GetLastError()); return t; }
    if (!transact(device.get(), false, false, t)) {
        t.status = L"Receptor presente; sem resposta válida de bateria (timeout ou resposta inválida)";
        return t;
    }
    if (firmware) {
        transact(device.get(), true, false, t);
        transact(device.get(), true, true, t);
    }
    t.status = t.asleep ? L"Receptor respondeu; fone em repouso" : L"Telemetria recebida";
    return t;
}

std::wstring queryWifi() {
    DWORD negotiated = 0;
    HANDLE client = nullptr;
    const DWORD opened = WlanOpenHandle(2, nullptr, &negotiated, &client);
    if (opened != ERROR_SUCCESS) return wlanErrorText(L"Wi-Fi indisponível", opened);
    struct ClientGuard { HANDLE h; ~ClientGuard() { if (h) WlanCloseHandle(h, nullptr); } } guard{client};
    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    DWORD err = WlanEnumInterfaces(client, nullptr, &interfaces);
    if (err != ERROR_SUCCESS) return wlanErrorText(L"Wi-Fi indisponível", err);
    struct MemGuard { void* p; ~MemGuard() { if (p) WlanFreeMemory(p); } } listGuard{interfaces};
    for (DWORD i = 0; interfaces && i < interfaces->dwNumberOfItems; ++i) {
        const auto& iface = interfaces->InterfaceInfo[i];
        if (iface.isState != wlan_interface_state_connected) continue;
        PWLAN_CONNECTION_ATTRIBUTES attrs = nullptr;
        DWORD size = 0; WLAN_OPCODE_VALUE_TYPE type{};
        err = WlanQueryInterface(client, &iface.InterfaceGuid, wlan_intf_opcode_current_connection,
                                 nullptr, &size, reinterpret_cast<PVOID*>(&attrs), &type);
        if (err == ERROR_ACCESS_DENIED) return wlanErrorText(L"Wi-Fi", err);
        if (err != ERROR_SUCCESS || !attrs) continue;
        MemGuard attrsGuard{attrs};
        const auto& ssid = attrs->wlanAssociationAttributes.dot11Ssid;
        std::wstring name;
        for (ULONG j = 0; j < ssid.uSSIDLength; ++j) {
            const unsigned char ch = ssid.ucSSID[j];
            name.push_back(ch >= 32 && ch < 127 ? static_cast<wchar_t>(ch) : L'?');
        }
        ULONG channel = 0;
        PVOID channelData = nullptr;
        DWORD channelSize = 0;
        WLAN_OPCODE_VALUE_TYPE channelType{};
        const DWORD channelErr = WlanQueryInterface(client, &iface.InterfaceGuid,
            wlan_intf_opcode_channel_number, nullptr, &channelSize, &channelData, &channelType);
        MemGuard channelGuard{channelData};
        if (channelErr == ERROR_ACCESS_DENIED) return wlanErrorText(L"Wi-Fi", channelErr);
        if (channelErr == ERROR_SUCCESS && channelData && channelSize >= sizeof(ULONG))
            channel = *static_cast<const ULONG*>(channelData);
        std::wstring result = L"Conectado a " + name + L"; sinal Wi-Fi " +
            std::to_wstring(attrs->wlanAssociationAttributes.wlanSignalQuality) + L"%; RX " +
            mbps(attrs->wlanAssociationAttributes.ulRxRate) + L" Mbps; TX " +
            mbps(attrs->wlanAssociationAttributes.ulTxRate) + L" Mbps";
        if (channel) result += L"; canal " + std::to_wstring(channel);
        else result += L"; canal indisponível";
        // The Native WLAN channel-number opcode does not identify the band, so
        // deriving a unique center frequency could be false for overlapping bands.
        result += L"; frequência indisponível na API WLAN";
        return result;
    }
    return L"Sem conexão Wi-Fi ativa";
}
} // namespace eq
