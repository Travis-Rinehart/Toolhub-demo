#include "panels/auto_name_panel.h"
#include "tool_hub.h"
#include "trigger_rename.h"
#include "debug_log.h"
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace {

constexpr int kPrefixLabelId = 1100;
constexpr int kPrefixEditId  = 1101;
constexpr int kRenameBtnId   = 1102;

struct AutoNamePanelState {
    HWND prefixEdit = nullptr;
};

void ReadPrefix(HWND edit, char* out, size_t outSize) {
    if (outSize > 0) {
        out[0] = '\0';
    }
    if (edit == nullptr || outSize == 0) {
        return;
    }
    GetWindowTextA(edit, out, static_cast<int>(outSize));
    if (out[0] == '\0') {
        std::snprintf(out, outSize, "%s", "siren");
    }
}

void RunPanelRename(AutoNamePanelState* state) {
    char prefix[64];
    ReadPrefix(state->prefixEdit, prefix, sizeof(prefix));

    RenameResult rr = TriggerRename(prefix);
    ToolHubSetStatus(rr.message);
    DebugLog::Print("AutoName panel: %s", rr.message);
}

void CreateAutoNamePanel(const ToolHubContext& ctx, HWND /*groupBox*/, void* statePtr) {
    auto* state = static_cast<AutoNamePanelState*>(statePtr);

    const int outerMargin = 10;
    const int innerMargin = 12;
    const int rowH = 22;
    const int labelW = 48;
    const int btnW = 140;
    const int x = outerMargin + innerMargin;
    int y = ctx.panelTopY + 20;
    HWND parent = ctx.hubWindow;

    CreateWindowExA(
        0, "STATIC", "Prefix:",
        WS_CHILD | WS_VISIBLE,
        x, y + 2, labelW, rowH,
        parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPrefixLabelId)),
        ctx.instance, nullptr);

    state->prefixEdit = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "siren",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        x + labelW + 4, y, ctx.contentWidth - labelW - 4 - innerMargin * 2, rowH,
        parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPrefixEditId)),
        ctx.instance, nullptr);

    y += rowH + 10;

    CreateWindowExA(
        0, "BUTTON", "Rename Selected",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        x, y, btnW, rowH + 4,
        parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kRenameBtnId)),
        ctx.instance, nullptr);
}

bool OnAutoNameCommand(const ToolHubContext& /*ctx*/, WPARAM wParam, LPARAM /*lParam*/,
                       void* statePtr) {
    if (LOWORD(wParam) != kRenameBtnId || HIWORD(wParam) != BN_CLICKED) {
        return false;
    }
    RunPanelRename(static_cast<AutoNamePanelState*>(statePtr));
    return true;
}

bool OnAutoNameHotkey(const ToolHubContext& /*ctx*/, void* statePtr) {
    RunPanelRename(static_cast<AutoNamePanelState*>(statePtr));
    return true;
}

} // namespace

ToolHubPanel MakeAutoNamePanel() {
    static AutoNamePanelState state;

    ToolHubPanel panel{};
    panel.id = "auto_name";
    panel.title = "Auto Name";
    panel.height = 88;
    panel.Create = CreateAutoNamePanel;
    panel.OnCommand = OnAutoNameCommand;
    panel.OnHotkey = OnAutoNameHotkey;
    panel.state = &state;
    return panel;
}
