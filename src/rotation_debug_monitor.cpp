#include "rotation_debug_monitor.h"
#include "angle_dialog.h"
#include "debug_log.h"
#include "selection_sync.h"
#include "zm_types.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <vector>

namespace {

constexpr UINT_PTR kMonitorTimerId = 0xA201;
constexpr UINT kPollIntervalMs = 100;
constexpr float kMatrixEpsilon = 0.00005f;
constexpr float kPositionEpsilon = 0.0001f;

using Fn_AddRef = void (*)(void* self);
using Fn_Release = uint64_t (*)(void* self);
using QI = ZRESULT (*)(void* self, const char* name, void** out);
using Fn_GetChildren = ZRESULT (*)(void* self, void** outCollection);

struct Mat4 {
    float m[4][4];
};

Mat4 ReadMat4(const ZMatrix& matrix) {
    Mat4 out{};
    std::memcpy(&out, &matrix, sizeof(Mat4));
    return out;
}

void ReleaseObj(void* obj) {
    if (obj != nullptr) {
        vtable_call<Fn_Release>(obj, 0x08)(obj);
    }
}

void ReleaseNode(scene::INode* node) {
    ReleaseObj(node);
}

void AddRefNode(scene::INode* node) {
    if (node != nullptr) {
        vtable_call<Fn_AddRef>(node, 0x00)(node);
    }
}

bool ReadNodeName(scene::INode* node, char* outName, size_t outSize) {
    if (outSize > 0) {
        outName[0] = '\0';
    }

    void* named = nullptr;
    if (vtable_call<QI>(node, 0x10)(node, "core::INamed", &named) != ZR_OK || named == nullptr) {
        return false;
    }

    ZString title;
    using GetTitle = void (*)(void* self, ZString* out);
    vtable_call<GetTitle>(named, 0x30)(named, &title);

    const char* text = title;
    if (text != nullptr && outSize > 0) {
        std::snprintf(outName, outSize, "%s", text);
    }

    ReleaseObj(named);
    return text != nullptr && text[0] != '\0';
}

float MaxMatDiff(const Mat4& a, const Mat4& b) {
    float maxDiff = 0.f;
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            maxDiff = std::fmax(maxDiff, std::fabs(a.m[row][col] - b.m[row][col]));
        }
    }
    return maxDiff;
}

