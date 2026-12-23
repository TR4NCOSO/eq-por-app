#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>
#include <sddl.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include <cwchar>
#include "session-upgrade.h"

using Microsoft::WRL::ComPtr;

// Windows' desktop audio policy interface. Only SetDefaultEndpoint is called.
// The preceding methods preserve the COM vtable layout used by Windows 10/11.
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) IPolicyConfig : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(LPCWSTR id, ERole role) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility() = 0;
};

static std::wstring Read(const wchar_t* path, const wchar_t* section, const wchar_t* key) {
    wchar_t value[2048]{};
    GetPrivateProfileStringW(section, key, L"", value, ARRAYSIZE(value), path);
    return value;
}

static bool Write(const wchar_t* path, const wchar_t* section,
                  const wchar_t* key, const std::wstring& value) {
    return WritePrivateProfileStringW(section, key, value.c_str(), path) != FALSE;
}

static std::wstring CurrentSid() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    DWORD bytes = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
    std::vector<BYTE> storage(bytes);
    std::wstring result;
    if (GetTokenInformation(token, TokenUser, storage.data(), bytes, &bytes)) {
        LPWSTR text = nullptr;
        if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(storage.data())->User.Sid, &text)) {
            result = text;
            LocalFree(text);
        }
    }
    CloseHandle(token);
    return result;
}

static std::wstring EndpointId(IMMDeviceEnumerator* enumerator, int flow, int role) {
    ComPtr<IMMDevice> device;
    LPWSTR id = nullptr;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(static_cast<EDataFlow>(flow),
            static_cast<ERole>(role), &device)) || FAILED(device->GetId(&id))) return {};
    std::wstring result(id);
    CoTaskMemFree(id);
    return result;
}

static int Snapshot(const wchar_t* path, IMMDeviceEnumerator* enumerator) {
    const auto sid = CurrentSid();
    if (sid.empty()) return 21;
    if (Read(path, L"snapshot", L"complete") == L"1") {
        return Read(path, L"snapshot", L"sid") == sid ? 0 : 22;
    }
    // Write a fresh UTF-16 file, then mark it complete only after every entry.
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 23;
    const WORD bom = 0xfeff;
    DWORD written = 0;
    const bool initialized = WriteFile(file, &bom, sizeof(bom), &written, nullptr) && written == sizeof(bom);
    CloseHandle(file);
    if (!initialized || !Write(path, L"snapshot", L"sid", sid)) return 23;
    for (int flow = 0; flow < 2; ++flow) {
        for (int role = 0; role < 3; ++role) {
            const auto key = std::to_wstring(flow) + L"-" + std::to_wstring(role);
            if (!Write(path, L"defaults", key.c_str(), EndpointId(enumerator, flow, role))) return 23;
        }
    }
    return Write(path, L"snapshot", L"complete", L"1") ? 0 : 23;
}

static int Restore(const wchar_t* path, IMMDeviceEnumerator* enumerator) {
    if (Read(path, L"snapshot", L"complete") != L"1") return 24;
    if (Read(path, L"snapshot", L"sid") != CurrentSid()) return 22;
    const CLSID policyClass = {0x870af99c,0x171d,0x4f9e,{0xaf,0x0d,0xe6,0x3d,0xf4,0x0c,0x2b,0xc9}};
    ComPtr<IPolicyConfig> policy;
    int result = 0;
    for (int flow = 0; flow < 2; ++flow) {
        for (int role = 0; role < 3; ++role) {
            const auto key = std::to_wstring(flow) + L"-" + std::to_wstring(role);
            const auto saved = Read(path, L"defaults", key.c_str());
            if (saved.empty()) continue;
            if (EndpointId(enumerator, flow, role) == saved) continue;
            ComPtr<IMMDevice> device;
            DWORD state = 0;
            if (FAILED(enumerator->GetDevice(saved.c_str(), &device)) ||
                FAILED(device->GetState(&state)) || state != DEVICE_STATE_ACTIVE) {
                Write(path, L"restore", key.c_str(), L"dispositivo indisponivel");
                result = 25;
                continue;
            }
            if (!policy && FAILED(CoCreateInstance(policyClass, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&policy)))) return 26;
            if (FAILED(policy->SetDefaultEndpoint(saved.c_str(), static_cast<ERole>(role))) ||
                EndpointId(enumerator, flow, role) != saved) {
                Write(path, L"restore", key.c_str(), L"falha ao restaurar");
                result = 26;
            } else {
                Write(path, L"restore", key.c_str(), L"restaurado");
            }
        }
    }
    // Setting one role may also affect other roles on some Windows versions.
    // Check the complete result after all setters have finished.
    for (int flow = 0; flow < 2; ++flow) {
        for (int role = 0; role < 3; ++role) {
            const auto key = std::to_wstring(flow) + L"-" + std::to_wstring(role);
            const auto saved = Read(path, L"defaults", key.c_str());
            if (!saved.empty() && EndpointId(enumerator, flow, role) != saved && result == 0) result = 26;
        }
    }
    Write(path, L"restore", L"result", std::to_wstring(result));
    return result;
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 64;
    if (wcscmp(argv[1], L"--prepare-upgrade") == 0) {
        SetProcessDPIAware();
        const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(initialized)) return 42;
        const int result = upgrade::Run(true, argv[2]);
        CoUninitialize();
        return result;
    }
    if (wcscmp(argv[1], L"--finish-upgrade") == 0) return upgrade::Run(false, argv[2]);
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized)) return 27;
    int result = 64;
    {
        ComPtr<IMMDeviceEnumerator> enumerator;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)))) {
            CoUninitialize();
            return 28;
        }
        if (wcscmp(argv[1], L"--snapshot") == 0) result = Snapshot(argv[2], enumerator.Get());
        if (wcscmp(argv[1], L"--restore") == 0 || wcscmp(argv[1], L"--restore-dialog") == 0) {
            result = Restore(argv[2], enumerator.Get());
            if (wcscmp(argv[1], L"--restore-dialog") == 0) {
                MessageBoxW(nullptr, result == 0 ?
                    L"Os dispositivos padrao de reproducao e microfone foram restaurados." :
                    L"A restauracao ficou incompleta. Reconecte os dispositivos anteriores e execute novamente com a conta que instalou o EQ. O backup foi preservado.",
                    L"Restaurar audio anterior ao EQ", MB_OK | (result ? MB_ICONWARNING : MB_ICONINFORMATION));
            }
        }
    }
    CoUninitialize();
    return result;
}
