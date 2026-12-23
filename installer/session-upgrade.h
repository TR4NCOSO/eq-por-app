#pragma once

#include "../src/version.h"
#include <oleacc.h>
#include <shlobj.h>
#include <windowsx.h>
#include <wrl/client.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <optional>

namespace upgrade {
namespace fs = std::filesystem;
using Version = std::array<unsigned, 4>;
constexpr Version installerVersion{EQ_MAJOR_VERSION, EQ_MINOR_VERSION, EQ_PATCH_VERSION, 0};
constexpr auto startupKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr auto startupName = L"EQPorApp";
constexpr auto closeMessage = L"EQPorApp.SaveAndCloseForUpgrade";

inline std::wstring VersionName(const Version& v) {
    return std::to_wstring(v[0]) + L"." + std::to_wstring(v[1]) + L"." + std::to_wstring(v[2]);
}

inline std::optional<Version> ProductVersion(const fs::path& path) {
    DWORD ignored = 0;
    std::vector<BYTE> bytes(GetFileVersionInfoSizeW(path.c_str(), &ignored));
    if (bytes.empty() || !GetFileVersionInfoW(path.c_str(), 0, DWORD(bytes.size()), bytes.data())) return {};
    LPVOID data = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(bytes.data(), L"\\StringFileInfo\\041604b0\\ProductName", &data, &length) ||
        wcscmp(static_cast<LPCWSTR>(data), L"EQ Por App") != 0) return {};
    if (!VerQueryValueW(bytes.data(), L"\\", &data, &length) || length < sizeof(VS_FIXEDFILEINFO)) return {};
    const auto* version = static_cast<const VS_FIXEDFILEINFO*>(data);
    return Version{HIWORD(version->dwProductVersionMS), LOWORD(version->dwProductVersionMS),
                   HIWORD(version->dwProductVersionLS), LOWORD(version->dwProductVersionLS)};
}

inline fs::path StartupPath() {
    std::wstring value(32768, L'\0');
    DWORD size = DWORD(value.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, startupKey, startupName, RRF_RT_REG_SZ, nullptr,
                     value.data(), &size) != ERROR_SUCCESS) return {};
    value.resize(wcslen(value.c_str()));
    if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
        value = value.substr(1, value.size() - 2);
    return fs::path(value);
}

inline bool IsLocalPath(const fs::path& path) {
    const auto& text = path.native();
    return text.size() > 3 && text[1] == L':' && text[2] == L'\\';
}

inline bool OlderPortable(const fs::path& path) {
    if (!IsLocalPath(path)) return false;
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    const auto version = ProductVersion(path);
    if (!version || *version >= installerVersion) return false;
    const auto expectedName = L"EQ-Por-App-" + VersionName(*version) + L".exe";
    return _wcsicmp(path.filename().c_str(), expectedName.c_str()) == 0;
}

inline fs::path ReadPending(const fs::path& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const std::streamoff size = input.tellg();
    if (size <= 0 || size > 65534 || size % 2) return {};
    std::wstring path(size_t(size) / sizeof(wchar_t), L'\0');
    input.seekg(0);
    input.read(reinterpret_cast<char*>(path.data()), size);
    return input ? fs::path(path) : fs::path{};
}

inline bool WritePending(const fs::path& file, const fs::path& path) {
    const auto temp = file.wstring() + L".tmp";
    std::ofstream output(temp, std::ios::binary | std::ios::trunc);
    const auto& value = path.native();
    output.write(reinterpret_cast<const char*>(value.data()), std::streamsize(value.size() * sizeof(wchar_t)));
    output.close();
    return output && MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

struct MixerWindow {
    HWND window;
    HANDLE process;
    fs::path path;
    Version version;
};

inline BOOL CALLBACK FindMixers(HWND window, LPARAM context) {
    wchar_t title[128]{};
    constexpr wchar_t prefix[] = L"EQ Por App • Mixer v";
    if (!GetWindowTextW(window, title, ARRAYSIZE(title)) ||
        wcsncmp(title, prefix, ARRAYSIZE(prefix) - 1) != 0) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!process) return TRUE;
    std::wstring path(32768, L'\0');
    DWORD length = DWORD(path.size());
    if (QueryFullProcessImageNameW(process, 0, path.data(), &length)) {
        path.resize(length);
        if (const auto version = ProductVersion(path)) {
            reinterpret_cast<std::vector<MixerWindow>*>(context)->push_back({window, process, path, *version});
            return TRUE;
        }
    }
    CloseHandle(process);
    return TRUE;
}

inline bool CopySavedScene(const fs::path& source, const fs::path& destination) {
    const auto temp = destination.wstring() + L".tmp";
    if (!CopyFileW(source.c_str(), temp.c_str(), FALSE)) return GetLastError() == ERROR_FILE_NOT_FOUND;
    return MoveFileExW(temp.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

inline BOOL CALLBACK FindPopup(HWND window, LPARAM context) {
    wchar_t name[16]{};
    if (!IsWindowVisible(window) || !GetClassNameW(window, name, ARRAYSIZE(name)) || wcscmp(name, L"#32768") != 0) return TRUE;
    *reinterpret_cast<HWND*>(context) = window;
    return FALSE;
}

inline bool InvokeExitItem(HWND popup) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IAccessible> menu;
    if (FAILED(AccessibleObjectFromWindow(popup, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&menu)))) return false;
    LONG count = 0;
    if (FAILED(menu->get_accChildCount(&count))) return false;
    for (LONG index = 1; index <= count; ++index) {
        VARIANT item{};
        item.vt = VT_I4;
        item.lVal = index;
        ComPtr<IDispatch> child;
        ComPtr<IAccessible> entry;
        VARIANT id = item;
        if (menu->get_accChild(item, &child) == S_OK && child) {
            if (FAILED(child.As(&entry))) continue;
            id.lVal = CHILDID_SELF;
        } else entry = menu;
        BSTR name = nullptr;
        const bool exitItem = SUCCEEDED(entry->get_accName(id, &name)) && name && wcscmp(name, L"Sair") == 0;
        SysFreeString(name);
        if (exitItem) return SUCCEEDED(entry->accDoDefaultAction(id));
    }
    return false;
}

