// auto_name_tool.cpp

#include "zm_types.h"
#include "debug_log.h"
#include "crash_trace.h"
#include "diag.h"
#include "selection_sync.h"
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>

const char* kAutoNameToolClassName = "core::tools::CAutoNameTool";

namespace {

using QI  = ZRESULT (*)(void* self, const char* name, void** out);
using Rel = uint64_t (*)(void* self);

// Generic vtable-call signatures used by the scene walk below. All offsets
// come straight from Ghidra decompiles of shared::CSubsetFormer::formSubset
// (Viewports.zms, 0x18000f270) and scene::CSubsetIterator::initialize
// (ZModeler3.exe, 0x1400cab30).
using Fn_GetOut  = ZRESULT  (*)(void* self, void** out);
using Fn_GetRoot = ZRESULT  (*)(void* self, void** out, int a, int b);
using Fn_Reset   = void     (*)(void* self);
using Fn_Next    = ZRESULT  (*)(void* self, void** out);
using Fn_Status  = uint32_t (*)(void* self);
using Fn_Int     = int      (*)(void* self);

void ReleaseObj(void* obj) {
    if (obj != nullptr) {
        vtable_call<Rel>(obj, 0x08)(obj);
    }
}

// Reads a node's current name via its core::INamed interface. INamed's
// vtable slot +0x30 writes the title into a ZString (confirmed from
// NodesService.zms, which does exactly this on browser nodes). Returns true
// if the node exposed INamed. Caller gets the name copied into `outName`.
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

    const char* text = title; // ZString::operator const char*
    if (text != nullptr && outSize > 0) {
        std::snprintf(outName, outSize, "%s", text);
    }

    vtable_call<Rel>(named, 0x08)(named);
    return true;
}

enum class RenameMode { Prefix, LodSuffix };
constexpr int kMaxLodIndex = 4;

// Returns true if the node exposes scene::IDummyNode (i.e. it is a dummy/null
// object used as a parent container, not a renderable mesh).
bool IsDummyNode(scene::INode* node) {
    void* dummy = nullptr;
    const bool isDummy =
        vtable_call<QI>(node, 0x10)(node, "scene::IDummyNode", &dummy) == ZR_OK &&
        dummy != nullptr;
    if (isDummy && dummy != nullptr) {
        vtable_call<Rel>(dummy, 0x08)(dummy);
    }
    return isDummy;
}

// Removes a trailing _L0 .. _L4 suffix before re-applying LOD tags.
void StripTrailingLodSuffix(char* name) {
    size_t len = std::strlen(name);
    if (len >= 3 && name[len - 3] == '_' && name[len - 2] == 'L') {
        char digit = name[len - 1];
        if (digit >= '0' && digit <= '4') {
            name[len - 3] = '\0';
        }
    }
}