float WorldPosDiff(const Mat4& a, const Mat4& b) {
    const float dx = a.m[3][0] - b.m[3][0];
    const float dy = a.m[3][1] - b.m[3][1];
    const float dz = a.m[3][2] - b.m[3][2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

struct NodeTransformSnap {
    scene::INode* node = nullptr;
    char name[128]{};
    bool hasTransform = false;
    Mat4 local{};
    Mat4 world{};
};

struct MonitorState {
    bool running = false;
    FILE* traceFile = nullptr;
    std::vector<NodeTransformSnap> lastSnaps;
    ULONGLONG sessionStartTick = 0;
    int pollCount = 0;

    HWND trackedDialog = nullptr;
    HWND trackedEdit = nullptr;
    char dialogTitle[256]{};
    char lastEditText[128]{};
    bool dialogOpen = false;
    ULONGLONG dialogOpenTick = 0;
    ULONGLONG lastEditChangeTick = 0;
    char pendingAngleText[128]{};

    bool transformInProgress = false;
    std::vector<NodeTransformSnap> preTransformSnaps;
};

MonitorState g_state;

void GetTraceFilePath(char* outPath, size_t outPathSize) {
    char modulePath[MAX_PATH] = {};
    HMODULE hSelf = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                       reinterpret_cast<LPCSTR>(&GetTraceFilePath), &hSelf);
    GetModuleFileNameA(hSelf, modulePath, MAX_PATH);

    char* lastSlash = std::strrchr(modulePath, '\\');
    if (lastSlash != nullptr) {
        *(lastSlash + 1) = '\0';
    } else {
        modulePath[0] = '\0';
    }

    std::snprintf(outPath, outPathSize, "%sAutoNameTool_rotation_trace.log", modulePath);
}

void TraceLine(const char* eventId, const char* fmt, ...) {
    char timeBuf[32] = {};
    const time_t now = time(nullptr);
    tm localNow{};
    localtime_s(&localNow, &now);
    strftime(timeBuf, sizeof(timeBuf), "%H:%M:%S", &localNow);

    const ULONGLONG tick = GetTickCount64();
    const ULONGLONG rel =
        g_state.sessionStartTick > 0 ? tick - g_state.sessionStartTick : 0;

    char message[2048] = {};
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

    if (g_state.traceFile != nullptr) {
        fprintf(g_state.traceFile, "[%s][+%llums][%s] %s\n", timeBuf,
                static_cast<unsigned long long>(rel), eventId, message);
        fflush(g_state.traceFile);
    }

    DebugLog::Print("[ROT-TRACE][%s] %s", eventId, message);
}

void LogMatrixBlock(const char* indent, const char* label, const Mat4& mat) {
    TraceLine("MATRIX", "%s%s pos=(%.6f, %.6f, %.6f)", indent, label, mat.m[3][0],
              mat.m[3][1], mat.m[3][2]);
    TraceLine("MATRIX", "%s  row0=(%.6f, %.6f, %.6f)", indent, mat.m[0][0], mat.m[0][1],
              mat.m[0][2]);
    TraceLine("MATRIX", "%s  row1=(%.6f, %.6f, %.6f)", indent, mat.m[1][0], mat.m[1][1],
              mat.m[1][2]);
    TraceLine("MATRIX", "%s  row2=(%.6f, %.6f, %.6f)", indent, mat.m[2][0], mat.m[2][1],
              mat.m[2][2]);
}

void LogNodeSnap(const char* eventId, const char* role, const NodeTransformSnap& snap) {
    TraceLine(eventId, "%s node \"%s\" ptr=%p transform=%s", role, snap.name, snap.node,
              snap.hasTransform ? "yes" : "no");
    if (snap.hasTransform) {
        LogMatrixBlock("  ", "LOCAL", snap.local);
        LogMatrixBlock("  ", "WORLD", snap.world);
    }
}

bool ReadNodeSnap(scene::INode* node, NodeTransformSnap& out) {
    out.node = node;
    out.name[0] = '\0';
    ReadNodeName(node, out.name, sizeof(out.name));

    void* transformable = nullptr;
    out.hasTransform =
        vtable_call<QI>(node, 0x10)(node, "scene::ITransformable", &transformable) == ZR_OK &&
        transformable != nullptr;

    if (out.hasTransform) {
        ZMatrix local{};
        ZMatrix world{};
        scene::getITransformableMatrix(reinterpret_cast<ZUnknown*>(node), local);
        scene::getNodeToWorldTransform(node, world);
        out.local = ReadMat4(local);
        out.world = ReadMat4(world);
    } else {
        out.local = Mat4{};
        out.world = Mat4{};
    }

    ReleaseObj(transformable);
    return true;
}

bool ResetChildIterator(void* collection) {
    if (collection == nullptr) {
        return false;
    }

    auto* coll = reinterpret_cast<long long*>(collection);
    if (coll[1] == 0) {
        return false;
    }

    using FnReset = ZRESULT (*)(void* iterState);
    auto reset = *reinterpret_cast<FnReset*>(reinterpret_cast<char*>(coll[1]) + 0x30);
    if (reset == nullptr) {
        return false;
    }

    return reset(reinterpret_cast<void*>(coll + 1)) == ZR_OK;
}

bool NextChildNode(void* collection, scene::INode** outNode) {
    if (collection == nullptr || outNode == nullptr) {
        return false;
    }

    auto* coll = reinterpret_cast<long long*>(collection);
    if (coll[1] == 0) {
        *outNode = nullptr;
        return false;
    }

    using FnNext = ZRESULT (*)(void* iterState, void** outNode);
    auto next = *reinterpret_cast<FnNext*>(reinterpret_cast<char*>(coll[1]) + 0x48);
    if (next == nullptr) {
        *outNode = nullptr;
        return false;
    }

    void* childObj = nullptr;
    if (next(reinterpret_cast<void*>(coll + 1), &childObj) != ZR_OK || childObj == nullptr) {
        *outNode = nullptr;
        return false;
    }

    *outNode = reinterpret_cast<scene::INode*>(childObj);
    return true;
}

void CollectChildrenSnaps(scene::INode* parent, const char* parentName,
                          std::vector<NodeTransformSnap>& out) {
    void* collection = nullptr;
    if (vtable_call<Fn_GetChildren>(parent, 0x30)(parent, &collection) != ZR_OK ||
        collection == nullptr) {
        return;
    }

    ResetChildIterator(collection);

    scene::INode* child = nullptr;
    while (NextChildNode(collection, &child)) {
        AddRefNode(child);
        NodeTransformSnap snap{};
        ReadNodeSnap(child, snap);
        out.push_back(snap);
        TraceLine("CHILD", "tracking child of \"%s\": \"%s\"", parentName != nullptr ? parentName : "?",
                  snap.name);
        ReleaseNode(child);
        child = nullptr;
    }

    ReleaseObj(collection);
}

bool CollectSelectionSnaps(std::vector<NodeTransformSnap>& out, char* errMsg, size_t errMsgSize) {
    out.clear();
    if (errMsg != nullptr && errMsgSize > 0) {
        errMsg[0] = '\0';
    }

    core::IProcParams* ctx = GetCurrentProcParams();
    if (ctx == nullptr) {
        if (errMsg != nullptr && errMsgSize > 0) {
            std::snprintf(errMsg, errMsgSize, "No scene context — click the 3D view first.");
        }
        return false;
    }

    scene::CSubsetIterator iter;
    if (iter.initialize(ctx, false) != ZR_OK) {
        ReleaseProcParams(ctx);
        if (errMsg != nullptr && errMsgSize > 0) {
            std::snprintf(errMsg, errMsgSize, "Could not read selection.");
        }
        return false;
    }

    while (iter.next()) {
        scene::INode* node = nullptr;
        if (iter.getNode(&node) != ZR_OK || node == nullptr) {
            continue;
        }

        AddRefNode(node);
        NodeTransformSnap snap{};
        ReadNodeSnap(node, snap);
        out.push_back(snap);
        CollectChildrenSnaps(node, snap.name, out);
        ReleaseNode(node);
    }

    ReleaseProcParams(ctx);

    if (out.empty()) {
        if (errMsg != nullptr && errMsgSize > 0) {
            std::snprintf(errMsg, errMsgSize, "Nothing selected — select dummy/mesh first.");
        }
        return false;
    }

    return true;
}

void LogSnapshotSet(const char* eventId, const std::vector<NodeTransformSnap>& snaps) {
    TraceLine(eventId, "--- snapshot (%d node(s)) ---", static_cast<int>(snaps.size()));
    for (const NodeTransformSnap& snap : snaps) {
        LogNodeSnap(eventId, "track", snap);
    }
    TraceLine(eventId, "--- end snapshot ---");
}

bool SnapsEqual(const std::vector<NodeTransformSnap>& a, const std::vector<NodeTransformSnap>& b) {
    if (a.size() != b.size()) {
        return false;
    }

    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].hasTransform != b[i].hasTransform) {
            return false;
        }
        if (!a[i].hasTransform) {
            continue;
        }
        if (MaxMatDiff(a[i].local, b[i].local) > kMatrixEpsilon) {
            return false;
        }
        if (MaxMatDiff(a[i].world, b[i].world) > kMatrixEpsilon) {
            return false;
        }
    }
    return true;
}

