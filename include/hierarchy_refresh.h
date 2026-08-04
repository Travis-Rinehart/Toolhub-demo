#pragma once

#include "zm_types.h"
#include <vector>

struct RenamedNodeEntry {
    scene::INode* node;
    char          newName[64];
};

// Commit cached hierarchy row labels via ITreeControl+0xE0 after setINamedTitle.
// ctx is unused (kept for call-site compatibility).
void RefreshNodesBrowserUi(core::IProcParams* ctx, const std::vector<RenamedNodeEntry>& renamed);
