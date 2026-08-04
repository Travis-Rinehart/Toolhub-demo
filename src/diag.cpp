#include "diag.h"
#include "debug_log.h"
#include <cstdio>
#include <cstring>
#include <ctime>
#include <shlobj.h>
#include <windows.h>

namespace Diag {

namespace {

constexpr const char* kDiagFileName = "diag.txt";

char g_action[8] = "A00";
char g_step[8] = {};
bool g_inAction = false;

// Preserved across heartbeats so one file holds status + crash info.
char g_lastCrashBlock[640] = {};
char g_history[4096] = {};

bool GetDiagPath(char* outPath, size_t outPathSize) {
    if (outPath == nullptr || outPathSize == 0) {
        return false;
    }
    char appData[MAX_PATH] = {};
    if (SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appData) != S_OK) {
        return false;
    }
    char folder[MAX_PATH] = {};
    std::snprintf(folder, sizeof(folder), "%s\\AutoNameTool", appData);
    CreateDirectoryA(folder, nullptr);
    std::snprintf(outPath, outPathSize, "%s\\%s", folder, kDiagFileName);
    return true;
}

void QueryPropertiesServiceFingerprint(unsigned long long* sizeOut, unsigned long* timeOut) {
    if (sizeOut != nullptr) {
        *sizeOut = 0;
    }
    if (timeOut != nullptr) {
        *timeOut = 0;
    }

    HMODULE mod = GetModuleHandleA("PropertiesService.zms");
    if (mod == nullptr) {
        return;
    }

    char path[MAX_PATH] = {};
    if (GetModuleFileNameA(mod, path, MAX_PATH) == 0) {
        return;
    }

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fad)) {
        return;
    }

    if (sizeOut != nullptr) {
        *sizeOut = (static_cast<unsigned long long>(fad.nFileSizeHigh) << 32) |
                   fad.nFileSizeLow;
    }
    if (timeOut != nullptr) {
        *timeOut = fad.ftLastWriteTime.dwLowDateTime;
    }
}

void FormatTimestamp(char* out, size_t outSize) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    time_t now = time(nullptr);
    tm localNow{};
    localtime_s(&localNow, &now);
    strftime(out, outSize, "%Y-%m-%d %H:%M:%S", &localNow);
}

void AppendHistoryLine(const char* line) {
    if (line == nullptr || line[0] == '\0') {
        return;
    }
    const size_t lineLen = std::strlen(line);
    const size_t curLen = std::strlen(g_history);
    // Keep newest history; drop from the front if full.
    if (curLen + lineLen + 1 >= sizeof(g_history)) {
        const size_t drop = (lineLen + 1 < sizeof(g_history) / 2) ? (lineLen + 1)
                                                                  : (sizeof(g_history) / 2);
        if (drop < curLen) {
            std::memmove(g_history, g_history + drop, curLen - drop + 1);
        } else {
            g_history[0] = '\0';
        }
    }
    const size_t used = std::strlen(g_history);
    strncat_s(g_history, sizeof(g_history), line, _TRUNCATE);
    (void)used;
}

