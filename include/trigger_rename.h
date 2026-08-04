#pragma once

struct RenameResult {
    bool ok;
    int  renamedCount;
    char message[128];
};

// Runs the full prefix rename pipeline (same as Ctrl+Shift+R).
RenameResult TriggerRename(const char* prefix);

// Renames meshes under dummy parents: {dummyName}_L0, _L1, … per dummy (dummies untouched).
RenameResult TriggerLodRename();