float RowDot(const Mat4& a, int rowA, const Mat4& b, int rowB) {
    return a.m[rowA][0] * b.m[rowB][0] + a.m[rowA][1] * b.m[rowB][1] +
           a.m[rowA][2] * b.m[rowB][2];
}

void LogInferredRotation(const Mat4& before, const Mat4& after, float worldPosDrift) {
    const float keepX = std::fabs(RowDot(before, 0, after, 0));
    const float keepY = std::fabs(RowDot(before, 1, after, 1));
    const float keepZ = std::fabs(RowDot(before, 2, after, 2));

    const char* axis = "?";
    if (keepY >= keepX && keepY >= keepZ && keepY > 0.75f) {
        axis = "local Y (green ring)";
    } else if (keepX >= keepY && keepX >= keepZ && keepX > 0.75f) {
        axis = "local X (red ring)";
    } else if (keepZ >= keepX && keepZ >= keepY && keepZ > 0.75f) {
        axis = "local Z (blue ring)";
    }

    const char* pivotHint = (worldPosDrift < 0.01f)
                                ? "in-place (pivot at object — good for siren spin)"
                                : "orbiting (pivot offset — object position moved)";

    TraceLine("INFER", "Likely ~90 deg step around %s | row preserved: X=%.2f Y=%.2f Z=%.2f | %s",
              axis, keepX, keepY, keepZ, pivotHint);
}

