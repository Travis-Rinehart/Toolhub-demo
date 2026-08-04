#include "lighting_rotation.h"
#include "carcols_editor.h"
#include "debug_log.h"
#include "diag.h"
#include "selection_sync.h"
#include "zm_types.h"
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>
#include <unordered_set>

namespace {

constexpr int kPropModeObject = 0x1000;
constexpr const char* kDummyNodeIface = "scene::IDummyNode";
constexpr size_t kTransformPropsSize = 0x50;
constexpr size_t kRotationYOff = 0x30;

// PropertiesService.zms RVAs (Ghidra image base 0x180000000).
constexpr uintptr_t kRvaCtor   = 0x7300;
constexpr uintptr_t kRvaSetter = 0x7440;
constexpr uintptr_t kRvaGetter = 0x8340;

using Fn_AddRef  = void (*)(void* self);
using Fn_Release = uint64_t (*)(void* self);
using QI         = ZRESULT (*)(void* self, const char* name, void** out);
using Fn_GetParent = ZRESULT (*)(void* self, scene::INode** out);
using Fn_GetChildren = ZRESULT (*)(void* self, void** outCollection);

struct ChildWorld {
    scene::INode* node = nullptr;
    ZMatrix world{};
};

struct DummyChildSnapshot {
    scene::INode* dummy = nullptr;
    std::vector<ChildWorld> children;
};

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

using MatchPathFn = int (*)(void* self, void* pathVec, ZString* segment);
using BindFieldFn = int (*)(void* self, void* pathVec, ZString* name, float* value, int a, int b,
                             int c, int d);

alignas(16) static void* g_propGridVtable[24] = {};
alignas(16) static unsigned char g_propsStorage[kTransformPropsSize];
alignas(16) static PropGridContext g_gridCtx;

int StubMatchRotationY(void* self, void* /*pathVec*/, ZString* /*segment*/) {
    auto* ctx = reinterpret_cast<PropGridContext*>(self);
    return (++ctx->matchCall == 5) ? 1 : 0;
}

int StubBindField(void* /*self*/, void* /*pathVec*/, ZString* /*name*/, float* /*value*/, int /*a*/,
                  int /*b*/, int /*c*/, int /*d*/) {
    return 1;
}

void EnsurePropGridVtable() {
    if (g_propGridVtable[0] != nullptr) {
        return;
    }
    g_propGridVtable[0x58 / 8] = reinterpret_cast<void*>(&StubMatchRotationY);
    g_propGridVtable[0xa8 / 8] = reinterpret_cast<void*>(&StubBindField);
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

void AddRefObj(void* obj) {
    if (obj != nullptr) {
        vtable_call<Fn_AddRef>(obj, 0x00)(obj);
    }
}

void ReleaseObj(void* obj) {
    if (obj != nullptr) {
        vtable_call<Fn_Release>(obj, 0x08)(obj);
    }
}

void MultiplyZMatrix(const ZMatrix& left, const ZMatrix& right, ZMatrix& out) {
    const float* a = reinterpret_cast<const float*>(&left);
    const float* b = reinterpret_cast<const float*>(&right);
    float* o = reinterpret_cast<float*>(&out);
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            float sum = 0.f;
            for (int k = 0; k < 4; ++k) {
                sum += a[row * 4 + k] * b[k * 4 + col];
            }
            o[row * 4 + col] = sum;
        }
    }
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
    return reset != nullptr && reset(reinterpret_cast<void*>(coll + 1)) == ZR_OK;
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

void CollectDirectChildWorlds(scene::INode* parent, std::vector<ChildWorld>& out) {
    out.clear();
    if (parent == nullptr) {
        return;
    }

    void* collection = nullptr;
    if (vtable_call<Fn_GetChildren>(parent, 0x30)(parent, &collection) != ZR_OK ||
        collection == nullptr) {
        return;
    }

    if (!ResetChildIterator(collection)) {
        ReleaseObj(collection);
        return;
    }

    scene::INode* child = nullptr;
    while (NextChildNode(collection, &child)) {
        if (child == nullptr || child == parent) {
            child = nullptr;
            continue;
        }

        void* transformable = nullptr;
        if (vtable_call<QI>(child, 0x10)(child, "scene::ITransformable", &transformable) !=
                ZR_OK ||
            transformable == nullptr) {
            child = nullptr;
            continue;
        }
        ReleaseObj(transformable);

        ChildWorld entry{};
        entry.node = child;
        AddRefObj(child);
        scene::getNodeToWorldTransform(child, entry.world);
        out.push_back(entry);
        child = nullptr;
    }

    ReleaseObj(collection);
}

void ReleaseChildSnapshots(std::vector<DummyChildSnapshot>& snapshots) {
    for (DummyChildSnapshot& snapshot : snapshots) {
        for (ChildWorld& child : snapshot.children) {
            if (child.node != nullptr) {
                ReleaseObj(child.node);
                child.node = nullptr;
            }
        }
    }
    snapshots.clear();
}

void LockChildrenToPreservedWorld(const DummyChildSnapshot& snapshot) {
    if (snapshot.dummy == nullptr || snapshot.children.empty()) {
        return;
    }

    ZMatrix dummyWorldToNode{};
    scene::getWorldToNodeTransform(snapshot.dummy, dummyWorldToNode);

    for (const ChildWorld& child : snapshot.children) {
        if (child.node == nullptr) {
            continue;
        }

        ZMatrix childLocal{};
        MultiplyZMatrix(child.world, dummyWorldToNode, childLocal);
        scene::setITransformableMatrix(reinterpret_cast<ZUnknown*>(child.node), childLocal);
    }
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
    return true;
}

bool IsDummyNode(scene::INode* node) {
    void* dummy = nullptr;
    const bool isDummy =
        vtable_call<QI>(node, 0x10)(node, kDummyNodeIface, &dummy) == ZR_OK && dummy != nullptr;
    ReleaseObj(dummy);
    return isDummy;
}

scene::INode* GetParentNode(scene::INode* node) {
    scene::INode* parent = nullptr;
    if (vtable_call<Fn_GetParent>(node, 0x20)(node, &parent) != ZR_OK) {
        return nullptr;
    }
    return parent;
}

scene::INode* ResolveSirenDummyNode(scene::INode* node) {
    if (node == nullptr) {
        return nullptr;
    }
    if (IsDummyNode(node)) {
        return node;
    }
    scene::INode* parent = GetParentNode(node);
    if (parent != nullptr && IsDummyNode(parent)) {
        return parent;
    }
    return node;
}

bool MatchSirenToken(const char* text) {
    return text[0] != '\0' && std::tolower(static_cast<unsigned char>(text[0])) == 's' &&
           std::tolower(static_cast<unsigned char>(text[1])) == 'i' &&
           std::tolower(static_cast<unsigned char>(text[2])) == 'r' &&
           std::tolower(static_cast<unsigned char>(text[3])) == 'e' &&
           std::tolower(static_cast<unsigned char>(text[4])) == 'n';
}

int ParseSirenIndexFromName(const char* name) {
    if (name == nullptr || name[0] == '\0') {
        return 0;
    }

    for (const char* cursor = name; *cursor != '\0'; ++cursor) {
        if (!MatchSirenToken(cursor)) {
            continue;
        }

        cursor += 5;
        while (*cursor == '_' || *cursor == ' ' || *cursor == '-') {
            ++cursor;
        }

        if (*cursor >= '0' && *cursor <= '9') {
            int index = 0;
            while (*cursor >= '0' && *cursor <= '9') {
                index = index * 10 + (*cursor - '0');
                ++cursor;
            }
            return index > 0 ? index : 0;
        }

        if (*cursor == '\0') {
            return 1;
        }
    }

    return 0;
}

bool TryPresetDeltaForDegrees(float degrees, float* outDeltaRadians) {
    struct Entry {
        float degrees;
        float delta;
    };
    static const Entry kTable[] = {
        {0.f, 0.f},           {90.f, -1.57079633f},  {180.f, 3.14159265f},
        {-90.f, 1.57079633f}, {45.f, -0.78539816f},  {135.f, -2.35619449f},
        {-135.f, 2.35619449f}, {-45.f, 0.78539816f},
    };

    for (const Entry& entry : kTable) {
        if (std::fabs(degrees - entry.degrees) < 0.01f) {
            if (outDeltaRadians != nullptr) {
                *outDeltaRadians = entry.delta;
            }
            return true;
        }
    }
    return false;
}

void AppendCarcolsSummary(LightingStepResult* result, int updated, int skipped, int failed,
                          float deltaRadians) {
    if (result == nullptr) {
        return;
    }

    if (updated > 0 && failed == 0 && skipped == 0) {
        std::snprintf(result->message, sizeof(result->message),
                      "%s carcols: updated %d siren(s), delta %.8f.", result->message, updated,
                      deltaRadians);
    } else if (updated > 0) {
        std::snprintf(result->message, sizeof(result->message),
                      "%s carcols: updated %d, skipped %d, failed %d.", result->message, updated,
                      skipped, failed);
    } else if (skipped > 0 && failed == 0) {
        std::snprintf(result->message, sizeof(result->message),
                      "%s carcols: no siren index in name (use siren1, siren2, ...).",
                      result->message);
    } else if (failed > 0) {
        std::snprintf(result->message, sizeof(result->message),
                      "%s carcols: %d update(s) failed.", result->message, failed);
    }
}

void UpdateCarcolsForSelection(const char* carcolsPath, float dummyAngleDegrees,
                             const std::vector<scene::INode*>& nodes,
                             LightingStepResult* result) {
    if (carcolsPath == nullptr || carcolsPath[0] == '\0' || result == nullptr || !result->ok) {
        return;
    }

    float deltaRadians = 0.f;
    if (!TryPresetDeltaForDegrees(dummyAngleDegrees, &deltaRadians)) {
        std::snprintf(result->message, sizeof(result->message),
                      "%s carcols skipped — not a preset angle.", result->message);
        return;
    }

    int updated = 0;
    int skipped = 0;
    int failed = 0;
    for (scene::INode* node : nodes) {
        scene::INode* dummy = ResolveSirenDummyNode(node);
        char name[128];
        if (!ReadNodeName(dummy, name, sizeof(name))) {
            skipped += 1;
            continue;
        }

        const int sirenIndex = ParseSirenIndexFromName(name);
        if (sirenIndex <= 0) {
            DebugLog::Print("Step3 carcols: skip \"%s\" — no siren index in name.", name);
            skipped += 1;
            continue;
        }

        const CarcolsEditResult carcols =
            CarcolsUpdateFlashinessDelta(carcolsPath, sirenIndex, deltaRadians);
        if (carcols.ok) {
            DebugLog::Print("Step3 carcols: \"%s\" -> siren %d delta %.8f (%s)", name, sirenIndex,
                            deltaRadians, carcols.message);
            updated += 1;
        } else {
            DebugLog::Print("Step3 carcols: \"%s\" siren %d failed: %s (path: %s)", name, sirenIndex,
                            carcols.message, carcolsPath);
            failed += 1;
        }
    }

    AppendCarcolsSummary(result, updated, skipped, failed, deltaRadians);
}

bool BuildNodeCollection(scene::CSubsetIterator& iter, std::vector<scene::INode*>& nodes,
                         NodeCollection& out) {
    nodes.clear();
    while (iter.next()) {
        scene::INode* node = nullptr;
        if (iter.getNode(&node) != ZR_OK || node == nullptr) {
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

bool CommitRotationY(void* props, core::IProcParams* ctx, NodeCollection& coll,
                     PropGridContext& gridCtx) {
    const auto setter = PropertiesFn<TransformPropFn>(kRvaSetter);
    if (setter == nullptr) {
        return false;
    }

    gridCtx.matchCall = 0;
    return setter(props, ctx, kPropModeObject, reinterpret_cast<int64_t*>(&coll), &gridCtx) == 1;
}

LightingStepResult ApplyRotationYDegrees(float degreesY, bool absolute,
                                         const char* carcolsPathForPresets) {
    Diag::Scope scope(Diag::Action::Rotate);
    Diag::SetStep(Diag::Step::S37);

    Diag::SetStep(Diag::Step::S38);
    if (PropertiesModule() == nullptr) {
        Diag::StepDone();
        return Fail("PropertiesService.zms not loaded.");
    }
    Diag::StepDone();

    Diag::SetStep(Diag::Step::S39);
    const auto ctor = PropertiesFn<TransformPropsCtorFn>(kRvaCtor);
    if (ctor == nullptr || PropertiesFn<TransformPropFn>(kRvaSetter) == nullptr) {
        Diag::StepDone();
        return Fail("Properties rotation API unavailable.");
    }
    Diag::StepDone();

    if (!absolute && std::fabs(degreesY) < 0.001f) {
        return Ok("No rotation (0 degrees).");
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
        return Fail("No transformable nodes in selection.");
    }

    std::vector<DummyChildSnapshot> childSnapshots;
    childSnapshots.reserve(nodes.size());
    for (scene::INode* dummy : nodes) {
        DummyChildSnapshot snapshot{};
        snapshot.dummy = dummy;
        CollectDirectChildWorlds(dummy, snapshot.children);
        childSnapshots.push_back(std::move(snapshot));
    }

    const ZRESULT backup = core::tools::backupModifyTransform(
        "Rotate dummy", nullptr, 0, core::eLevel_Default, false, false, false, false);
    if (backup != ZR_OK) {
        ReleaseChildSnapshots(childSnapshots);
        ReleaseNodeCollection(nodes);
        ReleaseProcParams(ctx);
        return Fail("Could not start undo for rotation.");
    }

    EnsurePropGridVtable();
    g_gridCtx.vtable = g_propGridVtable;
    g_gridCtx.matchCall = 0;

    std::memset(g_propsStorage, 0, sizeof(g_propsStorage));
    Diag::SetStep(Diag::Step::S39);
    void* props = ctor(g_propsStorage);
    Diag::StepDone();

    float targetY = degreesY;
    if (!absolute) {
        Diag::SetStep(Diag::Step::S40);
        if (!PopulateCurrentTransform(props, ctx, coll, g_gridCtx)) {
            Diag::StepDone();
            ReleaseChildSnapshots(childSnapshots);
            ReleaseNodeCollection(nodes);
            ReleaseProcParams(ctx);
            return Fail("Could not read current rotation from Properties path.");
        }
        Diag::StepDone();
        const float currentY = *reinterpret_cast<float*>(static_cast<char*>(props) + kRotationYOff);
        targetY = currentY + degreesY;
    }

    *reinterpret_cast<float*>(static_cast<char*>(props) + kRotationYOff) = targetY;

    Diag::SetStep(Diag::Step::S41);
    if (!CommitRotationY(props, ctx, coll, g_gridCtx)) {
        Diag::StepDone();
        ReleaseChildSnapshots(childSnapshots);
        ReleaseNodeCollection(nodes);
        ReleaseProcParams(ctx);
        return Fail("Properties rotation commit failed.");
    }
    Diag::StepDone();

    Diag::SetStep(Diag::Step::S42);
    for (const DummyChildSnapshot& snapshot : childSnapshots) {
        LockChildrenToPreservedWorld(snapshot);
    }
    Diag::StepDone();

    LightingStepResult result =
        Ok("Rotation applied (dummy only; mesh kept in place).");
    if (absolute && carcolsPathForPresets != nullptr && carcolsPathForPresets[0] != '\0') {
        Diag::SetStep(Diag::Step::S43);
        UpdateCarcolsForSelection(carcolsPathForPresets, degreesY, nodes, &result);
        Diag::StepDone();
    }

    ReleaseChildSnapshots(childSnapshots);
    ReleaseNodeCollection(nodes);
    ReleaseProcParams(ctx);

    core::events::sceneOveralChanges(true, true);
    DebugLog::Print("Step3: Properties rotation Y -> %.4f deg (%s), child world locked.",
                    targetY, absolute ? "absolute" : "delta");
    return result;
}

LightingStepResult ApplySirenColorToSelection(const char* carcolsPath, uint32_t colorArgb,
                                              const char* colorLabel) {
    Diag::Scope scope(Diag::Action::SirenColor);
    Diag::SetStep(Diag::Step::S70);
    if (carcolsPath == nullptr || carcolsPath[0] == '\0') {
        Diag::StepDone();
        return Fail("No carcols file selected — browse to carcols.meta first.");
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
        return Fail("No nodes in selection — select siren dummy or mesh.");
    }

    std::unordered_set<int> updatedIndices;
    int updated = 0;
    int skipped = 0;
    int failed = 0;

    for (scene::INode* node : nodes) {
        scene::INode* dummy = ResolveSirenDummyNode(node);
        char name[128];
        if (!ReadNodeName(dummy, name, sizeof(name))) {
            skipped += 1;
            continue;
        }

        const int sirenIndex = ParseSirenIndexFromName(name);
        if (sirenIndex <= 0) {
            DebugLog::Print("Carcols color: skip \"%s\" — no siren index in name.", name);
            skipped += 1;
            continue;
        }

        if (updatedIndices.count(sirenIndex) != 0) {
            continue;
        }

        Diag::SetStep(Diag::Step::S71);
        const CarcolsEditResult carcols =
            CarcolsUpdateSirenColor(carcolsPath, sirenIndex, colorArgb);
        Diag::StepDone();
        if (carcols.ok) {
            DebugLog::Print("Carcols color: \"%s\" -> siren %d %s (%s)", name, sirenIndex,
                            colorLabel != nullptr ? colorLabel : "color", carcols.message);
            updatedIndices.insert(sirenIndex);
            updated += 1;
        } else {
            DebugLog::Print("Carcols color: \"%s\" siren %d failed: %s", name, sirenIndex,
                            carcols.message);
            failed += 1;
        }
    }

    ReleaseNodeCollection(nodes);
    ReleaseProcParams(ctx);

    const char* label = (colorLabel != nullptr && colorLabel[0] != '\0') ? colorLabel : "color";

    if (updated > 0 && failed == 0 && skipped == 0) {
        LightingStepResult result = Ok("");
        std::snprintf(result.message, sizeof(result.message),
                      "Set %d siren(s) to %s (0x%08X).", updated, label, colorArgb);
        return result;
    }
    if (updated > 0) {
        LightingStepResult result = Ok("");
        std::snprintf(result.message, sizeof(result.message),
                      "Set %d siren(s) to %s — skipped %d, failed %d.", updated, label, skipped,
                      failed);
        return result;
    }
    if (skipped > 0 && failed == 0) {
        return Fail("No siren index in selection — name nodes siren1, siren2, ...");
    }
    if (failed > 0) {
        LightingStepResult result = Fail("");
        std::snprintf(result.message, sizeof(result.message),
                      "Color update failed for %d siren(s).", failed);
        return result;
    }
    return Fail("No sirens updated.");
}

} // namespace

bool LightingTryPresetDeltaForDegrees(float degrees, float* outDeltaRadians) {
    return TryPresetDeltaForDegrees(degrees, outDeltaRadians);
}

LightingStepResult TriggerLightingStep3_SetDummyAngle(float dummyAngleDegrees,
                                                      const char* carcolsPath) {
    return ApplyRotationYDegrees(dummyAngleDegrees, true, carcolsPath);
}

LightingStepResult TriggerLightingStep3_RotateDummiesDelta(float deltaDegrees,
                                                           const char* /*carcolsPath*/) {
    return ApplyRotationYDegrees(deltaDegrees, false, nullptr);
}

LightingStepResult TriggerLightingSetSirenColor(const char* carcolsPath, uint32_t colorArgb,
                                                const char* colorLabel) {
    return ApplySirenColorToSelection(carcolsPath, colorArgb, colorLabel);
}