// Parses a 1-based index from names like "siren5", "siren_5", or bare "siren".
int ParsePrefixIndex(const char* prefix, const char* name) {
    if (prefix == nullptr || prefix[0] == '\0' || name == nullptr || name[0] == '\0') {
        return 0;
    }

    const size_t prefixLen = std::strlen(prefix);
    for (const char* cursor = name; *cursor != '\0'; ++cursor) {
        if (std::strncmp(cursor, prefix, prefixLen) != 0) {
            continue;
        }

        cursor += prefixLen;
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

bool IsExcludedNode(void* node, const std::vector<void*>& excluded) {
    for (void* excludedNode : excluded) {
        if (excludedNode == node) {
            return true;
        }
    }
    return false;
}

void BuildTargetName(RenameMode mode, const char* prefix, int index, const char* oldName,
                     char* out, size_t outSize) {
    if (mode == RenameMode::Prefix) {
        std::snprintf(out, outSize, "%s%d", prefix, index);
        return;
    }

    char base[128];
    if (oldName != nullptr && oldName[0] != '\0') {
        std::snprintf(base, sizeof(base), "%s", oldName);
    } else {
        std::snprintf(base, sizeof(base), "%s", "node");
    }
    StripTrailingLodSuffix(base);

    int lod = index - 1;
    if (lod > kMaxLodIndex) {
        lod = kMaxLodIndex;
    }
    std::snprintf(out, outSize, "%s_L%d", base, lod);
}

const char* UndoLabelForMode(RenameMode mode) {
    return (mode == RenameMode::LodSuffix) ? "Auto LOD Rename" : "Auto Rename";
}

// Returns 1 if the name changed, 0 if already correct, -1 on failure.
int ApplyNodeRename(scene::INode* node, const char* newName, int index, const char* oldName) {
    if (oldName != nullptr && std::strcmp(oldName, newName) == 0) {
        DebugLog::Print("  unchanged #%d: \"%s\" (already target name)", index, oldName);
        return 0;
    }

    const ZRESULT renameResult =
        core::setINamedTitle(reinterpret_cast<ZUnknown*>(node), newName);
    if (renameResult != ZR_OK) {
        DebugLog::Print("  WARNING: rename #%d failed (result=%d)", index, renameResult);
        return -1;
    }

    // Fire the per-node scene event (slot 3).  This is what makes
    // CNodesBrowser::FUN_180017d90 compare the old tree-row label to the
    // node's new INamed title and push the update via ITreeControl+0xE0.
    // Without this the Hierarchy sidebar label stays stale even though the
    // scene name is already correct.
    core::events::sceneNodeChange(node, 0);

    ZString verify;
    if (core::getINamedTitle(reinterpret_cast<ZUnknown*>(node), verify) == ZR_OK) {
        DebugLog::Print("  renamed #%d: \"%s\" -> \"%s\" (verify=\"%s\")", index, oldName, newName,
                        static_cast<const char*>(verify));
    } else {
        DebugLog::Print("  renamed #%d: \"%s\" -> \"%s\"", index, oldName, newName);
    }
    return 1;
}

// Walks the current selection subset and renames each node. `rebuildSelection`
// is passed straight to CSubsetIterator::initialize: false = use the subset the
// toolbar pipeline already formed; true = force the iterator to (re)build the
// subset from the current scene selection (needed when we run outside the
// normal toolbar dispatch, e.g. from our hotkey). Returns number renamed, or
// -1 if initialize failed.
//
// LOD mode group logic:
//   The user selects parent dummy nodes together with their mesh children.
//   CSubsetIterator returns nodes in hierarchy order (parent before children).
//   When we encounter a dummy node we record its stripped base name and reset
//   the LOD counter to 0 — the dummy itself is NOT renamed.  Every non-dummy
//   node that follows gets renamed <groupBase>_L<counter> and the counter
//   increments.  When the next dummy appears the counter resets again.
int RenamePass(core::IProcParams* ctx, const char* usePrefix, RenameMode mode,
               bool rebuildSelection, int startIndex, int* unchangedOut) {
    if (unchangedOut != nullptr) {
        *unchangedOut = 0;
    }

    DebugLog::Print("--- selection pass (rebuild=%s, mode=%s, start=%d) ---",
                    rebuildSelection ? "true" : "false",
                    mode == RenameMode::LodSuffix ? "lod" : "prefix", startIndex);

    scene::CSubsetIterator iter;
    ZRESULT initResult = iter.initialize(ctx, rebuildSelection);
    if (initResult != ZR_OK) {
        DebugLog::Print("CSubsetIterator::initialize failed (result=%d)", initResult);
        return -1;
    }

    int index = (mode == RenameMode::Prefix) ? startIndex : 1;
    int renamedCount = 0;
    int unchangedCount = 0;
    int seen = 0;

    // LOD mode state: base name of the current parent dummy group + per-group counter.
    char lodGroupBase[64] = {};
    int  lodGroupCounter  = 0;

    while (iter.next()) {
        scene::INode* node = nullptr;
        if (iter.getNode(&node) != ZR_OK || node == nullptr) {
            DebugLog::Print("  selected #%d: <no node from iterator>", index);
            continue;
        }
        seen++;

        char oldName[64];
        bool hasName = ReadNodeName(node, oldName, sizeof(oldName));
        DebugLog::Print("  selected #%d: node=%p currentName=\"%s\"%s",
                        index, node, hasName ? oldName : "",
                        hasName ? "" : " (no INamed interface)");

        if (mode == RenameMode::LodSuffix) {
            if (IsDummyNode(node)) {
                // Parent dummy — leave it unchanged, start a new LOD group.
                char base[64] = {};
                if (hasName) {
                    std::snprintf(base, sizeof(base), "%s", oldName);
                    StripTrailingLodSuffix(base);
                } else {
                    std::snprintf(base, sizeof(base), "node");
                }
                std::snprintf(lodGroupBase, sizeof(lodGroupBase), "%s", base);
                lodGroupCounter = 0;
                DebugLog::Print("  LOD group: dummy node \"%s\" -> base=\"%s\" (skipped)",
                                oldName, lodGroupBase);
                index++;
                continue;
            }

            // Non-dummy child mesh — rename using the current group's base name.
            char newName[64];
            if (lodGroupBase[0] == '\0') {
                // No dummy parent seen yet; fall back to the node's own stripped name.
                char base[64] = {};
                if (hasName) {
                    std::snprintf(base, sizeof(base), "%s", oldName);
                    StripTrailingLodSuffix(base);
                } else {
                    std::snprintf(base, sizeof(base), "node");
                }
                std::snprintf(newName, sizeof(newName), "%s_L%d", base,
                              lodGroupCounter <= kMaxLodIndex ? lodGroupCounter : kMaxLodIndex);
            } else {
                std::snprintf(newName, sizeof(newName), "%s_L%d", lodGroupBase,
                              lodGroupCounter <= kMaxLodIndex ? lodGroupCounter : kMaxLodIndex);
            }

            DebugLog::Print("  LOD child #%d: \"%s\" -> \"%s\" (group=%s counter=%d)",
                            index, oldName, newName, lodGroupBase, lodGroupCounter);

            const int result = ApplyNodeRename(node, newName, index, hasName ? oldName : "");
            if (result > 0) {
                ++renamedCount;
                ++lodGroupCounter;
            } else if (result == 0) {
                ++unchangedCount;
                ++lodGroupCounter;
            }
            index++;
            continue;
        }

        // Prefix mode — original flat-numbering logic.
        char newName[64];
        BuildTargetName(mode, usePrefix, index, hasName ? oldName : "", newName, sizeof(newName));

        const int result =
            ApplyNodeRename(node, newName, index, hasName ? oldName : "");
        if (result > 0) {
            ++renamedCount;
        } else if (result == 0) {
            ++unchangedCount;
        }

        index++;
    }

    if (unchangedOut != nullptr) {
        *unchangedOut = unchangedCount;
    }

    DebugLog::Print("--- pass saw %d node(s), changed %d, unchanged %d ---",
                    seen, renamedCount, unchangedCount);
    return renamedCount;
}

// ---------------------------------------------------------------------
// Manual scene walk fallback.
//
// Ghidra findings this is built on (no guessing):
//   * shared::CSubsetFormer::formSubset (Viewports.zms, 0x18000f270) builds
//     the selection subset by walking the scene graph, NOT by asking the
//     Nodes Browser. It gets the root via host->vtable[+0x60] (selection
//     holder), then holder->vtable[+0x20](&root, 1, 0), then iterates each
//     node's child collection (node->vtable[+0x30]) and, for group nodes,
//     the collection from "scene::IGroupNode" vtable[+0x78].
//   * A node's status flags come from the sub-object at node+8, second
//     vtable slot 0. scene::subsetConvenientStatus (ZModeler3.exe,
//     0x1400c7a20) accepts a node at object level only when
//     (status & 0x85) == 1 && (status & 0x2) != 0 — bit 0x2 is the scene
//     "selected" flag.
//
// We reproduce that walk here, logging every node's name and raw status so
// the log shows exactly which flags the user's selection actually set.
// ---------------------------------------------------------------------

uint32_t GetNodeStatus(void* node) {
    void* sub = static_cast<char*>(node) + 8;
    return vtable_call<Fn_Status>(sub, 0x00)(sub);
}

void AddRefObj(void* obj) {
    using Fn_AddRef = void (*)(void* self);
    vtable_call<Fn_AddRef>(obj, 0x00)(obj);
}

// Iterates a ZModeler node collection: reset via second-vtable +0x30, then
// next via +0x48 until it stops returning ZR_OK (same pattern formSubset and
// CSubsetIterator::initialize use).
template <typename Callback>
void ForEachInCollection(void* collection, Callback&& cb) {
    void* it = static_cast<char*>(collection) + 8;
    vtable_call<Fn_Reset>(it, 0x30)(it);

    void* node = nullptr;
    while (vtable_call<Fn_Next>(it, 0x48)(it, &node) == ZR_OK) {
        if (node != nullptr) {
            cb(node);
            ReleaseObj(node);
            node = nullptr;
        }
    }
}

void* GetSceneRoot() {
    core::IModeler* host = g_pZModeler33x_dx11_x64;
    if (host == nullptr) {
        return nullptr;
    }

    void* holder = nullptr;
    vtable_call<Fn_GetOut>(host, 0x60)(host, &holder);
    if (holder == nullptr) {
        return nullptr;
    }

    void* root = nullptr;
    vtable_call<Fn_GetRoot>(holder, 0x20)(holder, &root, 1, 0);
    ReleaseObj(holder);
    return root;
}

template <typename VisitChild>
void WalkChildren(void* node, VisitChild&& visitChild) {
    void* group = nullptr;
    if (vtable_call<QI>(node, 0x10)(node, "scene::IGroupNode", &group) == ZR_OK && group != nullptr) {
        if (vtable_call<Fn_Int>(group, 0x80)(group) == 2) {
            void* groupKids = nullptr;
            if (vtable_call<Fn_GetOut>(group, 0x78)(group, &groupKids) == ZR_OK && groupKids != nullptr) {
                ForEachInCollection(groupKids, [&](void* child) { visitChild(child); });
                ReleaseObj(groupKids);
            }
        }
        ReleaseObj(group);
    }

    void* kids = nullptr;
    if (vtable_call<Fn_GetOut>(node, 0x30)(node, &kids) == ZR_OK && kids != nullptr) {
        ForEachInCollection(kids, [&](void* child) { visitChild(child); });
        ReleaseObj(kids);
    }
}

void ScanNodeForMaxPrefix(void* node, const char* prefix, const std::vector<void*>& excluded,
                          int* maxOut) {
    if (!IsExcludedNode(node, excluded)) {
        char name[64];
        if (ReadNodeName(static_cast<scene::INode*>(node), name, sizeof(name))) {
            const int parsed = ParsePrefixIndex(prefix, name);
            if (parsed > *maxOut) {
                *maxOut = parsed;
            }
        }
    }

    WalkChildren(node, [&](void* child) { ScanNodeForMaxPrefix(child, prefix, excluded, maxOut); });
}

int FindMaxPrefixIndexInScene(const char* prefix, const std::vector<void*>& excluded) {
    void* root = GetSceneRoot();
    if (root == nullptr) {
        DebugLog::Print("prefix scan: no scene root");
        return 0;
    }

    int maxIndex = 0;
    void* rootKids = nullptr;
    if (vtable_call<Fn_GetOut>(root, 0x30)(root, &rootKids) == ZR_OK && rootKids != nullptr) {
        ForEachInCollection(rootKids, [&](void* child) {
            ScanNodeForMaxPrefix(child, prefix, excluded, &maxIndex);
        });
        ReleaseObj(rootKids);
    }

    ReleaseObj(root);
    DebugLog::Print("prefix scan: highest existing \"%s\" index = %d (excluding %d selected)",
                    prefix, maxIndex, static_cast<int>(excluded.size()));
    return maxIndex;
}

void CollectSelectedNode(void* node, int depth, std::vector<void*>& selectedOut) {
    uint32_t status = GetNodeStatus(node);

    char name[64];
    bool hasName = ReadNodeName(static_cast<scene::INode*>(node), name, sizeof(name));

    bool candidate = (status & 0x85) == 1;
    bool selected = candidate && (status & 0x2);
    bool marked = candidate && (status & 0x8);

    DebugLog::Print("  %*swalk: node=%p name=\"%s\" status=0x%08X%s%s",
                    depth * 2, "", node, hasName ? name : "<unnamed>", status,
                    selected ? " [SELECTED]" : "", marked ? " [MARKED]" : "");

    if (selected || marked) {
        AddRefObj(node);
        selectedOut.push_back(node);
    }

    WalkChildren(node, [&](void* child) { CollectSelectedNode(child, depth + 1, selectedOut); });
}

bool CollectSelectedNodesFromScene(std::vector<void*>& selectedOut) {
    selectedOut.clear();

    void* root = GetSceneRoot();
    if (root == nullptr) {
        return false;
    }

    void* rootKids = nullptr;
    if (vtable_call<Fn_GetOut>(root, 0x30)(root, &rootKids) == ZR_OK && rootKids != nullptr) {
        ForEachInCollection(rootKids, [&](void* child) { CollectSelectedNode(child, 1, selectedOut); });
        ReleaseObj(rootKids);
    }

    ReleaseObj(root);
    return true;
}

void ReleaseCollectedNodes(std::vector<void*>& nodes) {
    for (void* node : nodes) {
        ReleaseObj(node);
    }
    nodes.clear();
}

// Full fallback pass: walk the scene from the root, log everything, rename
// whatever carries the selected bit. Returns number renamed, or -1 if we
// couldn't even reach the scene root.
int ManualSceneWalkPass(core::IProcParams* ctx, const char* usePrefix, RenameMode mode,
                        int startIndex, int* unchangedOut) {
    if (unchangedOut != nullptr) {
        *unchangedOut = 0;
    }

    DebugLog::Print("--- manual scene walk (logs every node + status flags) ---");

    std::vector<void*> selectedNodes;
    if (!CollectSelectedNodesFromScene(selectedNodes)) {
        DebugLog::Print("manual walk: could not reach scene root");
        return -1;
    }

    DebugLog::Print("manual walk: %d node(s) carry selected (0x2) or marked (0x8) bit",
                    static_cast<int>(selectedNodes.size()));

    int renamedCount = 0;
    int unchangedCount = 0;
    int index = (mode == RenameMode::Prefix) ? startIndex : 1;

    char lodGroupBase[64] = {};
    int  lodGroupCounter  = 0;

    for (void* node : selectedNodes) {
        char oldName[64];
        ReadNodeName(static_cast<scene::INode*>(node), oldName, sizeof(oldName));

        if (mode == RenameMode::LodSuffix) {
            if (IsDummyNode(static_cast<scene::INode*>(node))) {
                char base[64] = {};
                std::snprintf(base, sizeof(base), "%s", oldName);
                StripTrailingLodSuffix(base);
                std::snprintf(lodGroupBase, sizeof(lodGroupBase), "%s", base);
                lodGroupCounter = 0;
                DebugLog::Print("  manual LOD group: dummy \"%s\" -> base=\"%s\" (skipped)",
                                oldName, lodGroupBase);
                index += 1;
                ReleaseObj(node);
                continue;
            }

            char newName[64];
            const char* base = (lodGroupBase[0] != '\0') ? lodGroupBase : oldName;
            std::snprintf(newName, sizeof(newName), "%s_L%d", base,
                          lodGroupCounter <= kMaxLodIndex ? lodGroupCounter : kMaxLodIndex);

            const int result =
                ApplyNodeRename(static_cast<scene::INode*>(node), newName, index, oldName);
            if (result > 0) {
                renamedCount += 1;
                lodGroupCounter += 1;
            } else if (result == 0) {
                unchangedCount += 1;
                lodGroupCounter += 1;
            }
            index += 1;
            ReleaseObj(node);
            continue;
        }

        char newName[64];
        BuildTargetName(mode, usePrefix, index, oldName, newName, sizeof(newName));

        const int result =
            ApplyNodeRename(static_cast<scene::INode*>(node), newName, index, oldName);
        if (result > 0) {
            renamedCount += 1;
        } else if (result == 0) {
            unchangedCount += 1;
        }
        index += 1;

        ReleaseObj(node);
    }

    ReleaseCollectedNodes(selectedNodes);

    if (unchangedOut != nullptr) {
        *unchangedOut = unchangedCount;
    }

    DebugLog::Print("--- manual walk done: changed %d, unchanged %d ---", renamedCount,
                    unchangedCount);
    return renamedCount;
}

} // namespace

static ZRESULT RunRenamePipeline(core::IProcParams* ctx, const char* prefix, RenameMode mode,
                                 uint32_t* resultFlags, int* changedOut, int* unchangedOut,
                                 int* selectedOut, int* lodSkippedOut) {
    Diag::Scope scope(mode == RenameMode::LodSuffix ? Diag::Action::LodRename
                                                    : Diag::Action::Rename);
    static const char* kFallbackPrefix = "siren";
    const char* usePrefix = (prefix != nullptr && prefix[0] != '\0') ? prefix : kFallbackPrefix;

    if (changedOut != nullptr) {
        *changedOut = 0;
    }
    if (unchangedOut != nullptr) {
        *unchangedOut = 0;
    }
    if (selectedOut != nullptr) {
        *selectedOut = 0;
    }
    if (lodSkippedOut != nullptr) {
        *lodSkippedOut = 0;
    }

    if (mode == RenameMode::LodSuffix) {
        DebugLog::Print("AutoNameTool LOD suffix rename (_L0.._L%d) on selection.", kMaxLodIndex);
    } else {
        DebugLog::Print("AutoNameTool rename pass starting (prefix=\"%s\").", usePrefix);
    }

    CrashTrace::SetStep(Diag::Step::S12);
    char syncErr[128];
    const int selectedCount = SyncToolSelection(ctx, syncErr, sizeof(syncErr));
    CrashTrace::StepDone(Diag::Step::S12);
    if (selectedCount < 0) {
        DebugLog::Print("AutoNameTool: selection sync failed: %s", syncErr);
        return static_cast<ZRESULT>(ZR_NOT_FOUND);
    }
    if (selectedOut != nullptr) {
        *selectedOut = selectedCount;
    }

    CrashTrace::SetStep(Diag::Step::S13);
    core::undo::beginUndoBranch(UndoLabelForMode(mode));
    CrashTrace::StepDone(Diag::Step::S13);

    int unchangedCount = 0;
    int renamedCount = 0;
    int startIndex = 1;
    std::vector<void*> selectedForScan;

    if (mode == RenameMode::Prefix) {
        if (CollectSelectedNodesFromScene(selectedForScan)) {
            const int maxExisting = FindMaxPrefixIndexInScene(usePrefix, selectedForScan);
            startIndex = maxExisting + 1;
            DebugLog::Print("AutoNameTool: continuing prefix \"%s\" from index %d.", usePrefix,
                            startIndex);
        } else {
            DebugLog::Print("AutoNameTool: scene scan unavailable; starting at index 1.");
        }
    }

    CrashTrace::SetStep(Diag::Step::S14);
    renamedCount = RenamePass(ctx, usePrefix, mode, true, startIndex, &unchangedCount);
    CrashTrace::StepDone(Diag::Step::S14);

    if (renamedCount <= 0 && unchangedCount <= 0) {
        DebugLog::Print("Selection pass found no nodes; trying manual scene walk.");
        CrashTrace::SetStep(Diag::Step::S15);
        int walkUnchanged = 0;
        const int walked = ManualSceneWalkPass(ctx, usePrefix, mode, startIndex, &walkUnchanged);
        CrashTrace::StepDone(Diag::Step::S15);
        if (walked > renamedCount) {
            renamedCount = walked;
        }
        if (walkUnchanged > unchangedCount) {
            unchangedCount = walkUnchanged;
        }
    }

    ReleaseCollectedNodes(selectedForScan);

    CrashTrace::SetStep(Diag::Step::S16);
    core::undo::commitUndoBranch();
    CrashTrace::StepDone(Diag::Step::S16);

    if (renamedCount > 0) {
        CrashTrace::SetStep(Diag::Step::S17);
        core::events::sceneOveralChanges(true, true);
        CrashTrace::StepDone(Diag::Step::S17);
    }

    if (changedOut != nullptr) {
        *changedOut = renamedCount;
    }
    if (unchangedOut != nullptr) {
        *unchangedOut = unchangedCount;
    }

    DebugLog::Print("AutoNameTool finished: %d selected, %d changed, %d unchanged.",
                    selectedCount, renamedCount, unchangedCount);

    if (resultFlags != nullptr) {
        *resultFlags |= 0xb;
    }
    return ZR_OK;
}

ZRESULT RunAutoRename(core::IProcParams* ctx, const char* prefix, uint32_t* resultFlags,
                      int* changedOut, int* unchangedOut, int* selectedOut) {
    return RunRenamePipeline(ctx, prefix, RenameMode::Prefix, resultFlags,
                             changedOut, unchangedOut, selectedOut, nullptr);
}

ZRESULT RunAutoLodRename(core::IProcParams* ctx, uint32_t* resultFlags,
                         int* changedOut, int* unchangedOut, int* selectedOut,
                         int* skippedOut) {
    return RunRenamePipeline(ctx, nullptr, RenameMode::LodSuffix, resultFlags,
                             changedOut, unchangedOut, selectedOut, skippedOut);
}

namespace {

static const char* kDefaultNamePrefix = "siren";

using Fn_AddRef         = void    (*)(void* self);
using Fn_Release        = uint64_t(*)(void* self);
using Fn_QueryInterface = ZRESULT (*)(void* self, const char* name, void** out);
using Fn_NotImplemented = ZRESULT (*)();
using Fn_Apply          = ZRESULT (*)(void* self, core::IProcParams* ctx, uint32_t* resultFlags);

struct ToolObject {
    const void* vtable;
    long refCount;
};

void Tool_AddRef(ToolObject* self) {
    self->refCount++;
}

uint64_t Tool_Release(ToolObject* self) {
    self->refCount--;
    uint64_t remaining = static_cast<uint64_t>(self->refCount);
    if (remaining == 0) {
        delete self;
    }
    return remaining;
}

ZRESULT Tool_QueryInterface(ToolObject* self, const char* name, void** out) {
    if (name != nullptr && std::strcmp(name, "core::tools::IInteractiveTool") == 0) {
        *out = self;
        Tool_AddRef(self);
        return ZR_OK;
    }
    *out = nullptr;
    return static_cast<ZRESULT>(ZR_NOT_FOUND);
}

ZRESULT Tool_NotImplemented() {
    return static_cast<ZRESULT>(ZR_NOT_IMPLEMENTED);
}

ZRESULT Tool_Apply(ToolObject* /*self*/, core::IProcParams* ctx, uint32_t* resultFlags) {
    DebugLog::Print("AutoNameTool apply() called.");
    return RunAutoRename(ctx, kDefaultNamePrefix, resultFlags, nullptr, nullptr, nullptr);
}

struct ToolVTable {
    Fn_AddRef         addRef;
    Fn_Release        release;
    Fn_QueryInterface queryInterface;
    Fn_NotImplemented reserved18;
    Fn_NotImplemented reserved20;
    Fn_NotImplemented reserved28;
    Fn_NotImplemented reserved30;
    Fn_NotImplemented reserved38;
    Fn_Apply          apply;
};

const ToolVTable kToolVTable = {
    reinterpret_cast<Fn_AddRef>(Tool_AddRef),
    reinterpret_cast<Fn_Release>(Tool_Release),
    reinterpret_cast<Fn_QueryInterface>(Tool_QueryInterface),
    Tool_NotImplemented,
    Tool_NotImplemented,
    Tool_NotImplemented,
    Tool_NotImplemented,
    Tool_NotImplemented,
    reinterpret_cast<Fn_Apply>(Tool_Apply),
};

} // namespace

ZRESULT CreateAutoNameToolInstance(void** outTool) {
    ToolObject* tool = new ToolObject();
    tool->vtable = &kToolVTable;
    tool->refCount = 1;
    *outTool = tool;
    DebugLog::Print("Created a new AutoNameTool instance.");
    return ZR_OK;
}
