#include "lighting_mesh_scale.h"
#include "debug_log.h"
#include "diag.h"
#include "selection_sync.h"
#include "transform_debug.h"
#include "zm_types.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr int kPropModeObject = 0x1000;
constexpr size_t kTransformPropsSize = 0x50;
constexpr size_t kScaleXOff = 0x3c;
constexpr size_t kScaleYOff = 0x40;
constexpr size_t kScaleZOff = 0x44;

constexpr uintptr_t kRvaCtor   = 0x7300;
constexpr uintptr_t kRvaSetter = 0x7440;
constexpr uintptr_t kRvaGetter = 0x8340;

using Fn_AddRef  = void (*)(void* self);
using Fn_Release = uint64_t (*)(void* self);
using QI         = ZRESULT (*)(void* self, const char* name, void** out);

constexpr const char* kDummyNodeIface = "scene::IDummyNode";

using TransformPropsCtorFn = void* (*)(void* mem);
using TransformPropFn =
    uint64_t (*)(void* props, core::IProcParams* ctx, int mode, int64_t* nodes, void* gridCtx);

struct NodeCollection {
    scene::INode** nodes = nullptr;
    uint32_t capacity = 0;
    int32_t count = 0;
    uint8_t owned = 1;
    uint8_t pad[3]{};
};

struct PropGridContext {
    void** vtable = nullptr;
    int matchCall = 0;
};

alignas(16) static void* g_scalePropGridVtable[24] = {};
alignas(16) static unsigned char g_propsStorage[kTransformPropsSize];
alignas(16) static PropGridContext g_gridCtx;

int StubMatchScaleUniform(void* self, void* /*pathVec*/, ZString* /*segment*/) {
    auto* ctx = reinterpret_cast<PropGridContext*>(self);
    const int call = ++ctx->matchCall;
    return (call == 7 || call == 8 || call == 9) ? 1 : 0;
}

int StubBindField(void* /*self*/, void* /*pathVec*/, ZString* /*name*/, float* /*value*/, int /*a*/,
                  int /*b*/, int /*c*/, int /*d*/) {
    return 1;
}

void EnsureScalePropGridVtable() {
    if (g_scalePropGridVtable[0] != nullptr) {
        return;
    }
    g_scalePropGridVtable[0x58 / 8] = reinterpret_cast<void*>(&StubMatchScaleUniform);
    g_scalePropGridVtable[0xa8 / 8] = reinterpret_cast<void*>(&StubBindField);
}

HMODULE PropertiesModule() {
    static HMODULE module = nullptr;
    if (module == nullptr) {
        module = GetModuleHandleA("PropertiesService.zms");
    }
    return module;
}