void LogTransformDelta(const NodeTransformSnap& before, const NodeTransformSnap& after) {
    TraceLine("TRANSFORM-DELTA", "node \"%s\"", after.name);

    if (before.hasTransform && after.hasTransform) {
        const float localDiff = MaxMatDiff(before.local, after.local);
        const float worldDiff = MaxMatDiff(before.world, after.world);
        const float worldPosDiff = WorldPosDiff(before.world, after.world);
        TraceLine("TRANSFORM-DELTA", "  local max delta=%.6f world max delta=%.6f world pos drift=%.6f",
                  localDiff, worldDiff, worldPosDiff);

        LogInferredRotation(before.local, after.local, worldPosDiff);

        LogMatrixBlock("  ", "LOCAL before", before.local);
        LogMatrixBlock("  ", "LOCAL after ", after.local);
        LogMatrixBlock("  ", "WORLD before", before.world);
        LogMatrixBlock("  ", "WORLD after ", after.world);
    }
}

void UpdateDialogWatch() {
    AngleDialogTarget found{};
    const bool nowOpen = AngleDialog_Find(&found);
    char foundEditText[128] = {};
    if (nowOpen && found.edit != nullptr) {
        GetWindowTextA(found.edit, foundEditText, sizeof(foundEditText));
    }

    if (nowOpen && !g_state.dialogOpen) {
        g_state.dialogOpen = true;
        g_state.trackedDialog = found.dialog;
        g_state.trackedEdit = found.edit;
        g_state.dialogOpenTick = GetTickCount64();
        std::snprintf(g_state.dialogTitle, sizeof(g_state.dialogTitle), "%s", found.title);
        std::snprintf(g_state.lastEditText, sizeof(g_state.lastEditText), "%s", foundEditText);
        std::snprintf(g_state.pendingAngleText, sizeof(g_state.pendingAngleText), "%s",
                      foundEditText);

        char className[64] = {};
        if (found.dialog != nullptr) {
            GetClassNameA(found.dialog, className, sizeof(className));
        }

        TraceLine("DIALOG-OPEN",
                  "ZModeler angle dialog hwnd=%p class=\"%s\" title=\"%s\" edit=%p text=\"%s\"",
                  found.dialog, className, g_state.dialogTitle, found.edit, g_state.lastEditText);
        LogSnapshotSet("DIALOG-OPEN-SNAPSHOT", g_state.lastSnaps);
        return;
    }

    if (nowOpen && g_state.dialogOpen) {
        char currentText[128] = {};
        if (g_state.trackedEdit != nullptr && IsWindow(g_state.trackedEdit)) {
            GetWindowTextA(g_state.trackedEdit, currentText, sizeof(currentText));
        } else if (found.edit != nullptr) {
            g_state.trackedEdit = found.edit;
            GetWindowTextA(found.edit, currentText, sizeof(currentText));
        }

        if (currentText[0] != '\0' && std::strcmp(currentText, g_state.lastEditText) != 0) {
            TraceLine("DIALOG-TYPE", "Angle field changed: \"%s\" -> \"%s\"", g_state.lastEditText,
                      currentText);
            std::snprintf(g_state.lastEditText, sizeof(g_state.lastEditText), "%s", currentText);
            std::snprintf(g_state.pendingAngleText, sizeof(g_state.pendingAngleText), "%s",
                          currentText);
            g_state.lastEditChangeTick = GetTickCount64();
        }
        return;
    }

    if (!nowOpen && g_state.dialogOpen) {
        TraceLine("DIALOG-CLOSE", "Dialog closed title=\"%s\" last typed=\"%s\"",
                  g_state.dialogTitle, g_state.pendingAngleText);

        g_state.dialogOpen = false;
        g_state.trackedDialog = nullptr;
        g_state.trackedEdit = nullptr;
    }
}

