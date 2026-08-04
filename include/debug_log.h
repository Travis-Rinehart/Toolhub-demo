// debug_log.h
//
// Debug helper: log file (always) + optional console window.
// Use Step() during plugin load — it flushes the file immediately so the
// last line in AutoNameTool_debug.log shows exactly where a hang occurred.

#pragma once
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <ctime>

#ifndef AUTONAMETOOL_ENABLE_DEBUG_CONSOLE
#define AUTONAMETOOL_ENABLE_DEBUG_CONSOLE 0
#endif

// Verbose plaintext log next to the .zmp (dev only). Production customers get opaque
// codes in %AppData%\AutoNameTool\ via Diag — see DIAG_STEP_MAP.md.
#ifndef AUTONAMETOOL_VERBOSE_LOG
#define AUTONAMETOOL_VERBOSE_LOG 0
#endif

namespace DebugLog {

inline FILE* g_logFile = nullptr;
inline bool g_consoleOpen = false;

inline bool VerboseEnabled() {
#if AUTONAMETOOL_VERBOSE_LOG
    return true;
#else
    static int cached = -1;
    if (cached < 0) {
        char value[8] = {};
        cached = (GetEnvironmentVariableA("AUTONAMETOOL_VERBOSE", value, sizeof(value)) > 0) ? 1 : 0;
    }
    return cached != 0;
#endif
}

inline void GetLogFilePath(char* outPath, size_t outPathSize) {
    char modulePath[MAX_PATH] = {};
    HMODULE hSelf = nullptr;

    GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
        reinterpret_cast<LPCSTR>(&GetLogFilePath),
        &hSelf);
    GetModuleFileNameA(hSelf, modulePath, MAX_PATH);

    char* lastSlash = strrchr(modulePath, '\\');
    if (lastSlash) {
        *(lastSlash + 1) = '\0';
    } else {
        modulePath[0] = '\0';
    }

    snprintf(outPath, outPathSize, "%sAutoNameTool_debug.log", modulePath);
}

// Log file only — safe to call at the very start of DllMain (before AllocConsole).
// No-ops in production unless AUTONAMETOOL_VERBOSE=1 is set in the environment.
inline void OpenFileOnly() {
    if (!VerboseEnabled()) {
        return;
    }
    if (!g_logFile) {
        char path[MAX_PATH] = {};
        GetLogFilePath(path, sizeof(path));
        fopen_s(&g_logFile, path, "a");
        if (g_logFile) {
            fprintf(g_logFile, "\n--- AutoNameTool session ---\n");
            fflush(g_logFile);
        }
    }
}

inline void OpenConsoleOnly() {
#if AUTONAMETOOL_ENABLE_DEBUG_CONSOLE
    if (!g_consoleOpen) {
        AllocConsole();
        SetConsoleTitleA("AutoNameTool - Debug Console");

        FILE* dummy = nullptr;
        freopen_s(&dummy, "CONOUT$", "w", stdout);
        freopen_s(&dummy, "CONOUT$", "w", stderr);

        g_consoleOpen = true;
    }
#endif
}

inline void Open() {
    OpenFileOnly();
    OpenConsoleOnly();
}

// Numbered checkpoint — always flushes the log file immediately.
inline void Step(const char* stepId, const char* fmt, ...) {
    if (!VerboseEnabled() && g_logFile == nullptr) {
        return;
    }

    char timeBuf[32] = {};
    time_t now = time(nullptr);
    tm localNow{};
    localtime_s(&localNow, &now);
    strftime(timeBuf, sizeof(timeBuf), "%H:%M:%S", &localNow);

    const DWORD threadId = GetCurrentThreadId();
    const ULONGLONG tick = GetTickCount64();

    char message[1024] = {};
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

    if (g_logFile) {
        fprintf(g_logFile, "[%s][tid=%lu][tick=%llu][%s] %s\n",
                timeBuf, threadId, tick, stepId, message);
        fflush(g_logFile);
    }
    if (g_consoleOpen) {
        printf("[%s][tid=%lu][tick=%llu][%s] %s\n",
               timeBuf, threadId, tick, stepId, message);
    }
}

inline void Print(const char* fmt, ...) {
    if (!VerboseEnabled() && g_logFile == nullptr) {
        return;
    }

    char timeBuf[32] = {};
    time_t now = time(nullptr);
    tm localNow{};
    localtime_s(&localNow, &now);
    strftime(timeBuf, sizeof(timeBuf), "%H:%M:%S", &localNow);

    char message[1024] = {};
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

    if (g_consoleOpen) {
        printf("[%s] %s\n", timeBuf, message);
    }
    if (g_logFile) {
        fprintf(g_logFile, "[%s] %s\n", timeBuf, message);
        fflush(g_logFile);
    }
}

inline void Flush() {
    if (g_logFile != nullptr) {
        fflush(g_logFile);
    }
    if (g_consoleOpen) {
        fflush(stdout);
        fflush(stderr);
    }
}

inline void Close() {
    Flush();
    if (g_logFile) {
        fclose(g_logFile);
        g_logFile = nullptr;
    }
    if (g_consoleOpen) {
        FreeConsole();
        g_consoleOpen = false;
    }
}

} // namespace DebugLog
