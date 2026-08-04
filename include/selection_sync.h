#pragma once
#include "zm_types.h"

// Rebuilds CSubset from the current scene/tree selection and syncs IProcParams
// (same gate + +0xa8 path CCopyTool / lighting Step 1 use). Returns selected node
// count, or -1 on failure. Optional errMsg filled on failure.
int SyncToolSelection(core::IProcParams* ctx, char* errMsg, size_t errMsgSize);
