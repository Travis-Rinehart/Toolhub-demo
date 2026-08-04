#pragma once

struct LightingStepResult {
    bool ok;
    char message[160];
};

// Step 1 — Reset local axes: world, then center to object (CDisplayAxesTools modes 3 → 1).
LightingStepResult TriggerLightingStep1_ResetAxes();

// Step 2 — Parent by matching name, then convert each parent mesh to dummy.
LightingStepResult TriggerLightingStep2_ParentMeshUnderMesh();
