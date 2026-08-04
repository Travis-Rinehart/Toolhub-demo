#pragma once

#include <cstdint>

#include "trigger_lighting.h"

// Rotate selected dummies on local Y via native Properties transform commit.
// Sets absolute Rotation Y (degrees) on selection. When carcolsPath is set, writes the
// preset flashiness delta to each selected dummy's siren (parsed from name, e.g. siren1).
LightingStepResult TriggerLightingStep3_SetDummyAngle(float dummyAngleDegrees,
                                                      const char* carcolsPath);

LightingStepResult TriggerLightingStep3_RotateDummiesDelta(float deltaDegrees,
                                                           const char* carcolsPath);

// Dawnstar preset table only — returns true when degrees matches a preset row.
bool LightingTryPresetDeltaForDegrees(float degrees, float* outDeltaRadians);

// Writes <color value="..."/> in carcols for each selected siren (dummy or mesh under dummy).
LightingStepResult TriggerLightingSetSirenColor(const char* carcolsPath, uint32_t colorArgb,
                                                const char* colorLabel);
