#include "lighting_axes_reset.h"
#include "debug_log.h"
#include "transform_debug.h"
#include "zm_types.h"
#include <cstdio>

namespace {

using QI = ZRESULT (*)(void* self, const char* name, void** out);
using Fn_Release = uint64_t (*)(void* self);

void ReleaseObj(void* obj) {
    if (obj != nullptr) {
        vtable_call<Fn_Release>(obj, 0x08)(obj);
    }
}

bool QueryTransformable(scene::INode* node, void** outTransformable) {
    if (outTransformable != nullptr) {
        *outTransformable = nullptr;
    }
    if (node == nullptr) {
        return false;
    }
    return vtable_call<QI>(node, 0x10)(node, "scene::ITransformable", outTransformable) == ZR_OK &&
           outTransformable != nullptr && *outTransformable != nullptr;
}

// CDisplayAxesTools::apply mode 2, +0x170 bit 0 (rotation pass) @ DisplayTools.zmp 180003310.
// Native runs this as a separate apply() call before the translation pass.
bool ComputeResetToParentRotationChange(scene::INode* child, scene::INode* parent,
                                        const ZMatrix& oldLocal, ZMatrix& rotChangeOut) {
    ZMatrix parentWorld{};
    ZMatrix parentRotOnly{};
    scene::getNodeToWorldTransform(parent, parentWorld);
    parentRotOnly = parentWorld;
    parentRotOnly.noTranslation();

    ZMatrix invLocal = oldLocal;
    invLocal.invert();

    ZPoint3D localTranslation{};
    oldLocal.getTranslation(localTranslation);

    ZMatrix transPos{};
    transPos.setTranslation(localTranslation);

    ZMatrix worldToNode{};
    scene::getWorldToNodeTransform(child, worldToNode);

    ZMatrix wtnLocal = worldToNode * oldLocal;
    wtnLocal.noTranslation();

    // Decompile: parentRotOnly * wtnLocalNoTrans, then * invLocal (full, not noTranslation),
    // then * transPos.
    ZMatrix rotChange = parentRotOnly * wtnLocal;
    rotChange = invLocal * rotChange;
    rotChange = rotChange * transPos;

    rotChangeOut = rotChange;
    return true;
}

// CDisplayAxesTools::apply mode 2, +0x170 bit 1 (translation pass) @ DisplayTools.zmp 180003310.
// Native re-reads the node matrix after the rotation pass, then runs this pass.
bool ComputeResetToParentTranslationChange(scene::INode* child, scene::INode* parent,
                                           const ZMatrix& currentLocal, ZMatrix& transChangeOut) {
    ZMatrix parentWorld{};
    scene::getNodeToWorldTransform(parent, parentWorld);

    ZPoint3D parentTranslation{};
    parentWorld.getTranslation(parentTranslation);

    ZPoint3D currentTranslation{};
    currentLocal.getTranslation(currentTranslation);

    ZMatrix worldToNode{};
    scene::getWorldToNodeTransform(child, worldToNode);

    ZMatrix wtnCurrent = worldToNode * currentLocal;
    ZPoint3D combinedTranslation = parentTranslation * wtnCurrent;
    combinedTranslation += currentTranslation;

    ZMatrix transChange{};
    transChange.setTranslation(combinedTranslation);
    transChangeOut = transChange;
    return true;
}

// Two-pass Reset to Parent: rotation change then translation change on the post-rotation matrix.
bool ComputeResetToParentMatrix(scene::INode* child, scene::INode* parent, const ZMatrix& oldLocal,
                                ZMatrix& newLocalOut) {
    ZMatrix rotChange{};
    if (!ComputeResetToParentRotationChange(child, parent, oldLocal, rotChange)) {
        return false;
    }

    const ZMatrix afterRotation = oldLocal * rotChange;

    ZMatrix transChange{};
    if (!ComputeResetToParentTranslationChange(child, parent, afterRotation, transChange)) {
        return false;
    }

    newLocalOut = afterRotation * transChange;
    return true;
}

} // namespace

bool ApplyResetAxesToParentDirect(core::IProcParams* ctx, scene::INode* child, scene::INode* parent,
                                  const char* childLabel, const char* parentLabel) {
    if (ctx == nullptr || child == nullptr || parent == nullptr) {
        return false;
    }

    void* transformable = nullptr;
    if (!QueryTransformable(child, &transformable)) {
        DebugLog::Print("AxesReset: child \"%s\" is not transformable.", childLabel);
        return false;
    }

    ZMatrix oldLocal{};
    if (scene::getITransformableMatrix(reinterpret_cast<ZUnknown*>(child), oldLocal) != ZR_OK) {
        ReleaseObj(transformable);
        DebugLog::Print("AxesReset: could not read local matrix for \"%s\".", childLabel);
        return false;
    }

    ZMatrix newLocal{};
    if (!ComputeResetToParentMatrix(child, parent, oldLocal, newLocal)) {
        ReleaseObj(transformable);
        DebugLog::Print("AxesReset: matrix math failed for \"%s\".", childLabel);
        return false;
    }

    core::undo::undoTransformOperation("Node Transform", ctx,
                                       reinterpret_cast<scene::ITransformable*>(transformable));

    const ZRESULT setResult =
        scene::setITransformableMatrix(reinterpret_cast<ZUnknown*>(child), newLocal);
    ReleaseObj(transformable);

    if (setResult != ZR_OK) {
        DebugLog::Print("AxesReset: setITransformableMatrix failed for \"%s\" (%d).", childLabel,
                        static_cast<int>(setResult));
        return false;
    }

    TransformDebugLine("AXES-MATRIX", "child=\"%s\" parent=\"%s\" ok (two-pass reset to parent)",
                       childLabel, parentLabel);
    DebugLog::Print("AxesReset: child=\"%s\" parent=\"%s\" ok (two-pass reset to parent).",
                    childLabel, parentLabel);
    (void)ctx;
    return true;
}
