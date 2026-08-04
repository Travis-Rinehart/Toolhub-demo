#pragma once

#include "trigger_lighting.h"
#include "zm_types.h"

// Reset one mesh node's local axes to match its parent using exported matrix APIs
// (CDisplayAxesTools mode 2 math, without subset narrowing or the axes tool).
bool ApplyResetAxesToParentDirect(core::IProcParams* ctx, scene::INode* child, scene::INode* parent,
                                  const char* childLabel, const char* parentLabel);
