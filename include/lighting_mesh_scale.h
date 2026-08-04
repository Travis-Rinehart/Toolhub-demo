#pragma once

#include "trigger_lighting.h"

// Uniform Transform Scale X/Y/Z on the current selection (Properties grid path).
LightingStepResult TriggerLightingStep4_ResetChildAndScale(float uniformScale);

// Log current selection matrices/props to AutoNameTool_transform_debug.log (no scene changes).
void TriggerLightingStep4_LogTransformSnapshot(const char* label);
