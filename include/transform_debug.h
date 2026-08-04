#pragma once

namespace scene {
class INode;
}

// Writes to AutoNameTool_transform_debug.log (and DebugLog console/file).
void TransformDebugEnsureOpen();
void TransformDebugLine(const char* eventId, const char* fmt, ...);

void TransformDebugLogNode(scene::INode* node, const char* eventId, const char* role);
void TransformDebugLogSelectionFromCtx(const char* eventId);
void TransformDebugLogPropsObject(const char* eventId, const void* props);
