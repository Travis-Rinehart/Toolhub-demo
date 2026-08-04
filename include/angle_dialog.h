#pragma once

#include "trigger_lighting.h"
#include <windows.h>

// Ignore our ToolHub window when scanning for ZModeler's angle dialog.
void AngleDialog_SetIgnoreWindow(HWND hwnd);

struct AngleDialogTarget {
    HWND dialog = nullptr;
    HWND edit = nullptr;
    char title[256]{};
};

// Find ZModeler rotation input: Properties > Rotation > Y, or the rotate angle dialog.
bool AngleDialog_Find(AngleDialogTarget* out);

// Write degrees into whichever rotation field is available.
LightingStepResult AngleDialog_FillDegrees(float degrees, bool clickOk = true);
