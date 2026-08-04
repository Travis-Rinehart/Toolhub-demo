#include "trigger_paste.h"
#include "debug_log.h"
#include "diag.h"
#include "selection_sync.h"
#include "zm_types.h"
#include <cstdio>

namespace {

using Fn_Apply   = ZRESULT (*)(void* self, core::IProcParams* ctx, uint32_t* resultFlags);
using Fn_Release = uint64_t (*)(void* self);

constexpr const char* kCopyToolClass = "core::tools::CCopyTool";
constexpr const char* kCopyToolIface = "core::tools::IInteractiveTool";

} // namespace

PasteResult TriggerPasteSelected() {
    Diag::Scope scope(Diag::Action::Paste);
    Diag::SetStep(Diag::Step::S60);
    PasteResult result{};
    result.ok = false;
    std::snprintf(result.message, sizeof(result.message), "No scene context.");

    core::IProcParams* ctx = GetCurrentProcParams();
    if (ctx == nullptr) {
        DebugLog::Print("TriggerPasteSelected: no IProcParams (open/focus a scene first).");
        std::snprintf(result.message, sizeof(result.message),
                      "Open a scene and select nodes first.");
        return result;
    }

    void* copyTool = nullptr;
    ZRESULT created = createSharedClass(kCopyToolClass, kCopyToolIface, &copyTool, nullptr);
    if (created != ZR_OK || copyTool == nullptr) {
        DebugLog::Print("TriggerPasteSelected: createSharedClass(CCopyTool) failed (%d).",
                        static_cast<int>(created));
        ReleaseProcParams(ctx);
        std::snprintf(result.message, sizeof(result.message),
                      "Could not run paste (error %d).", static_cast<int>(created));
        return result;
    }

    uint32_t resultFlags = 0;
    Diag::SetStep(Diag::Step::S61);
    const ZRESULT applied = vtable_call<Fn_Apply>(copyTool, 0x40)(copyTool, ctx, &resultFlags);
    Diag::StepDone();
    vtable_call<Fn_Release>(copyTool, 0x08)(copyTool);

    if (applied == ZR_OK) {
        char syncErr[128];
        const int selected = SyncToolSelection(ctx, syncErr, sizeof(syncErr));
        if (selected >= 0) {
            DebugLog::Print("TriggerPasteSelected: synced selection (%d node(s)) after paste.",
                            selected);
        } else {
            DebugLog::Print("TriggerPasteSelected: paste ok but selection sync failed: %s",
                            syncErr);
        }

        core::events::sceneOveralChanges(true, true);
        result.ok = true;
        std::snprintf(result.message, sizeof(result.message),
                      "Paste finished — %d duplicate(s) added. Reselect in hierarchy to rename.",
                      selected >= 0 ? selected : 0);
        DebugLog::Print("TriggerPasteSelected: %s (resultFlags=0x%x)", result.message, resultFlags);
    } else {
        std::snprintf(result.message, sizeof(result.message),
                      "Paste failed (error %d).", static_cast<int>(applied));
        DebugLog::Print("TriggerPasteSelected: %s", result.message);
    }

    ReleaseProcParams(ctx);
    return result;
}
