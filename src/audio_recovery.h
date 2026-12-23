#pragma once

#include <taskschd.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>

namespace eq::recovery {
using Microsoft::WRL::ComPtr;
inline constexpr wchar_t taskName[] = L"EQPorApp.AudioRecovery";
inline constexpr std::uint64_t confirmationMs = 12000;
inline constexpr std::uint64_t cooldownMs = 600000;

class TaskString {
    BSTR value;
public:
    explicit TaskString(const wchar_t* text) : value(SysAllocString(text)) {}
    ~TaskString() { SysFreeString(value); }
    TaskString(const TaskString&) = delete;
    TaskString& operator=(const TaskString&) = delete;
    operator BSTR() const { return value; }
};

inline HRESULT Connect(ComPtr<ITaskService>& service, ComPtr<ITaskFolder>& root) {
    auto hr = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&service));
    VARIANT local{};
    if (SUCCEEDED(hr)) hr = service->Connect(local, local, local, local);
    if (SUCCEEDED(hr)) hr = service->GetFolder(TaskString(L"\\"), &root);
    return hr;
}

inline HRESULT CheckTask() {
    ComPtr<ITaskService> service;
    ComPtr<ITaskFolder> root;
    ComPtr<IRegisteredTask> task;
    VARIANT_BOOL enabled = VARIANT_FALSE;
    auto hr = Connect(service, root);
    if (SUCCEEDED(hr)) hr = root->GetTask(TaskString(taskName), &task);
    if (SUCCEEDED(hr)) hr = task->get_Enabled(&enabled);
    if (SUCCEEDED(hr) && enabled != VARIANT_TRUE) return E_ACCESSDENIED;
    return hr;
}

struct Schedule {
    std::uint64_t since = 0;
    std::uint64_t nextRequest = 0;

    bool ready(std::uint64_t now, bool requested, unsigned outputs, unsigned faults) {
        if (!requested || outputs || faults < 2) {
            since = 0;
            return false;
        }
        if (!since) since = now;
        if (now - since < confirmationMs || now < nextRequest) return false;
        nextRequest = now + cooldownMs;
        return true;
    }
};

struct Request {
    std::atomic<HRESULT> result{E_PENDING};
    LONG exitCode = 0;
};

inline HRESULT RunTask(LONG& exitCode) {
    ComPtr<ITaskService> service;
    ComPtr<ITaskFolder> root;
    ComPtr<IRegisteredTask> task;
    ComPtr<IRunningTask> running;
    auto hr = Connect(service, root);
    if (SUCCEEDED(hr)) hr = root->GetTask(TaskString(taskName), &task);
    VARIANT noArguments{};
    if (SUCCEEDED(hr)) hr = task->Run(noArguments, &running);
    if (FAILED(hr)) return hr;
    const auto deadline = GetTickCount64() + 45000;
    do {
        Sleep(500);
        TASK_STATE state = TASK_STATE_UNKNOWN;
        hr = task->get_State(&state);
        if (FAILED(hr)) return hr;
        if (state != TASK_STATE_RUNNING && state != TASK_STATE_QUEUED)
            return task->get_LastTaskResult(&exitCode);
    } while (GetTickCount64() < deadline);
    return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
}

inline std::shared_ptr<Request> RequestRepair() {
    auto request = std::make_shared<Request>();
    std::thread([request] {
        auto hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(hr)) {
            hr = RunTask(request->exitCode);
            CoUninitialize();
        }
        request->result.store(hr, std::memory_order_release);
    }).detach();
    return request;
}
}
