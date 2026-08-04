#include "panels/paste_panel.h"
#include "tool_hub.h"
#include "trigger_paste.h"
#include "debug_log.h"
#include <windows.h>

namespace {

constexpr int kPasteBtnId = 1300;

void RunPastePanelAction() {
    PasteResult rr = TriggerPasteSelected();
    ToolHubSetStatus(rr.message);
    DebugLog::Print("Paste panel: %s", rr.message);
}

void CreatePastePanel(const ToolHubContext& ctx, HWND /*groupBox*/, void* /*statePtr*/) {
    const int outerMargin = 10;
    const int innerMargin = 12;
    const int rowH = 22;
    const int btnW = 140;
    const int x = outerMargin + innerMargin;
    const int y = ctx.panelTopY + 20;
    HWND parent = ctx.hubWindow;

    CreateWindowExA(
        0, "BUTTON", "Paste Selected",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        x, y, btnW, rowH + 4,
        parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPasteBtnId)),
        ctx.instance, nullptr);
}

bool OnPasteCommand(const ToolHubContext& /*ctx*/, WPARAM wParam, LPARAM /*lParam*/,
                    void* /*statePtr*/) {
    if (LOWORD(wParam) != kPasteBtnId || HIWORD(wParam) != BN_CLICKED) {
        return false;
    }
    RunPastePanelAction();
    return true;
}

} // namespace

ToolHubPanel MakePastePanel() {
    ToolHubPanel panel{};
    panel.id = "paste";
    panel.title = "Paste";
    panel.height = 56;
    panel.Create = CreatePastePanel;
    panel.OnCommand = OnPasteCommand;
    panel.OnHotkey = nullptr;
    panel.state = nullptr;
    return panel;
}
