#include "ui_dispatch.h"
#include "debug_log.h"
#include <commctrl.h>
#include <cstring>
#include <new>

#pragma comment(lib, "comctl32.lib")

namespace {

constexpr UINT_PTR kDispatchTimerId = 0xA717;
constexpr UINT     kUiTaskMessage   = WM_APP + 0xA717;
constexpr const char* kWorkPropName = "ANT_UI_WORK";
constexpr const char* kSubclassProp = "ANT_UI_SUB";

struct PendingWork {
    UiTaskFn fn;
    void*    ctx;
    HANDLE   doneEvent;
};

struct SyncUiWork {
    UiTaskFn fn;
    void*    ctx;
};

HWND  g_uiHwnd   = nullptr;
DWORD g_uiThread = 0;

thread_local int g_dispatchDepth = 0;

BOOL CALLBACK FindZModelerTopLevel(HWND hwnd, LPARAM) {
    if (!IsWindowVisible(hwnd)) {
        return TRUE;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) {
        return TRUE;
    }

    char title[256] = {};
    GetWindowTextA(hwnd, title, sizeof(title));
    if (std::strstr(title, "ZModeler") != nullptr) {
        g_uiHwnd = hwnd;
        return FALSE;
    }
    return TRUE;
}

HWND ResolveUiHwnd() {
    if (g_uiHwnd != nullptr && IsWindow(g_uiHwnd)) {
        return g_uiHwnd;
    }

    g_uiHwnd = nullptr;
    g_uiThread = 0;
    EnumWindows(FindZModelerTopLevel, 0);
    if (g_uiHwnd != nullptr) {
        GetWindowThreadProcessId(g_uiHwnd, &g_uiThread);
        DebugLog::Print("ui dispatch: ZModeler main hwnd=%p tid=%lu", g_uiHwnd, g_uiThread);
    }
    return g_uiHwnd;
}

void EnsureWindowSubclass(HWND hwnd) {
    if (hwnd == nullptr || !IsWindow(hwnd)) {
        return;
    }
    if (GetPropA(hwnd, kSubclassProp) != nullptr) {
        return;
    }
    if (SetWindowSubclass(hwnd, [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                   DWORD_PTR) -> LRESULT {
            if (msg == kUiTaskMessage) {
                auto* work = reinterpret_cast<SyncUiWork*>(wp);
                if (work != nullptr && work->fn != nullptr) {
                    g_dispatchDepth++;
                    __try {
                        work->fn(work->ctx);
                    } __except (EXCEPTION_EXECUTE_HANDLER) {
                        DebugLog::Print("ui dispatch: SEH in strict task (code=0x%08lx)",
                                        static_cast<unsigned long>(GetExceptionCode()));
                    }
                    g_dispatchDepth--;
                }
                return 0;
            }
            return DefSubclassProc(hwnd, msg, wp, lp);
        },
                          1, 0) != FALSE) {
        SetPropA(hwnd, kSubclassProp, reinterpret_cast<HANDLE>(1));
    }
}

VOID CALLBACK UiThreadTimerProc(HWND hwnd, UINT /*msg*/, UINT_PTR timerId, DWORD /*tick*/) {
    if (timerId != kDispatchTimerId) {
        return;
    }

    KillTimer(hwnd, kDispatchTimerId);

    auto* work = reinterpret_cast<PendingWork*>(GetPropA(hwnd, kWorkPropName));
    RemovePropA(hwnd, kWorkPropName);
    if (work == nullptr) {
        return;
    }

    g_uiThread = GetCurrentThreadId();
    DebugLog::Print("ui dispatch: timer fired on tid=%lu", g_uiThread);

    g_dispatchDepth++;
    __try {
        if (work->fn != nullptr) {
            work->fn(work->ctx);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        DebugLog::Print("ui dispatch: SEH in UI task (code=0x%08lx)",
                        static_cast<unsigned long>(GetExceptionCode()));
    }
    g_dispatchDepth--;

    if (work->doneEvent != nullptr) {
        SetEvent(work->doneEvent);
    }
    delete work;
}

bool DispatchViaTimer(HWND hwnd, UiTaskFn fn, void* ctx) {
    auto* work = new (std::nothrow) PendingWork{fn, ctx, CreateEventA(nullptr, TRUE, FALSE, nullptr)};
    if (work == nullptr) {
        DebugLog::Print("ui dispatch: alloc failed — running inline");
        fn(ctx);
        return false;
    }
    if (work->doneEvent == nullptr) {
        DebugLog::Print("ui dispatch: CreateEvent failed — running inline");
        delete work;
        fn(ctx);
        return false;
    }

    if (GetPropA(hwnd, kWorkPropName) != nullptr) {
        DebugLog::Print("ui dispatch: busy — running inline on tid=%lu", GetCurrentThreadId());
        delete work;
        fn(ctx);
        return false;
    }

    SetPropA(hwnd, kWorkPropName, work);

    DWORD tid = 0;
    GetWindowThreadProcessId(hwnd, &tid);
    DebugLog::Print("ui dispatch: SetTimer hwnd=%p -> tid=%lu (from %lu)", hwnd, tid,
                    GetCurrentThreadId());

    if (SetTimer(hwnd, kDispatchTimerId, 1, UiThreadTimerProc) == 0) {
        DebugLog::Print("ui dispatch: SetTimer failed (%lu) — running inline", GetLastError());
        RemovePropA(hwnd, kWorkPropName);
        delete work;
        fn(ctx);
        return false;
    }

    const DWORD wait = WaitForSingleObject(work->doneEvent, 30000);
    CloseHandle(work->doneEvent);
    work->doneEvent = nullptr;

    if (wait != WAIT_OBJECT_0) {
        DebugLog::Print("ui dispatch: timed out (wait=%lu)", wait);
        KillTimer(hwnd, kDispatchTimerId);
        RemovePropA(hwnd, kWorkPropName);
        delete work;
        return false;
    }

    return true;
}

} // namespace

DWORD GetZModelerUiThreadId() {
    ResolveUiHwnd();
    return g_uiThread;
}

HWND GetZModelerUiHwnd() {
    return ResolveUiHwnd();
}

bool IsOnZModelerUiDispatchThread() {
    return g_dispatchDepth > 0;
}

bool RunOnWindowUiThreadStrict(HWND hwnd, UiTaskFn fn, void* ctx) {
    if (fn == nullptr) {
        return false;
    }

    if (hwnd == nullptr || !IsWindow(hwnd)) {
        DebugLog::Print("ui dispatch: strict — invalid hwnd, inline tid=%lu", GetCurrentThreadId());
        fn(ctx);
        return false;
    }

    DWORD tid = 0;
    GetWindowThreadProcessId(hwnd, &tid);
    if (tid != 0 && tid == GetCurrentThreadId()) {
        fn(ctx);
        return true;
    }

    EnsureWindowSubclass(hwnd);
    SyncUiWork work{fn, ctx};
    DebugLog::Print("ui dispatch: SendMessage hwnd=%p -> tid=%lu (from %lu)", hwnd, tid,
                    GetCurrentThreadId());
    SendMessage(hwnd, kUiTaskMessage, reinterpret_cast<WPARAM>(&work), 0);
    return true;
}

bool RunOnWindowUiThread(HWND hwnd, UiTaskFn fn, void* ctx) {
    if (fn == nullptr) {
        return false;
    }

    if (g_dispatchDepth > 0) {
        return RunOnWindowUiThreadStrict(hwnd, fn, ctx);
    }

    if (hwnd == nullptr || !IsWindow(hwnd)) {
        DebugLog::Print("ui dispatch: invalid hwnd — running on current thread %lu",
                        GetCurrentThreadId());
        fn(ctx);
        return false;
    }

    DWORD tid = 0;
    GetWindowThreadProcessId(hwnd, &tid);
    if (tid != 0 && tid == GetCurrentThreadId()) {
        fn(ctx);
        return true;
    }

    return DispatchViaTimer(hwnd, fn, ctx);
}

bool RunOnZModelerUiThread(UiTaskFn fn, void* ctx) {
    return RunOnWindowUiThread(ResolveUiHwnd(), fn, ctx);
}
