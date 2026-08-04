#include "panels/naming_panel.h"
#include "hub_theme.h"
#include "tool_hub.h"
#include "trigger_rename.h"
#include "debug_log.h"
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace {

constexpr int kPrefixLabelId  = 1100;
constexpr int kPrefixEditId   = 1101;
constexpr int kRenameBtnId    = 1102;
constexpr int kKeybindHintId  = 1103;

struct NamingPanelState {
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

void RunPrefixRename(NamingPanelState* state) {
    char prefix[64];
    ReadPrefix(state->prefixEdit, prefix, sizeof(prefix));

    RenameResult rr = TriggerRename(prefix);
    ToolHubSetStatus(rr.message);
    DebugLog::Print("Naming panel prefix: %s", rr.message);
}

void CreateNamingPanel(const ToolHubContext& ctx, HWND /*groupBox*/, void* statePtr) {
    auto* state = static_cast<NamingPanelState*>(statePtr);
    const int x = HubLayout::kSidePad;
    const int w = ctx.contentWidth;
    int y = ctx.panelTopY;

    HubTheme::CreateSectionLabel(ctx.hubWindow, ctx.instance, x, y, w, "Auto rename");
    y += 26;

    HubTheme::ApplyFont(
        CreateWindowExA(0, "STATIC", "Prefix:", WS_CHILD | WS_VISIBLE, x, y + 4, 52, HubLayout::kRowH,
                        ctx.hubWindow, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPrefixLabelId)),
                        ctx.instance, nullptr),
        HubTheme::BodyFont());

    state->prefixEdit = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "siren",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        x + 56, y, w - 56, HubLayout::kRowH, ctx.hubWindow,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPrefixEditId)), ctx.instance, nullptr);
    HubTheme::ApplyFont(state->prefixEdit, HubTheme::BodyFont());
    HubTheme::UsePlainControlStyle(state->prefixEdit);

    y += HubLayout::kRowH + 8;

    HubTheme::CreatePrimaryButton(ctx.hubWindow, ctx.instance, kRenameBtnId, x, y, w,
                                  HubLayout::kBtnH, "Rename Selected");

    y += HubLayout::kBtnH + 6;

    HWND keybindHint = CreateWindowExA(
        0, "STATIC", "Ctrl+Shift+R keybind for auto renaming", WS_CHILD | WS_VISIBLE,
        x, y, w, 18, ctx.hubWindow, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kKeybindHintId)),
        ctx.instance, nullptr);
    HubTheme::ApplyFont(keybindHint, HubTheme::SmallFont());
}

bool OnNamingCommand(const ToolHubContext& /*ctx*/, WPARAM wParam, LPARAM /*lParam*/,
                     void* statePtr) {
    if (HIWORD(wParam) != BN_CLICKED) {
        return false;
    }

    const int id = LOWORD(wParam);
    if (id == kRenameBtnId) {
        RunPrefixRename(static_cast<NamingPanelState*>(statePtr));
        return true;
    }
    return false;
}

bool OnNamingHotkey(const ToolHubContext& /*ctx*/, void* statePtr) {
    RunPrefixRename(static_cast<NamingPanelState*>(statePtr));
    return true;
}

} // namespace

ToolHubPanel MakeNamingPanel() {
    static NamingPanelState state;

    ToolHubPanel panel{};
    panel.id = "naming";
    panel.title = "Auto rename";
    panel.height = 26 + HubLayout::kRowH + 8 + HubLayout::kBtnH + 6 + 18 + 8;
    panel.Create = CreateNamingPanel;
    panel.OnCommand = OnNamingCommand;
    panel.OnHotkey = OnNamingHotkey;
    panel.state = &state;
    return panel;
}
