#include "trigger_lighting.h"
#include "debug_log.h"
#include "diag.h"
#include "selection_sync.h"
#include "zm_types.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

using Fn_Apply      = ZRESULT (*)(void* self, core::IProcParams* ctx, uint32_t* resultFlags);
using Fn_Release    = uint64_t (*)(void* self);
using Fn_AddRef     = void (*)(void* self);
using Fn_ToolPrep   = void (*)(void* self);
using Fn_GetOut     = ZRESULT (*)(void* self, void** out);
using Fn_GetParent  = ZRESULT (*)(void* self, scene::INode** out);
using Fn_HolderReparent = void (*)(void* self, scene::INode* child, scene::INode* parent,
                                   int siblingIndex);
using Fn_HolderRegister = void (*)(void* self, scene::INode* child);
using Fn_HolderReplace  = void (*)(void* self, scene::INode* oldNode, void* newNode);
using Fn_GetFactory     = ZRESULT (*)(void* self, void** out);
using Fn_FactoryCreate  = ZRESULT (*)(void* self, ZString* ifaceName, void** out);
using Fn_GroupAddChild = void (*)(void* self, scene::INode* child);
using Fn_DummyGetDisplay = void (*)(void* self, ZColor* color, char* solid, int* shape, int* axis,
                                    char* centered);
using Fn_DummySetDisplay = void (*)(void* self, ZColor* color, char solid, int shape, int* axis,
                                    char* centered);
using Fn_DummySetScale = void (*)(void* self, float x, float y, float z);

constexpr int kAppendAsLastChild = -1;
constexpr float kDummyDisplayScale = 0.1f;
using QI            = ZRESULT (*)(void* self, const char* name, void** out);

constexpr const char* kInteractiveToolIface = "core::tools::IInteractiveTool";
constexpr const char* kAxesToolClass        = "core::tools::CDisplayAxesTools";
constexpr const char* kDummyNodeIface       = "scene::IDummyNode";
constexpr const char* kUserDefinedOptsIface = "core::ui::controls::IUserDefinedOptions";

// createSharedClass(..., IInteractiveTool) returns the interface subobject (body+0x148)
// for CCommandBarToolEx-derived tools (CDisplayAxesTools).
constexpr size_t kIInteractiveToolOffset = 0x148;
constexpr size_t kToolModeOffset         = 0x180;
constexpr size_t kToolErrorHelperOffset  = 0xb0;

constexpr int kModeCenterToObject = 1;
constexpr int kModeResetToWorld   = 3;

void* ToolBodyFromInterface(void* interactiveToolIface) {
    return static_cast<char*>(interactiveToolIface) - kIInteractiveToolOffset;
}

void PrepareCommandBarToolBody(void* toolBody) {
    void* errHelper = static_cast<char*>(toolBody) + kToolErrorHelperOffset;
    vtable_call<Fn_ToolPrep>(errHelper, 0x20)(errHelper);
}

void SetAxesModeOnBody(void* toolBody, int mode) {
    *reinterpret_cast<int*>(static_cast<char*>(toolBody) + kToolModeOffset) = mode;
}

ZRESULT ApplyInteractiveTool(void* interactiveToolIface, core::IProcParams* ctx,
                             uint32_t* resultFlags) {
    return vtable_call<Fn_Apply>(interactiveToolIface, 0x40)(interactiveToolIface, ctx, resultFlags);
}

void ReleaseInteractiveTool(void* interactiveToolIface) {
    vtable_call<Fn_Release>(interactiveToolIface, 0x08)(interactiveToolIface);
}

int SyncSelectionSubset(core::IProcParams* ctx, LightingStepResult* result) {
    char errMsg[160];
    const int count = SyncToolSelection(ctx, errMsg, sizeof(errMsg));
    if (count < 0) {
        std::snprintf(result->message, sizeof(result->message), "%s", errMsg);
        return -1;
    }
    DebugLog::Print("TriggerLighting: selection synced (%d node(s)).", count);
    return count;
}