void RewriteDiagFile(const char* statusOrigin, unsigned long exceptionCode, void* faultAddress,
                     bool recordCrash) {
    char path[MAX_PATH] = {};
    if (!GetDiagPath(path, sizeof(path))) {
        return;
    }

    unsigned long long psSize = 0;
    unsigned long psTime = 0;
    QueryPropertiesServiceFingerprint(&psSize, &psTime);

    char stamp[32] = {};
    FormatTimestamp(stamp, sizeof(stamp));

    const char* action = g_action[0] != '\0' ? g_action : Action::Unknown;
    const char* step = g_step[0] != '\0' ? g_step : "-";
    const char* origin = statusOrigin != nullptr ? statusOrigin : "-";

    if (recordCrash) {
        std::snprintf(g_lastCrashBlock, sizeof(g_lastCrashBlock),
                      "time=%s\n"
                      "build=%s\n"
                      "action=%s\n"
                      "step=%s\n"
                      "ex=0x%08lX\n"
                      "addr=%p\n"
                      "origin=%s\n"
                      "tid=%lu\n"
                      "ps_size=%llu\n"
                      "ps_time=0x%08lX\n",
                      stamp, kBuildId, action, step, exceptionCode, faultAddress, origin,
                      GetCurrentThreadId(), psSize, psTime);

        char histLine[256] = {};
        std::snprintf(histLine, sizeof(histLine),
                      "%s CRASH build=%s action=%s step=%s ex=0x%08lX addr=%p origin=%s\n", stamp,
                      kBuildId, action, step, exceptionCode, faultAddress, origin);
        AppendHistoryLine(histLine);
    }

    FILE* file = nullptr;
    if (fopen_s(&file, path, "w") != 0 || file == nullptr) {
        return;
    }

    fprintf(file,
            "# ToolHub diagnostics — send this whole file if ZModeler crashes.\n"
            "# Codes are opaque; only the developer can decode them.\n"
            "\n"
            "[STATUS]\n"
            "time=%s\n"
            "build=%s\n"
            "action=%s\n"
            "step=%s\n"
            "origin=%s\n"
            "tid=%lu\n"
            "ps_size=%llu\n"
            "ps_time=0x%08lX\n"
            "\n",
            stamp, kBuildId, action, step, origin, GetCurrentThreadId(), psSize, psTime);

    fprintf(file, "[LAST_CRASH]\n");
    if (g_lastCrashBlock[0] != '\0') {
        fputs(g_lastCrashBlock, file);
    } else {
        fputs("none\n", file);
    }
    fprintf(file, "\n[HISTORY]\n");
    if (g_history[0] != '\0') {
        fputs(g_history, file);
    } else {
        fputs("none\n", file);
    }

    fflush(file);
    fclose(file);
}

} // namespace

void Init() {
    g_action[0] = '\0';
    std::snprintf(g_action, sizeof(g_action), "%s", Action::Unknown);
    g_step[0] = '\0';
    g_inAction = false;
    g_lastCrashBlock[0] = '\0';
    g_history[0] = '\0';
    WriteHeartbeat();
}

void Shutdown() {
    g_inAction = false;
    g_step[0] = '\0';
}

void Begin(const char* actionCode) {
    if (actionCode == nullptr || actionCode[0] == '\0') {
        actionCode = Action::Unknown;
    }
    std::snprintf(g_action, sizeof(g_action), "%s", actionCode);
    g_step[0] = '\0';
    g_inAction = true;
    WriteHeartbeat();
    DebugLog::Step("DIAG", "begin %s", g_action);
}

void End() {
    g_inAction = false;
    g_step[0] = '\0';
    DebugLog::Step("DIAG", "end %s", g_action);
    std::snprintf(g_action, sizeof(g_action), "%s", Action::Unknown);
    WriteHeartbeat();
}

void SetStep(const char* stepCode) {
    if (stepCode == nullptr) {
        stepCode = "";
    }
    std::snprintf(g_step, sizeof(g_step), "%s", stepCode);
    WriteHeartbeat();
    DebugLog::Step("DIAG", ">> %s action=%s", g_step, g_action);
}

void StepDone() {
    DebugLog::Step("DIAG", "<< %s action=%s", g_step[0] != '\0' ? g_step : "-", g_action);
    g_step[0] = '\0';
    WriteHeartbeat();
}

const char* CurrentAction() {
    return g_action;
}

const char* CurrentStep() {
    return g_step;
}

void WriteHeartbeat() {
    RewriteDiagFile("heartbeat", 0, nullptr, false);
}

void OnCrash(unsigned long exceptionCode, void* faultAddress, const char* origin) {
    RewriteDiagFile(origin != nullptr ? origin : "crash", exceptionCode, faultAddress, true);
}

Scope::Scope(const char* actionCode) {
    Begin(actionCode);
}

Scope::~Scope() {
    End();
}

} // namespace Diag
