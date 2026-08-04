#include "selection_sync.h"
#include "debug_log.h"
#include <cstdio>

namespace {

using Fn_ProcGate   = int (*)(void* self, uint32_t flags);
using Fn_ProcSimple = ZRESULT (*)(void* self);

constexpr uint32_t kProcParamsToolGate = 0x1000;

} // namespace

int SyncToolSelection(core::IProcParams* ctx, char* errMsg, size_t errMsgSize) {
    if (errMsg != nullptr && errMsgSize > 0) {
        errMsg[0] = '\0';
    }

    scene::CSubsetIterator iter;
    const ZRESULT init = iter.initialize(ctx, true);
    if (init != ZR_OK) {
        if (errMsg != nullptr && errMsgSize > 0) {
            std::snprintf(errMsg, errMsgSize,
                          "Could not read selection (error %d). Select node(s) first.",
                          static_cast<int>(init));
        }
        DebugLog::Print("SyncToolSelection: initialize(true) failed (%d)",
                        static_cast<int>(init));
        return -1;
    }

    int count = 0;
    while (iter.next()) {
        ++count;
    }
    if (count == 0) {
        if (errMsg != nullptr && errMsgSize > 0) {
            std::snprintf(errMsg, errMsgSize,
                          "No nodes selected — pick node(s) in the hierarchy first.");
        }
        DebugLog::Print("SyncToolSelection: subset empty after rebuild.");
        return -1;
    }

    const int gate = vtable_call<Fn_ProcGate>(ctx, 0x68)(ctx, kProcParamsToolGate);
    if (gate != 1) {
        if (errMsg != nullptr && errMsgSize > 0) {
            std::snprintf(errMsg, errMsgSize,
                          "Scene not ready (%d selected). Click the 3D view, then retry.",
                          count);
        }
        DebugLog::Print("SyncToolSelection: IProcParams+0x68(0x1000) failed (%d), count=%d",
                        gate, count);
        return -1;
    }

    vtable_call<Fn_ProcSimple>(ctx, 0xa8)(ctx);
    DebugLog::Print("SyncToolSelection: synced %d node(s).", count);
    return count;
}