bool RunCommandBarTool(const char* toolClass, const char* label, core::IProcParams* ctx,
                       LightingStepResult* result, void (*configureBody)(void* toolBody)) {
    void* toolIface = nullptr;
    const ZRESULT created =
        createSharedClass(toolClass, kInteractiveToolIface, &toolIface, nullptr);
    if (created != ZR_OK || toolIface == nullptr) {
        std::snprintf(result->message, sizeof(result->message),
                      "%s: could not load tool (error %d).", label, static_cast<int>(created));
        DebugLog::Print("TriggerLighting: createSharedClass(%s) failed (%d)",
                        toolClass, static_cast<int>(created));
        return false;
    }

    void* toolBody = ToolBodyFromInterface(toolIface);
    PrepareCommandBarToolBody(toolBody);
    if (configureBody != nullptr) {
        configureBody(toolBody);
    }

    uint32_t resultFlags = 0;
    const ZRESULT applied = ApplyInteractiveTool(toolIface, ctx, &resultFlags);
    ReleaseInteractiveTool(toolIface);

    if (applied != ZR_OK) {
        std::snprintf(result->message, sizeof(result->message),
                      "%s failed (error %d).", label, static_cast<int>(applied));
        DebugLog::Print("TriggerLighting: %s apply failed (%d)", label, static_cast<int>(applied));
        return false;
    }

    DebugLog::Print("TriggerLighting: %s ok (resultFlags=0x%x)", label, resultFlags);
    return true;
}

void ConfigureAxesResetWorld(void* toolBody) {
    SetAxesModeOnBody(toolBody, kModeResetToWorld);
}

void ConfigureAxesCenterObject(void* toolBody) {
    SetAxesModeOnBody(toolBody, kModeCenterToObject);
}

void ReleaseNode(scene::INode* node) {
    if (node != nullptr) {
        vtable_call<Fn_Release>(node, 0x08)(node);
    }
}

void AddRefNode(scene::INode* node) {
    if (node != nullptr) {
        vtable_call<Fn_AddRef>(node, 0x00)(node);
    }
}

