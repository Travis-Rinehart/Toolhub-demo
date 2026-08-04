#include "panels/auto_lod_name_panel.h"
#include "tool_hub.h"
#include "trigger_rename.h"
#include "debug_log.h"
#include <windows.h>

namespace {

constexpr int kLodRenameBtnId = 1200;

void RunLodPanelRename() {
    RenameResult rr = TriggerLodRename();
    ToolHubSetStatus(rr.message);
    DebugLog::Print("Auto LOD Name panel: %s", rr.message);
}

void CreateAutoLodNamePanel(const ToolHubContext& ctx, HWND /*groupBox*/, void* /*statePtr*/) {
    const int outerMargin = 10;
    const int innerMargin = 12;
    const int rowH = 22;
    const int btnW = 160;
    const int x = outerMargin + innerMargin;
    const int y = ctx.panelTopY + 20;
    HWND parent = ctx.hubWindow;

    CreateWindowExA(
        0, "BUTTON", "LOD Rename (meshes under dummies)",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        x, y, btnW, rowH + 4,
        parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLodRenameBtnId)),
        ctx.instance, nullptr);
}

bool OnAutoLodNameCommand(const ToolHubContext& /*ctx*/, WPARAM wParam, LPARAM /*lParam*/,
                          void* /*statePtr*/) {
    if (LOWORD(wParam) != kLodRenameBtnId || HIWORD(wParam) != BN_CLICKED) {
        return false;
    }
    RunLodPanelRename();
    return true;
}

} // namespace

ToolHubPanel MakeAutoLodNamePanel() {
    ToolHubPanel panel{};
    panel.id = "auto_lod_name";
    panel.title = "Auto LOD Name";
    panel.height = 56;
    panel.Create = CreateAutoLodNamePanel;
    panel.OnCommand = OnAutoLodNameCommand;
    panel.OnHotkey = nullptr;
    panel.state = nullptr;
    return panel;
}