template <typename Fn>
Fn PropertiesFn(uintptr_t rva) {
    const HMODULE module = PropertiesModule();
    if (module == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<Fn>(reinterpret_cast<uintptr_t>(module) + rva);
}

void ReleaseObj(void* obj) {
    if (obj != nullptr) {
        vtable_call<Fn_Release>(obj, 0x08)(obj);
    }
}

void AddRefObj(void* obj) {
    if (obj != nullptr) {
        vtable_call<Fn_AddRef>(obj, 0x00)(obj);
    }
}

bool IsDummyNode(scene::INode* node) {
    void* dummy = nullptr;
    const bool isDummy =
        vtable_call<QI>(node, 0x10)(node, kDummyNodeIface, &dummy) == ZR_OK && dummy != nullptr;
    ReleaseObj(dummy);
    return isDummy;
}

LightingStepResult Fail(const char* message) {
    LightingStepResult result{};
    result.ok = false;
    std::snprintf(result.message, sizeof(result.message), "%s", message);
    return result;
}

LightingStepResult Ok(const char* message) {
    LightingStepResult result{};
    result.ok = true;
    std::snprintf(result.message, sizeof(result.message), "%s", message);
    return result;
}

bool BuildNodeCollection(scene::CSubsetIterator& iter, std::vector<scene::INode*>& nodes,
                         NodeCollection& out) {
    nodes.clear();
    while (iter.next()) {
        scene::INode* node = nullptr;
        if (iter.getNode(&node) != ZR_OK || node == nullptr) {
            continue;
        }
        if (IsDummyNode(node)) {
            continue;
        }

        void* transformable = nullptr;
        if (vtable_call<QI>(node, 0x10)(node, "scene::ITransformable", &transformable) !=
                ZR_OK ||
            transformable == nullptr) {
            continue;
        }
        ReleaseObj(transformable);

        AddRefObj(node);
        nodes.push_back(node);
    }

    if (nodes.empty()) {
        return false;
    }

    out.nodes = nodes.data();
    out.capacity = static_cast<uint32_t>(nodes.size());
    out.count = static_cast<int32_t>(nodes.size());
    out.owned = 1;
    return true;
}

void ReleaseNodeCollection(const std::vector<scene::INode*>& nodes) {
    for (scene::INode* node : nodes) {
        ReleaseObj(node);
    }
}

bool PopulateCurrentTransform(void* props, core::IProcParams* ctx, NodeCollection& coll,
                              PropGridContext& gridCtx) {
    const auto getter = PropertiesFn<TransformPropFn>(kRvaGetter);
    if (getter == nullptr) {
        return false;
    }

    gridCtx.matchCall = 0;
    return getter(props, ctx, kPropModeObject, reinterpret_cast<int64_t*>(&coll), &gridCtx) == 1;
}

bool CommitUniformScale(void* props, core::IProcParams* ctx, NodeCollection& coll,
                        PropGridContext& gridCtx) {
    const auto setter = PropertiesFn<TransformPropFn>(kRvaSetter);
    if (setter == nullptr) {
        return false;
    }

    gridCtx.matchCall = 0;
    return setter(props, ctx, kPropModeObject, reinterpret_cast<int64_t*>(&coll), &gridCtx) == 1;
}

LightingStepResult ApplyUniformScale(float uniformScale) {
    Diag::Scope scope(Diag::Action::Scale);
    Diag::SetStep(Diag::Step::S50);

    Diag::SetStep(Diag::Step::S51);
    if (PropertiesModule() == nullptr) {
        Diag::StepDone();
        return Fail("PropertiesService.zms not loaded.");
    }
    Diag::StepDone();

    Diag::SetStep(Diag::Step::S52);
    const auto ctor = PropertiesFn<TransformPropsCtorFn>(kRvaCtor);
    if (ctor == nullptr || PropertiesFn<TransformPropFn>(kRvaSetter) == nullptr) {
        Diag::StepDone();
        return Fail("Properties scale API unavailable.");
    }
    Diag::StepDone();

    if (uniformScale <= 0.f) {
        return Fail("Scale must be greater than zero.");
    }

    core::IProcParams* ctx = GetCurrentProcParams();
    if (ctx == nullptr) {
        return Fail("No scene context — click the 3D view first.");
    }

    char syncErr[160];
    if (SyncToolSelection(ctx, syncErr, sizeof(syncErr)) < 0) {
        ReleaseProcParams(ctx);
        return Fail(syncErr);
    }

    scene::CSubsetIterator iter;
    if (iter.initialize(ctx, false) != ZR_OK) {
        ReleaseProcParams(ctx);
        return Fail("Could not read selection.");
    }

    std::vector<scene::INode*> nodes;
    NodeCollection coll{};
    if (!BuildNodeCollection(iter, nodes, coll)) {
        ReleaseProcParams(ctx);
        return Fail("No transformable mesh nodes in selection (dummies skipped).");
    }

    const ZRESULT backup = core::tools::backupModifyTransform(
        "Scale mesh", nullptr, 0, core::eLevel_Default, false, false, false, false);
    if (backup != ZR_OK) {
        ReleaseNodeCollection(nodes);
        ReleaseProcParams(ctx);
        return Fail("Could not start undo for scale.");
    }

    EnsureScalePropGridVtable();
    g_gridCtx.vtable = g_scalePropGridVtable;
    g_gridCtx.matchCall = 0;

    std::memset(g_propsStorage, 0, sizeof(g_propsStorage));
    Diag::SetStep(Diag::Step::S52);
    void* props = ctor(g_propsStorage);
    Diag::StepDone();

    TransformDebugLine("SCALE-START", "ApplyUniformScale target=%.6f nodeCount=%d path=properties",
                       uniformScale, coll.count);
    for (int i = 0; i < coll.count; ++i) {
        char role[32];
        std::snprintf(role, sizeof(role), "pre-getter#%d", i + 1);
        TransformDebugLogNode(coll.nodes[i], "SCALE-BEFORE", role);
    }

    Diag::SetStep(Diag::Step::S53);
    if (!PopulateCurrentTransform(props, ctx, coll, g_gridCtx)) {
        Diag::StepDone();
        TransformDebugLine("SCALE-GETTER", "getter FAILED (pathMatchCalls=%d)", g_gridCtx.matchCall);
        ReleaseNodeCollection(nodes);
        ReleaseProcParams(ctx);
        return Fail("Could not read current transform from Properties path.");
    }
    Diag::StepDone();

    TransformDebugLogPropsObject("SCALE-GETTER", props);
    TransformDebugLine("SCALE-GETTER", "getter ok pathMatchCalls=%d", g_gridCtx.matchCall);

    const float prevScaleX =
        *reinterpret_cast<float*>(static_cast<char*>(props) + kScaleXOff);
    const float prevScaleY =
        *reinterpret_cast<float*>(static_cast<char*>(props) + kScaleYOff);
    const float prevScaleZ =
        *reinterpret_cast<float*>(static_cast<char*>(props) + kScaleZOff);

    *reinterpret_cast<float*>(static_cast<char*>(props) + kScaleXOff) = uniformScale;
    *reinterpret_cast<float*>(static_cast<char*>(props) + kScaleYOff) = uniformScale;
    *reinterpret_cast<float*>(static_cast<char*>(props) + kScaleZOff) = uniformScale;

    TransformDebugLine("SCALE-WRITE",
                       "props scale (%.6f, %.6f, %.6f) -> (%.6f, %.6f, %.6f)", prevScaleX,
                       prevScaleY, prevScaleZ, uniformScale, uniformScale, uniformScale);
    TransformDebugLogPropsObject("SCALE-WRITE", props);

    Diag::SetStep(Diag::Step::S54);
    if (!CommitUniformScale(props, ctx, coll, g_gridCtx)) {
        Diag::StepDone();
        TransformDebugLine("SCALE-SETTER", "setter FAILED (pathMatchCalls=%d)", g_gridCtx.matchCall);
        ReleaseNodeCollection(nodes);
        ReleaseProcParams(ctx);
        return Fail("Properties scale commit failed.");
    }
    Diag::StepDone();

    TransformDebugLine("SCALE-SETTER", "setter ok pathMatchCalls=%d", g_gridCtx.matchCall);
    for (int i = 0; i < coll.count; ++i) {
        char role[32];
        std::snprintf(role, sizeof(role), "post-setter#%d", i + 1);
        TransformDebugLogNode(coll.nodes[i], "SCALE-AFTER", role);
    }

    ReleaseNodeCollection(nodes);
    ReleaseProcParams(ctx);

    core::events::sceneOveralChanges(true, true);
    DebugLog::Print("Step4: Properties uniform scale -> %.4f on XYZ.", uniformScale);

    char message[160];
    std::snprintf(message, sizeof(message), "Scale set to %.4f on X, Y, and Z.", uniformScale);
    return Ok(message);
}

} // namespace

void TriggerLightingStep4_LogTransformSnapshot(const char* label) {
    const char* eventId = (label != nullptr && label[0] != '\0') ? label : "SNAPSHOT";
    TransformDebugEnsureOpen();
    TransformDebugLine(eventId, "=== transform snapshot ===");
    TransformDebugLogSelectionFromCtx(eventId);
}

LightingStepResult TriggerLightingStep4_ResetChildAndScale(float uniformScale) {
    TransformDebugEnsureOpen();
    TransformDebugLine("STEP4-START", "=== Step 4 begin (uniform scale) ===");
    TransformDebugLogSelectionFromCtx("STEP4-START");

    const LightingStepResult scaleResult = ApplyUniformScale(uniformScale);
    if (!scaleResult.ok) {
        TransformDebugLine("STEP4-SCALE", "scale FAILED: %s", scaleResult.message);
        return scaleResult;
    }

    TransformDebugLine("STEP4-SCALE", "scale ok");
    TransformDebugLogSelectionFromCtx("STEP4-AFTER-SCALE");
    return scaleResult;
}
