#include "trigger_rename.h"
#include "crash_trace.h"
#include "diag.h"
#include "debug_log.h"
#include "ui_dispatch.h"
#include "zm_types.h"
#include <cstdio>

ZRESULT RunAutoRename(core::IProcParams* ctx, const char* prefix, uint32_t* resultFlags,
                      int* changedOut, int* unchangedOut, int* selectedOut);
ZRESULT RunAutoLodRename(core::IProcParams* ctx, uint32_t* resultFlags,
                         int* changedOut, int* unchangedOut, int* selectedOut,
                         int* skippedOut);

namespace {

struct PrefixRenameUiCtx {
    const char* prefix;
    RenameResult result{};
};

void RunPrefixRenameOnUi(void* raw) {
    auto* ui = static_cast<PrefixRenameUiCtx*>(raw);
    const char* usePrefix =
        (ui->prefix != nullptr && ui->prefix[0] != '\0') ? ui->prefix : "siren";

    DebugLog::Step("RENAME", "TriggerRename on UI thread prefix=\"%s\" tid=%lu", usePrefix,
                   GetCurrentThreadId());

    core::IProcParams* ctx = GetCurrentProcParams();
    if (ctx == nullptr) {
        std::snprintf(ui->result.message, sizeof(ui->result.message),
                      "Open a scene and select nodes first.");
        return;
    }

    int changed = 0;
    int unchanged = 0;
    int selected = 0;
    uint32_t resultFlags = 0;

    const ZRESULT zr =
        RunAutoRename(ctx, usePrefix, &resultFlags, &changed, &unchanged, &selected);
    ReleaseProcParams(ctx);

    if (zr != ZR_OK) {
        std::snprintf(ui->result.message, sizeof(ui->result.message),
                      "Rename failed (error %d). Reselect nodes in hierarchy and retry.",
                      static_cast<int>(zr));
        return;
    }

    ui->result.ok = true;
    ui->result.renamedCount = changed;

    if (changed > 0) {
        std::snprintf(ui->result.message, sizeof(ui->result.message),
                      "Renamed %d node(s) (prefix=\"%s\").", changed, usePrefix);
    } else if (unchanged > 0) {
        std::snprintf(ui->result.message, sizeof(ui->result.message),
                      "%d selected — all already match \"%s\" (no changes). "
                      "After Ctrl+V, reselect copies in the hierarchy.",
                      unchanged, usePrefix);
    } else {
        std::snprintf(ui->result.message, sizeof(ui->result.message),
                      "No nodes renamed — select node(s) in the hierarchy first.");
    }
    DebugLog::Step("RENAME", "TriggerRename exit: %s", ui->result.message);
}

struct LodRenameUiCtx {
    RenameResult result{};
};

void RunLodRenameOnUi(void* raw) {
    auto* ui = static_cast<LodRenameUiCtx*>(raw);

    DebugLog::Step("LOD-RENAME", "TriggerLodRename on UI thread tid=%lu", GetCurrentThreadId());

    core::IProcParams* ctx = GetCurrentProcParams();
    if (ctx == nullptr) {
        std::snprintf(ui->result.message, sizeof(ui->result.message),
                      "Open a scene and select nodes first.");
        return;
    }

    int changed = 0;
    int unchanged = 0;
    uint32_t resultFlags = 0;

    const ZRESULT zr =
        RunAutoLodRename(ctx, &resultFlags, &changed, &unchanged, nullptr, nullptr);
    ReleaseProcParams(ctx);

    if (zr != ZR_OK) {
        std::snprintf(ui->result.message, sizeof(ui->result.message),
                      "LOD rename failed (error %d).", static_cast<int>(zr));
        return;
    }

    ui->result.ok = true;
    ui->result.renamedCount = changed;

    if (changed > 0) {
        std::snprintf(ui->result.message, sizeof(ui->result.message),
                      "LOD renamed %d node(s) (_L0.._L4).", changed);
    } else if (unchanged > 0) {
        std::snprintf(ui->result.message, sizeof(ui->result.message),
                      "%d selected — all already have correct LOD suffix.", unchanged);
    } else {
        std::snprintf(ui->result.message, sizeof(ui->result.message),
                      "No nodes renamed — select node(s) in the hierarchy first.");
    }
    DebugLog::Step("LOD-RENAME", "TriggerLodRename exit: %s", ui->result.message);
}

} // namespace

RenameResult TriggerRename(const char* prefix) {
    RenameResult result{};
    result.ok = false;
    result.renamedCount = 0;
    std::snprintf(result.message, sizeof(result.message), "No scene context.");

    DebugLog::Step("RENAME", "TriggerRename enter prefix=\"%s\" tid=%lu",
                   (prefix != nullptr && prefix[0] != '\0') ? prefix : "siren",
                   GetCurrentThreadId());

    PrefixRenameUiCtx ui{prefix, {}};
    CrashTrace::SetStep(Diag::Step::S10);
    RunOnZModelerUiThread(RunPrefixRenameOnUi, &ui);
    CrashTrace::StepDone(Diag::Step::S10);
    return ui.result;
}

RenameResult TriggerLodRename() {
    RenameResult result{};
    result.ok = false;
    result.renamedCount = 0;
    std::snprintf(result.message, sizeof(result.message), "No scene context.");

    DebugLog::Step("LOD-RENAME", "TriggerLodRename enter tid=%lu", GetCurrentThreadId());

    LodRenameUiCtx ui{};
    CrashTrace::SetStep(Diag::Step::S11);
    RunOnZModelerUiThread(RunLodRenameOnUi, &ui);
    CrashTrace::StepDone(Diag::Step::S11);
    return ui.result;
}
