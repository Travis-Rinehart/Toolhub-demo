#include "crash_trace.h"
#include "diag.h"
#include "debug_log.h"
#include <cstdio>
#include <cstring>
#include <windows.h>

namespace CrashTrace {

namespace {

PVOID g_vectored = nullptr;
char g_lastStep[160] = {};

void LogException(const char* origin, DWORD code, void* address) {
    Diag::OnCrash(static_cast<unsigned long>(code), address, origin);
    DebugLog::Step("CRASH",
                   "%s code=0x%08lX at %p lastStep=\"%s\" action=%s tid=%lu",
                   origin, static_cast<unsigned long>(code), address, g_lastStep,
                   Diag::CurrentAction(), GetCurrentThreadId());
    DebugLog::Flush();
}

LONG CALLBACK VectoredHandler(PEXCEPTION_POINTERS info) {
    if (info == nullptr || info->ExceptionRecord == nullptr) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    const DWORD code = info->ExceptionRecord->ExceptionCode;
    if (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_ILLEGAL_INSTRUCTION ||
        code == EXCEPTION_STACK_OVERFLOW || code == EXCEPTION_IN_PAGE_ERROR ||
        code == EXCEPTION_ARRAY_BOUNDS_EXCEEDED || code == EXCEPTION_DATATYPE_MISALIGNMENT) {
        LogException("vectored", code, info->ExceptionRecord->ExceptionAddress);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

LONG WINAPI UnhandledFilter(PEXCEPTION_POINTERS info) {
    if (info != nullptr && info->ExceptionRecord != nullptr) {
        LogException("unhandled", info->ExceptionRecord->ExceptionCode,
                     info->ExceptionRecord->ExceptionAddress);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

} // namespace

void Install() {
    if (g_vectored == nullptr) {
        g_vectored = AddVectoredExceptionHandler(1, VectoredHandler);
        SetUnhandledExceptionFilter(UnhandledFilter);
        DebugLog::Step("CRASH-TRACE", "vectored + unhandled exception logging enabled");
    }
}

void Uninstall() {
    if (g_vectored != nullptr) {
        RemoveVectoredExceptionHandler(g_vectored);
        g_vectored = nullptr;
    }
}

void SetStep(const char* step) {
    if (step == nullptr) {
        step = "";
    }
    std::snprintf(g_lastStep, sizeof(g_lastStep), "%s", step);
    Diag::SetStep(step);
}

void StepDone(const char* step) {
    (void)step;
    Diag::StepDone();
    g_lastStep[0] = '\0';
}

bool GuardVoid(const char* step, void (*fn)(void*), void* ctx) {
    SetStep(step);
    bool ok = true;
    __try {
        if (fn != nullptr) {
            fn(ctx);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LogException("seh", GetExceptionCode(), nullptr);
        ok = false;
    }
    StepDone(step);
    return ok;
}

int GuardInt(const char* step, int (*fn)(void*), void* ctx) {
    SetStep(step);
    int result = kGuardFault;
    __try {
        result = (fn != nullptr) ? fn(ctx) : kGuardFault;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LogException("seh", GetExceptionCode(), nullptr);
        result = kGuardFault;
    }
    StepDone(step);
    return result;
}

} // namespace CrashTrace
