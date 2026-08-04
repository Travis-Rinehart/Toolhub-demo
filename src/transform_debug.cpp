#include "transform_debug.h"
#include "debug_log.h"
#include "selection_sync.h"
#include "zm_types.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace {

struct Mat4 {
    float m[4][4];
};

using Fn_AddRef = void (*)(void* self);
using Fn_Release = uint64_t (*)(void* self);
using QI = ZRESULT (*)(void* self, const char* name, void** out);
using Fn_GetParent = ZRESULT (*)(void* self, scene::INode** out);

FILE* g_traceFile = nullptr;
ULONGLONG g_sessionStartTick = 0;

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

    std::snprintf(outPath, outPathSize, "%sAutoNameTool_transform_debug.log", modulePath);
}

Mat4 ReadMat4(const ZMatrix& matrix) {
    Mat4 out{};
    std::memcpy(&out, &matrix, sizeof(Mat4));
    return out;
}

void ScaleFromMatrix(const Mat4& mat, float* sx, float* sy, float* sz) {
    auto len = [](float x, float y, float z) {
        return std::sqrt(x * x + y * y + z * z);
    };
    *sx = len(mat.m[0][0], mat.m[1][0], mat.m[2][0]);
    *sy = len(mat.m[0][1], mat.m[1][1], mat.m[2][1]);
    *sz = len(mat.m[0][2], mat.m[1][2], mat.m[2][2]);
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

    vtable_call<Fn_Release>(named, 0x08)(named);
    return text != nullptr && text[0] != '\0';
}

void ReleaseObj(void* obj) {
    if (obj != nullptr) {
        vtable_call<Fn_Release>(obj, 0x08)(obj);
    }
}

scene::INode* GetParentNode(scene::INode* node) {
    scene::INode* parent = nullptr;
    if (vtable_call<Fn_GetParent>(node, 0x20)(node, &parent) != ZR_OK) {
        return nullptr;
    }
    return parent;
}

void LogMatrixBlock(const char* indent, const char* label, const Mat4& mat) {
    float sx = 0.f;
    float sy = 0.f;
    float sz = 0.f;
    ScaleFromMatrix(mat, &sx, &sy, &sz);

    TransformDebugLine(
        "MATRIX",
        "%s%s pos=(%.6f, %.6f, %.6f) estScale=(%.6f, %.6f, %.6f)", indent, label, mat.m[3][0],
        mat.m[3][1], mat.m[3][2], sx, sy, sz);
    TransformDebugLine("MATRIX", "%s  row0=(%.6f, %.6f, %.6f, %.6f)", indent, mat.m[0][0],
                       mat.m[0][1], mat.m[0][2], mat.m[0][3]);
    TransformDebugLine("MATRIX", "%s  row1=(%.6f, %.6f, %.6f, %.6f)", indent, mat.m[1][0],
                       mat.m[1][1], mat.m[1][2], mat.m[1][3]);
    TransformDebugLine("MATRIX", "%s  row2=(%.6f, %.6f, %.6f, %.6f)", indent, mat.m[2][0],
                       mat.m[2][1], mat.m[2][2], mat.m[2][3]);
}

} // namespace

void TransformDebugEnsureOpen() {
    if (g_traceFile != nullptr) {
        return;
    }

    char path[MAX_PATH] = {};
    GetTraceFilePath(path, sizeof(path));
    fopen_s(&g_traceFile, path, "a");
    g_sessionStartTick = GetTickCount64();

    if (g_traceFile != nullptr) {
        fprintf(g_traceFile, "\n--- transform debug session ---\n");
        fflush(g_traceFile);
    }
}

void TransformDebugLine(const char* eventId, const char* fmt, ...) {
    TransformDebugEnsureOpen();

    char timeBuf[32] = {};
    const time_t now = time(nullptr);
    tm localNow{};
    localtime_s(&localNow, &now);
    strftime(timeBuf, sizeof(timeBuf), "%H:%M:%S", &localNow);

    const ULONGLONG tick = GetTickCount64();
    const ULONGLONG rel =
        g_sessionStartTick > 0 ? tick - g_sessionStartTick : 0;

    char message[2048] = {};
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

    if (g_traceFile != nullptr) {
        fprintf(g_traceFile, "[%s][+%llums][%s] %s\n", timeBuf,
                static_cast<unsigned long long>(rel), eventId, message);
        fflush(g_traceFile);
    }

    DebugLog::Print("[XFORM][%s] %s", eventId, message);
}

