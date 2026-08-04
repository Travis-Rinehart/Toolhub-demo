#pragma once

struct PasteResult {
    bool ok;
    char message[128];
};

// Duplicates the current selection in-place (same hierarchy parent) via native CCopyTool.
PasteResult TriggerPasteSelected();