inline void CloseLegacyMixer(const MixerWindow& mixer) {
    PostMessageW(mixer.window, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(mixer.process, 750) != WAIT_TIMEOUT || !IsIconic(mixer.window)) return;
    // These releases draw their own Menu button on a 1670-by-866 canvas.
    // Invoke the real Sair command in its native popup after restoring the window.
    if (mixer.version < Version{0,10,0,0} || mixer.version >= Version{0,11,2,0}) return;
    const DWORD thread = GetWindowThreadProcessId(mixer.window, nullptr);
    if (!thread || !IsWindowEnabled(mixer.window)) return;
    ShowWindowAsync(mixer.window, SW_RESTORE);
    const auto restoredBy = GetTickCount64() + 1500;
    while (IsIconic(mixer.window) && GetTickCount64() < restoredBy) Sleep(25);
    RECT area{};
    GUITHREADINFO state{};
    state.cbSize = sizeof(state);
    if (IsIconic(mixer.window) || !GetClientRect(mixer.window, &area) ||
        !GetGUIThreadInfo(thread, &state) || state.hwndMenuOwner) return;
    const auto point = MAKELPARAM(MulDiv(area.right, 1576, 1670), MulDiv(area.bottom, 34, 866));
    if (!PostMessageW(mixer.window, WM_LBUTTONDOWN, MK_LBUTTON, point)) return;
    const auto menuBy = GetTickCount64() + 1500;
    do {
        HWND popup = nullptr;
        if (GetGUIThreadInfo(thread, &state) && state.hwndMenuOwner == mixer.window) {
            EnumThreadWindows(thread, FindPopup, reinterpret_cast<LPARAM>(&popup));
            if (popup && InvokeExitItem(popup)) return;
        }
        Sleep(25);
    } while (IsWindow(mixer.window) && GetTickCount64() < menuBy);
    PostMessageW(mixer.window, WM_CANCELMODE, 0, 0);
}

inline int Prepare(const fs::path& profile, const fs::path& backup, const fs::path& pending) {
    std::vector<MixerWindow> mixers;
    EnumWindows(FindMixers, reinterpret_cast<LPARAM>(&mixers));
    auto portable = StartupPath();
    if (!OlderPortable(portable)) {
        portable.clear();
        for (const auto& mixer : mixers) if (OlderPortable(mixer.path)) { portable = mixer.path; break; }
    }
    const bool registered = portable.empty() || WritePending(pending, portable);
    bool closed = true;
    const UINT upgradeClose = RegisterWindowMessageW(closeMessage);
    for (const auto& mixer : mixers) {
        if (mixer.version >= Version{0,11,2,0} && upgradeClose) PostMessageW(mixer.window, upgradeClose, 0, 0);
        else CloseLegacyMixer(mixer);
    }
    const auto deadline = GetTickCount64() + 5000;
    for (const auto& mixer : mixers) {
        const auto now = GetTickCount64();
        if (WaitForSingleObject(mixer.process, DWORD(now < deadline ? deadline - now : 0)) != WAIT_OBJECT_0) closed = false;
        CloseHandle(mixer.process);
    }
    if (!registered) return 42;
    if (!closed) return 41;
    for (const auto name : {L"last.eqscene", L"last.eqscene.bak"})
        if (!CopySavedScene(profile / name, backup / name)) return 42;
    return 0;
}

inline int Finish(const fs::path& installed, const fs::path& pending) {
    if (ProductVersion(installed) != std::optional<Version>(installerVersion)) return 43;
    const auto portable = ReadPending(pending);
    if (portable.empty()) return 0;
    if (!IsLocalPath(portable)) return 44;
    const auto attributes = GetFileAttributesW(portable.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) return 44;
    if (attributes != INVALID_FILE_ATTRIBUTES && !OlderPortable(portable)) return 44;
    if (_wcsicmp(StartupPath().c_str(), portable.c_str()) == 0) {
        const auto command = L"\"" + installed.wstring() + L"\"";
        if (command.size() > 260 || RegSetKeyValueW(HKEY_CURRENT_USER, startupKey, startupName, REG_SZ,
            command.c_str(), DWORD((command.size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS) return 45;
    }
    if (attributes != INVALID_FILE_ATTRIBUTES && !DeleteFileW(portable.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) return 44;
    DeleteFileW(pending.c_str());
    return 0;
}

inline int Run(bool prepare, const fs::path& installed) {
    PWSTR localAppData = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData))) return 42;
    const fs::path profile = fs::path(localAppData) / L"EQPorApp";
    CoTaskMemFree(localAppData);
    const auto backup = profile / L"upgrade-backups" / VersionName(installerVersion);
    std::error_code error;
    fs::create_directories(backup, error);
    if (error) return 42;
    const auto pending = backup / L"portable-path";
    return prepare ? Prepare(profile, backup, pending) : Finish(installed, pending);
}
}