void DetectTransformChanges(const std::vector<NodeTransformSnap>& current) {
    if (g_state.lastSnaps.empty()) {
        g_state.lastSnaps = current;
        return;
    }

    if (SnapsEqual(g_state.lastSnaps, current)) {
        if (!g_state.transformInProgress) {
            return;
        }

        TraceLine("TRANSFORM-STABLE", "Matrices settled — logging final result.");

        const size_t count = g_state.preTransformSnaps.size() < g_state.lastSnaps.size()
                                 ? g_state.preTransformSnaps.size()
                                 : g_state.lastSnaps.size();
        for (size_t i = 0; i < count; ++i) {
            if (g_state.preTransformSnaps[i].hasTransform && g_state.lastSnaps[i].hasTransform) {
                const float localDiff =
                    MaxMatDiff(g_state.preTransformSnaps[i].local, g_state.lastSnaps[i].local);
                if (localDiff > kMatrixEpsilon) {
                    LogTransformDelta(g_state.preTransformSnaps[i], g_state.lastSnaps[i]);
                }
            }
        }

        if (g_state.pendingAngleText[0] != '\0') {
            TraceLine("TRANSFORM-APPLIED",
                      "Applied after angle dialog — typed=\"%s\" (see LOCAL/WORLD deltas above)",
                      g_state.pendingAngleText);
        } else {
            TraceLine("TRANSFORM-APPLIED",
                      "Applied (drag or other rotate input — see LOCAL/WORLD deltas above)");
        }

        LogSnapshotSet("TRANSFORM-AFTER", g_state.lastSnaps);
        g_state.transformInProgress = false;
        g_state.preTransformSnaps.clear();
        g_state.pendingAngleText[0] = '\0';
        return;
    }

    if (!g_state.transformInProgress) {
        g_state.transformInProgress = true;
        g_state.preTransformSnaps = g_state.lastSnaps;

        if (g_state.dialogOpen || g_state.pendingAngleText[0] != '\0') {
            TraceLine("TRANSFORM-BEGIN",
                      "Change detected (angle dialog active, typed=\"%s\")",
                      g_state.pendingAngleText);
        } else {
            TraceLine("TRANSFORM-BEGIN", "Change detected (rotate drag or other input).");
        }

        LogSnapshotSet("TRANSFORM-BEFORE", g_state.preTransformSnaps);
    }

    g_state.lastSnaps = current;
}

} // namespace

void RotationDebugMonitor_SetIgnoreHubWindow(HWND hubWindow) {
    AngleDialog_SetIgnoreWindow(hubWindow);
}