void TransformDebugLogNode(scene::INode* node, const char* eventId, const char* role) {
    if (node == nullptr) {
        TransformDebugLine(eventId, "%s node=null", role);
        return;
    }

    char name[128];
    ReadNodeName(node, name, sizeof(name));

    char parentName[128];
    parentName[0] = '\0';
    scene::INode* parent = GetParentNode(node);
    if (parent != nullptr) {
        ReadNodeName(parent, parentName, sizeof(parentName));
    }

    void* mesh = nullptr;
    const bool isMesh =
        vtable_call<QI>(node, 0x10)(node, "scene::IMeshNode", &mesh) == ZR_OK && mesh != nullptr;
    ReleaseObj(mesh);

    void* dummy = nullptr;
    const bool isDummy =
        vtable_call<QI>(node, 0x10)(node, "scene::IDummyNode", &dummy) == ZR_OK && dummy != nullptr;
    ReleaseObj(dummy);

    void* transformable = nullptr;
    const bool hasTransform =
        vtable_call<QI>(node, 0x10)(node, "scene::ITransformable", &transformable) == ZR_OK &&
        transformable != nullptr;

    TransformDebugLine(eventId, "%s \"%s\" ptr=%p parent=\"%s\" mesh=%s dummy=%s transform=%s", role,
                       name, node, parentName[0] != '\0' ? parentName : "(none)",
                       isMesh ? "yes" : "no", isDummy ? "yes" : "no",
                       hasTransform ? "yes" : "no");

    if (hasTransform) {
        ZMatrix local{};
        ZMatrix world{};
        scene::getITransformableMatrix(reinterpret_cast<ZUnknown*>(node), local);
        scene::getNodeToWorldTransform(node, world);
        LogMatrixBlock("  ", "LOCAL", ReadMat4(local));
        LogMatrixBlock("  ", "WORLD", ReadMat4(world));
    }

    ReleaseObj(transformable);
}

void TransformDebugLogSelectionFromCtx(const char* eventId) {
    core::IProcParams* ctx = GetCurrentProcParams();
    if (ctx == nullptr) {
        TransformDebugLine(eventId, "No proc context.");
        return;
    }

    char syncErr[160];
    if (SyncToolSelection(ctx, syncErr, sizeof(syncErr)) < 0) {
        TransformDebugLine(eventId, "Selection sync failed: %s", syncErr);
        ReleaseProcParams(ctx);
        return;
    }

    scene::CSubsetIterator iter;
    if (iter.initialize(ctx, false) != ZR_OK) {
        TransformDebugLine(eventId, "Could not initialize subset iterator.");
        ReleaseProcParams(ctx);
        return;
    }

    int index = 0;
    while (iter.next()) {
        scene::INode* node = nullptr;
        if (iter.getNode(&node) != ZR_OK || node == nullptr) {
            continue;
        }

        char role[32];
        std::snprintf(role, sizeof(role), "sel#%d", ++index);
        TransformDebugLogNode(node, eventId, role);
    }

    if (index == 0) {
        TransformDebugLine(eventId, "Selection empty.");
    } else {
        TransformDebugLine(eventId, "Logged %d node(s).", index);
    }

    ReleaseProcParams(ctx);
}

void TransformDebugLogPropsObject(const char* eventId, const void* props) {
    if (props == nullptr) {
        TransformDebugLine(eventId, "props=null");
        return;
    }

    const auto* bytes = static_cast<const unsigned char*>(props);
    const float posX = *reinterpret_cast<const float*>(bytes + 0x1c);
    const float posY = *reinterpret_cast<const float*>(bytes + 0x20);
    const float posZ = *reinterpret_cast<const float*>(bytes + 0x24);
    const float rotX = *reinterpret_cast<const float*>(bytes + 0x2c);
    const float rotY = *reinterpret_cast<const float*>(bytes + 0x30);
    const float rotZ = *reinterpret_cast<const float*>(bytes + 0x34);
    const float scaleX = *reinterpret_cast<const float*>(bytes + 0x3c);
    const float scaleY = *reinterpret_cast<const float*>(bytes + 0x40);
    const float scaleZ = *reinterpret_cast<const float*>(bytes + 0x44);

    TransformDebugLine(eventId,
                       "CNodeTransformProperties pos=(%.6f, %.6f, %.6f) rot=(%.6f, %.6f, %.6f) "
                       "scale=(%.6f, %.6f, %.6f)",
                       posX, posY, posZ, rotX, rotY, rotZ, scaleX, scaleY, scaleZ);
}