void ReleaseObj(void* obj) {
    if (obj != nullptr) {
        vtable_call<Fn_Release>(obj, 0x08)(obj);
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
    return true;
}

scene::INode* GetNodeParent(scene::INode* node) {
    scene::INode* parent = nullptr;
    if (vtable_call<Fn_GetParent>(node, 0x20)(node, &parent) != ZR_OK) {
        return nullptr;
    }
    return parent;
}

bool NodeParentIs(scene::INode* child, scene::INode* expectedParent) {
    scene::INode* parent = GetNodeParent(child);
    const bool match = (parent == expectedParent);
    ReleaseNode(parent);
    return match;
}

void* GetSceneHolder() {
    core::IModeler* host = g_pZModeler33x_dx11_x64;
    if (host == nullptr) {
        return nullptr;
    }

    void* holder = nullptr;
    vtable_call<Fn_GetOut>(host, 0x60)(host, &holder);
    return holder;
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

// Reparent an existing in-tree node (NodesService drag/relink path).
// Do NOT use holder+0x48 + undo AddNode — that is CCopyTool's path for brand-new nodes.
bool TryParentViaHolderReparent(core::IProcParams* ctx, void* holder,
                                scene::INode* child, scene::INode* parent) {
    core::undo::undoNodeOperation("Change Parent", core::undo::ChangeParent, ctx, child);
    vtable_call<Fn_HolderReparent>(holder, 0x60)(holder, child, parent, kAppendAsLastChild);
    return NodeParentIs(child, parent);
}

// Existing node -> IGroupNode parent (NodesService FUN_1800262b0 drop-into-group path).
bool TryParentExistingToGroup(core::IProcParams* ctx, void* holder, scene::INode* child,
                              scene::INode* parent) {
    void* group = nullptr;
    if (vtable_call<QI>(parent, 0x10)(parent, "scene::IGroupNode", &group) != ZR_OK ||
        group == nullptr) {
        return false;
    }

    void* transformable = nullptr;
    const bool hasTransform =
        vtable_call<QI>(child, 0x10)(child, "scene::ITransformable", &transformable) == ZR_OK &&
        transformable != nullptr;

    ZMatrix worldMatrix{};
    ZMatrix parentWorldToNode{};
    ZMatrix localMatrix{};
    if (hasTransform) {
        scene::getNodeToWorldTransform(child, worldMatrix);
    }

    core::undo::undoGroupNode("Add node to group", core::undo::AddGroupElement, ctx,
                              reinterpret_cast<scene::IGroupNode*>(group), child);
    core::undo::undoNodeOperation("Remove node to add to group",
                                  core::undo::RemoveNodeToAddToGroup, ctx, child);
    if (hasTransform) {
        core::undo::undoTransformOperation("Retransform node", ctx,
                                           reinterpret_cast<scene::ITransformable*>(transformable));
    }

    vtable_call<Fn_GroupAddChild>(group, 0x70)(group, child);
    vtable_call<Fn_HolderRegister>(holder, 0x58)(holder, child);

    if (hasTransform) {
        scene::getWorldToNodeTransform(parent, parentWorldToNode);
        MultiplyZMatrix(worldMatrix, parentWorldToNode, localMatrix);
        scene::setITransformableMatrix(reinterpret_cast<ZUnknown*>(child), localMatrix);
    }

    const bool ok = NodeParentIs(child, parent);
    ReleaseObj(transformable);
    ReleaseObj(group);
    return ok;
}

bool IsDummyNode(scene::INode* node) {
    void* dummy = nullptr;
    const bool isDummy =
        vtable_call<QI>(node, 0x10)(node, kDummyNodeIface, &dummy) == ZR_OK && dummy != nullptr;
    ReleaseObj(dummy);
    return isDummy;
}

// IDummyNode properties panel (CDummyNodeProperties @ Meshes.zmc FUN_180044910):
// +0x78 setScale(x,y,z) — "Scale X/Y/Z" fields (factory default 0.1f)
// +0x68 setDisplay(color, solid, ...) — "Solid" checkbox
bool ApplyDummyLightingProps(core::IProcParams* ctx, scene::INode* dummyNode) {
    void* dummyIface = nullptr;
    if (vtable_call<QI>(dummyNode, 0x10)(dummyNode, kDummyNodeIface, &dummyIface) != ZR_OK ||
        dummyIface == nullptr) {
        return false;
    }

    core::undo::undoDummyNode("Change dummy properties", ctx,
                              reinterpret_cast<scene::IDummyNode*>(dummyIface));

    ZColor displayColor;
    char solid = 0;
    int shape = 0;
    int axis = 0;
    char centered = 0;
    vtable_call<Fn_DummyGetDisplay>(dummyIface, 0x70)(dummyIface, &displayColor, &solid, &shape,
                                                      &axis, &centered);
    vtable_call<Fn_DummySetDisplay>(dummyIface, 0x68)(dummyIface, &displayColor, 0, shape, &axis,
                                                      &centered);

    vtable_call<Fn_DummySetScale>(dummyIface, 0x78)(dummyIface, kDummyDisplayScale,
                                                    kDummyDisplayScale, kDummyDisplayScale);

    char name[128];
    ReadNodeName(dummyNode, name, sizeof(name));
    DebugLog::Print("TriggerLighting: dummy props \"%s\" — scale %.1f, solid off", name,
                    kDummyDisplayScale);

    ReleaseObj(dummyIface);
    return true;
}

// CConvertToDummyContextTool::apply per-node path (holder+0x50 replace).
bool ConvertNodeToDummy(core::IProcParams* ctx, void* holder, scene::INode* meshNode) {
    if (meshNode == nullptr) {
        return false;
    }
    if (IsDummyNode(meshNode)) {
        return ApplyDummyLightingProps(ctx, meshNode);
    }

    void* factory = nullptr;
    if (vtable_call<Fn_GetFactory>(holder, 0x40)(holder, &factory) != ZR_OK || factory == nullptr) {
        return false;
    }

    ZString dummyIface(kDummyNodeIface);
    void* newDummy = nullptr;
    vtable_call<Fn_FactoryCreate>(factory, 0x60)(factory, &dummyIface, &newDummy);
    if (newDummy == nullptr) {
        ReleaseObj(factory);
        return false;
    }

    ZString title;
    core::getINamedTitle(reinterpret_cast<ZUnknown*>(meshNode), title);
    auto* const newNode = reinterpret_cast<ZUnknown*>(newDummy);
    core::setINamedTitle(newNode, static_cast<const char*>(title));

    ZMatrix localMatrix{};
    scene::getITransformableMatrix(reinterpret_cast<ZUnknown*>(meshNode), localMatrix);
    scene::setITransformableMatrix(newNode, localMatrix);

    auto* const meshRaw = reinterpret_cast<char*>(meshNode);
    auto* const dummyRaw = reinterpret_cast<char*>(newDummy);
    *reinterpret_cast<uint32_t*>(dummyRaw + 0x14) = *reinterpret_cast<uint32_t*>(meshRaw + 0x14);
    *reinterpret_cast<uint32_t*>(dummyRaw + 0x18) = *reinterpret_cast<uint32_t*>(meshRaw + 0x18);

    void* srcOpts = nullptr;
    void* dstOpts = nullptr;
    if (vtable_call<QI>(meshNode, 0x10)(meshNode, kUserDefinedOptsIface, &srcOpts) == ZR_OK &&
        srcOpts != nullptr &&
        vtable_call<QI>(newDummy, 0x10)(newDummy, kUserDefinedOptsIface, &dstOpts) == ZR_OK &&
        dstOpts != nullptr) {
        core::ui::controls::copyUserDefinedOptions(
            reinterpret_cast<core::ui::controls::IUserDefinedOptions*>(srcOpts),
            reinterpret_cast<core::ui::controls::IUserDefinedOptions*>(dstOpts));
    }
    ReleaseObj(srcOpts);
    ReleaseObj(dstOpts);

    ZBlackBox undoBox;
    undoBox.addUnknown(reinterpret_cast<ZUnknown*>(meshNode));
    undoBox.addUnknown(newNode);
    core::undo::createCommonUndo(core::undo::ReplaceNodeWithDummy, "Replace node with dummy",
                                 &undoBox);

    char name[128];
    ReadNodeName(meshNode, name, sizeof(name));

    vtable_call<Fn_HolderReplace>(holder, 0x50)(holder, meshNode, newDummy);

    DebugLog::Print("TriggerLighting: converted \"%s\" (%p) to dummy (%p)", name, meshNode,
                    newDummy);

    const bool propsOk =
        ApplyDummyLightingProps(ctx, reinterpret_cast<scene::INode*>(newDummy));

    ReleaseObj(newDummy);
    ReleaseObj(factory);
    return propsOk;
}

struct SelectedNode {
    scene::INode* node;
    char name[128];
};

struct ParentPair {
    scene::INode* parent;
    scene::INode* child;
    char name[128];
};

bool ParentOnePair(core::IProcParams* ctx, void* holder, scene::INode* parent,
                   scene::INode* child, const char** methodOut) {
    if (parent == nullptr || child == nullptr || parent == child) {
        return false;
    }
    if (NodeParentIs(child, parent)) {
        if (methodOut != nullptr) {
            *methodOut = "already nested";
        }
        return true;
    }

    if (TryParentExistingToGroup(ctx, holder, child, parent)) {
        if (methodOut != nullptr) {
            *methodOut = "group drop (0x70+0x58)";
        }
        return true;
    }
    if (TryParentViaHolderReparent(ctx, holder, child, parent)) {
        if (methodOut != nullptr) {
            *methodOut = "holder+0x60 ChangeParent";
        }
        return true;
    }
    return false;
}

bool CollectAllSelected(core::IProcParams* ctx, std::vector<SelectedNode>& out) {
    scene::CSubsetIterator iter;
    if (iter.initialize(ctx, true) != ZR_OK) {
        return false;
    }

    while (iter.next()) {
        scene::INode* node = nullptr;
        if (iter.getNode(&node) != ZR_OK || node == nullptr) {
            continue;
        }

        SelectedNode entry{};
        entry.node = node;
        AddRefNode(entry.node);
        if (!ReadNodeName(entry.node, entry.name, sizeof(entry.name)) || entry.name[0] == '\0') {
            ReleaseNode(entry.node);
            continue;
        }
        out.push_back(entry);
    }

    return !out.empty();
}

// Group selection by name (preserving subset order). Each name with 2+ nodes
// yields pairs: 1st = parent, 2nd = child, then 3rd/4th, etc.
void BuildNamePairs(const std::vector<SelectedNode>& selected, std::vector<ParentPair>& pairs,
                    int* unpairedOut) {
    std::unordered_map<std::string, std::vector<scene::INode*>> byName;
    byName.reserve(selected.size());

    for (const SelectedNode& entry : selected) {
        byName[entry.name].push_back(entry.node);
    }

    int unpaired = 0;
    for (const auto& group : byName) {
        const std::vector<scene::INode*>& nodes = group.second;
        if (nodes.size() < 2) {
            unpaired += static_cast<int>(nodes.size());
            continue;
        }

        for (size_t i = 0; i + 1 < nodes.size(); i += 2) {
            ParentPair pair{};
            pair.parent = nodes[i];
            pair.child = nodes[i + 1];
            std::snprintf(pair.name, sizeof(pair.name), "%s", group.first.c_str());
            pairs.push_back(pair);
        }

        if ((nodes.size() % 2) != 0) {
            unpaired += 1;
        }
    }

    if (unpairedOut != nullptr) {
        *unpairedOut = unpaired;
    }
}

void ReleaseSelected(std::vector<SelectedNode>& selected,
                     const std::unordered_set<scene::INode*>& skipRelease) {
    for (SelectedNode& entry : selected) {
        if (skipRelease.count(entry.node) != 0) {
            entry.node = nullptr;
            continue;
        }
        ReleaseNode(entry.node);
        entry.node = nullptr;
    }
    selected.clear();
}

} // namespace

LightingStepResult TriggerLightingStep1_ResetAxes() {
    Diag::Scope scope(Diag::Action::AxesReset);
    Diag::SetStep(Diag::Step::S30);
    LightingStepResult result{};
    result.ok = false;
    std::snprintf(result.message, sizeof(result.message), "No scene context.");

    core::IProcParams* ctx = GetCurrentProcParams();
    if (ctx == nullptr) {
        std::snprintf(result.message, sizeof(result.message),
                      "Open a scene and select mesh node(s) first.");
        return result;
    }

    if (SyncSelectionSubset(ctx, &result) < 0) {
        ReleaseProcParams(ctx);
        return result;
    }

    Diag::SetStep(Diag::Step::S31);
    if (!RunCommandBarTool(kAxesToolClass, "Reset to World", ctx, &result,
                           ConfigureAxesResetWorld)) {
        Diag::StepDone();
        ReleaseProcParams(ctx);
        return result;
    }
    if (!RunCommandBarTool(kAxesToolClass, "Center to Object", ctx, &result,
                           ConfigureAxesCenterObject)) {
        Diag::StepDone();
        ReleaseProcParams(ctx);
        return result;
    }
    Diag::StepDone();

    ReleaseProcParams(ctx);

    core::events::sceneOveralChanges(true, true);
    result.ok = true;
    std::snprintf(result.message, sizeof(result.message),
                  "Step 1 done — axes reset to world, then centered to object.");
    return result;
}

LightingStepResult TriggerLightingStep2_ParentMeshUnderMesh() {
    Diag::Scope scope(Diag::Action::NestParent);
    Diag::SetStep(Diag::Step::S32);
    LightingStepResult result{};
    result.ok = false;
    std::snprintf(result.message, sizeof(result.message), "No scene context.");

    core::IProcParams* ctx = GetCurrentProcParams();
    if (ctx == nullptr) {
        std::snprintf(result.message, sizeof(result.message),
                      "Open a scene first.");
        return result;
    }

    const int count = SyncSelectionSubset(ctx, &result);
    if (count < 2) {
        std::snprintf(result.message, sizeof(result.message),
                      "Select 2+ meshes — pair by matching name (parent first).");
        ReleaseProcParams(ctx);
        return result;
    }

    std::vector<SelectedNode> selected;
    if (!CollectAllSelected(ctx, selected)) {
        std::snprintf(result.message, sizeof(result.message),
                      "Could not read selection.");
        ReleaseProcParams(ctx);
        return result;
    }

    std::vector<ParentPair> pairs;
    int unpaired = 0;
    BuildNamePairs(selected, pairs, &unpaired);
    if (pairs.empty()) {
        ReleaseSelected(selected, {});
        std::snprintf(result.message, sizeof(result.message),
                      "No name pairs in selection — need 2 nodes with the same name.");
        ReleaseProcParams(ctx);
        return result;
    }

    void* holder = GetSceneHolder();
    if (holder == nullptr) {
        ReleaseSelected(selected, {});
        std::snprintf(result.message, sizeof(result.message),
                      "No scene holder — cannot parent.");
        ReleaseProcParams(ctx);
        return result;
    }

    Diag::SetStep(Diag::Step::S33);
    core::undo::beginUndoBranch("Parent meshes + convert parents");
    Diag::StepDone();

    int okCount = 0;
    int failCount = 0;
    std::unordered_set<scene::INode*> parentsToConvert;
    for (const ParentPair& pair : pairs) {
        const char* method = nullptr;
        Diag::SetStep(Diag::Step::S34);
        const bool attached = ParentOnePair(ctx, holder, pair.parent, pair.child, &method);
        Diag::StepDone();

        char parentName[128];
        char childName[128];
        ReadNodeName(pair.parent, parentName, sizeof(parentName));
        ReadNodeName(pair.child, childName, sizeof(childName));

        DebugLog::Print(
            "TriggerLighting: parent \"%s\" (%p) <- child \"%s\" (%p) via %s (verified=%s)",
            parentName, pair.parent, childName, pair.child,
            method != nullptr ? method : "none", attached ? "yes" : "no");

        if (attached) {
            okCount += 1;
            parentsToConvert.insert(pair.parent);
        } else {
            failCount += 1;
        }
    }

    int convertOk = 0;
    int convertFail = 0;
    const int parentTargetCount = static_cast<int>(parentsToConvert.size());
    std::unordered_set<scene::INode*> replacedParents;
    for (scene::INode* parent : parentsToConvert) {
        Diag::SetStep(Diag::Step::S35);
        if (ConvertNodeToDummy(ctx, holder, parent)) {
            Diag::StepDone();
            convertOk += 1;
            replacedParents.insert(parent);
        } else {
            Diag::StepDone();
            convertFail += 1;
        }
    }

    Diag::SetStep(Diag::Step::S36);
    core::undo::commitUndoBranch();
    Diag::StepDone();
    ReleaseObj(holder);
    ReleaseSelected(selected, replacedParents);
    ReleaseProcParams(ctx);

    core::events::sceneOveralChanges(true, true);

    if (okCount == 0) {
        std::snprintf(result.message, sizeof(result.message),
                      "Step 2 failed — could not nest any of %d pair(s). Check log.",
                      static_cast<int>(pairs.size()));
        return result;
    }

    result.ok = true;
    if (failCount == 0 && convertFail == 0 && unpaired == 0) {
        std::snprintf(result.message, sizeof(result.message),
                      "Step 2 ok — nested %d, dummy %d (scale 0.1, solid off).",
                      okCount, convertOk);
    } else if (failCount == 0 && convertFail == 0) {
        std::snprintf(result.message, sizeof(result.message),
                      "Step 2 ok — nested %d, %d dummy; %d unmatched.",
                      okCount, convertOk, unpaired);
    } else {
        std::snprintf(result.message, sizeof(result.message),
                      "Step 2 partial — nest %d/%d, dummy %d/%d.",
                      okCount, static_cast<int>(pairs.size()), convertOk, parentTargetCount);
    }
    return result;
}

