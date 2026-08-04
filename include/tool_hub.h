#pragma once

#include <windows.h>

// ---------------------------------------------------------------------------
// ZMod Tool Hub — one floating Win32 window shared by all automation tools
// in this plugin DLL. Each tool registers a "panel" (group box + controls).
// Add new tools by implementing a panel and calling RegisterAllToolHubPanels().
// ---------------------------------------------------------------------------

struct ToolHubContext {
    HWND      hubWindow;
    HINSTANCE instance;
    int       contentWidth;  // client width inside margins
    int       panelTopY;     // client Y where this panel's group box starts
};

struct ToolHubPanel {
    const char* id;
    const char* title;
    int         height; // group box height in pixels

    // Create controls (parent interactive HWNDs to ctx.hubWindow, not groupBox).
    void (*Create)(const ToolHubContext& ctx, HWND groupBox, void* state);

    // Return true if WM_COMMAND was handled.
    bool (*OnCommand)(const ToolHubContext& ctx, WPARAM wParam, LPARAM lParam, void* state);

    // Return true if WM_TIMER was handled.
    bool (*OnTimer)(const ToolHubContext& ctx, void* state);

    // Return true if the global hotkey action was handled by this panel.
    bool (*OnHotkey)(const ToolHubContext& ctx, void* state);

    void* state; // panel-owned state blob (hub zeroes and stores per-panel)
};

void ToolHubRegisterPanel(const ToolHubPanel& panel);
void ToolHubSetStatus(const char* message);

// Updates a registered panel's height and moves hub chrome (hotkeys/status) below panels.
void ToolHubSetPanelHeight(const char* panelId, int newHeight);

// Convert unscrolled content Y to current client Y (accounts for vertical scroll).
int ToolHubContentToClientY(int contentY);

// Registers built-in panels then starts the hub window + message loop thread.
void StartToolHub(HINSTANCE instance);