void RotationDebugMonitor_Start(HWND hubWindow) {
    if (g_state.running) {
        RotationDebugMonitor_Stop(hubWindow);
    }

    char path[MAX_PATH] = {};
    GetTraceFilePath(path, sizeof(path));
    if (fopen_s(&g_state.traceFile, path, "w") != 0 || g_state.traceFile == nullptr) {
        DebugLog::Print("Rotation trace: could not open %s", path);
        return;
    }

    RotationDebugMonitor_SetIgnoreHubWindow(hubWindow);

    g_state.running = true;
    g_state.sessionStartTick = GetTickCount64();
    g_state.pollCount = 0;
    g_state.lastSnaps.clear();
    g_state.preTransformSnaps.clear();
    g_state.dialogOpen = false;
    g_state.trackedDialog = nullptr;
    g_state.trackedEdit = nullptr;
    g_state.dialogTitle[0] = '\0';
    g_state.lastEditText[0] = '\0';
    g_state.pendingAngleText[0] = '\0';
    g_state.transformInProgress = false;

    TraceLine("MONITOR-START", "Rotation trace session started. Log: %s", path);
    TraceLine("MONITOR-START",
              "Workflow: select node(s) -> Start trace -> Rotate tool -> Shift+click viewport -> "
              "type degrees -> OK. Poll every %ums.", kPollIntervalMs);

    char err[160] = {};
    if (CollectSelectionSnaps(g_state.lastSnaps, err, sizeof(err))) {
        LogSnapshotSet("BASELINE", g_state.lastSnaps);
    } else {
        TraceLine("MONITOR-WARN", "No selection at start (%s). Select nodes before rotating.", err);
    }

    if (hubWindow != nullptr) {
        SetTimer(hubWindow, kMonitorTimerId, kPollIntervalMs, nullptr);
    }
}

void RotationDebugMonitor_Stop(HWND hubWindow) {
    if (hubWindow != nullptr) {
        KillTimer(hubWindow, kMonitorTimerId);
    }

    if (g_state.running) {
        TraceLine("MONITOR-STOP", "Stopped after %d poll(s).", g_state.pollCount);
    }

    g_state.running = false;
    g_state.lastSnaps.clear();
    g_state.preTransformSnaps.clear();
    g_state.dialogOpen = false;

    if (g_state.traceFile != nullptr) {
        fclose(g_state.traceFile);
        g_state.traceFile = nullptr;
    }
}

bool RotationDebugMonitor_IsRunning() {
    return g_state.running;
}

void RotationDebugMonitor_OnTimer() {
    if (!g_state.running) {
        return;
    }

    ++g_state.pollCount;
    UpdateDialogWatch();

    std::vector<NodeTransformSnap> current;
    char err[160] = {};
    if (!CollectSelectionSnaps(current, err, sizeof(err))) {
        if (g_state.pollCount % 50 == 0) {
            TraceLine("MONITOR-POLL", "Waiting for selection... (%s)", err);
        }
        return;
    }

    DetectTransformChanges(current);
}

void RotationDebugMonitor_SnapshotNow(const char* label) {
    if (g_state.traceFile == nullptr) {
        char path[MAX_PATH] = {};
        GetTraceFilePath(path, sizeof(path));
        if (fopen_s(&g_state.traceFile, path, "a") != 0 || g_state.traceFile == nullptr) {
            DebugLog::Print("Rotation trace snapshot: could not open %s", path);
            return;
        }
    }

    std::vector<NodeTransformSnap> snaps;
    char err[160] = {};
    const char* event = label != nullptr ? label : "SNAPSHOT";
    if (!CollectSelectionSnaps(snaps, err, sizeof(err))) {
        TraceLine(event, "Snapshot failed: %s", err);
        return;
    }

    LogSnapshotSet(event, snaps);
    g_state.lastSnaps = snaps;
}
