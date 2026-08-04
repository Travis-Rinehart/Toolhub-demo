#pragma once

#include <windows.h>

// Polls selection transforms + watches for ZModeler "Angle" dialogs while you
// rotate manually. Writes a dedicated trace log next to the .zmp plugin.
void RotationDebugMonitor_SetIgnoreHubWindow(HWND hubWindow);
void RotationDebugMonitor_Start(HWND hubWindow);
void RotationDebugMonitor_Stop(HWND hubWindow);
bool RotationDebugMonitor_IsRunning();

// Called from ToolHub WM_TIMER (do not call from other threads).
void RotationDebugMonitor_OnTimer();

// Immediate snapshot to the trace log (works even when monitor is stopped).
void RotationDebugMonitor_SnapshotNow(const char* label);
