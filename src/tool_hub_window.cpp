// tool_hub_window.cpp
//
// Floating ToolHub — one Win32 window for every automation tool in this DLL.
// Tools register panels (see tool_hub.h); the hub stacks them vertically.
// Runs on its own thread with a message loop.

#include "tool_hub.h"
#include "hub_theme.h"
#include "panels/register_panels.h"
#include "rotation_debug_monitor.h"
#include "angle_dialog.h"
#include "trigger_paste.h"
#include "crash_trace.h"
#include "diag.h"
#include "debug_log.h"
#include <cstring>
#include <vector>
#include <windows.h>

namespace {

constexpr char kWindowClass[] = "ZModToolHub";

constexpr int kHotkeyId       = 0xA17E;
constexpr int kToggleHotkeyId = 0xA17F;
constexpr int kPasteHotkeyId  = 0xA180;

constexpr UINT kHotkeyMods      = MOD_CONTROL | MOD_SHIFT;
constexpr UINT kHotkeyVk        = 'R';
constexpr UINT kToggleHotkeyVk  = 'X';
constexpr UINT kPasteHotkeyMods = MOD_CONTROL | MOD_SHIFT;
constexpr UINT kPasteHotkeyVk   = 'V';

constexpr int kStatusControlId  = 1;
constexpr int kHotkeyLine1Id    = 102;
constexpr int kHotkeyLine2Id    = 103;
constexpr int kDarkThemeChkId   = 100;
constexpr int kHeaderTitleId    = 101;

struct PanelInstance {
    ToolHubPanel panel;
};

HWND      g_hubWindow = nullptr;
HWND      g_statusStatic = nullptr;
HWND      g_hotkeyLine1 = nullptr;
HWND      g_hotkeyLine2 = nullptr;
HINSTANCE g_instance = nullptr;
std::vector<PanelInstance> g_panelInstances;
int       g_scrollY = 0;
int       g_contentHeight = 0;

int ContentWidth() {
    return HubLayout::kHubWidth - HubLayout::kSidePad * 2;
}

int ComputeHubHeight() {
    int height = HubLayout::kMargin;
    height += HubLayout::kHeaderH;
    height += HubLayout::kSectionGap;

    for (const PanelInstance& inst : g_panelInstances) {
        height += inst.panel.height + HubLayout::kSectionGap;
    }

    height += HubLayout::kHotkeyListH;
    height += HubLayout::kFooterH;
    height += HubLayout::kStatusH + HubLayout::kMargin;
    return height;
}

void UpdateScrollBar(HWND hwnd);

void RunPasteAction() {
    PasteResult rr = TriggerPasteSelected();
    ToolHubSetStatus(rr.message);
    DebugLog::Print("ToolHub paste: %s", rr.message);
}

void CreateHeader(HWND hubWindow) {
    const int x = HubLayout::kSidePad;
    const int w = ContentWidth();

    HWND title = CreateWindowExA(
        0, "STATIC", "ToolHub", WS_CHILD | WS_VISIBLE | SS_LEFT,
        x, 14, w - 120, 28, hubWindow,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kHeaderTitleId)), g_instance, nullptr);
    HubTheme::ApplyFont(title, HubTheme::TitleFont());

    const int chkW = 110;
    HWND themeChk = CreateWindowExA(
        0, "BUTTON", "Dark theme", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        HubLayout::kHubWidth - HubLayout::kMargin - chkW, 16, chkW, 22, hubWindow,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kDarkThemeChkId)), g_instance, nullptr);
    HubTheme::ApplyFont(themeChk, HubTheme::SmallFont());
    HubTheme::UsePlainControlStyle(themeChk);
    SendMessageA(themeChk, BM_SETCHECK, HubTheme::IsDark() ? BST_CHECKED : BST_UNCHECKED, 0);
}

void CreateHotkeyList(HWND hubWindow, int y) {
    const int x = HubLayout::kSidePad;
    const int w = ContentWidth();
    const int lineH = 18;

    HWND line1 = CreateWindowExA(
        0, "STATIC", "- Ctrl+Shift+X: Minimize and open the program", WS_CHILD | WS_VISIBLE,
        x, y, w, lineH, hubWindow, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kHotkeyLine1Id)),
        g_instance, nullptr);
    HubTheme::ApplyFont(line1, HubTheme::SmallFont());
    g_hotkeyLine1 = line1;

    HWND line2 = CreateWindowExA(
        0, "STATIC", "- Ctrl+Shift+V: Have items selected (red) before using paste",
        WS_CHILD | WS_VISIBLE, x, y + lineH + 4, w, lineH, hubWindow,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kHotkeyLine2Id)), g_instance, nullptr);
    HubTheme::ApplyFont(line2, HubTheme::SmallFont());
    g_hotkeyLine2 = line2;
}

void CreatePanelLayout(HWND hubWindow) {
    ToolHubContext ctx{};
    ctx.hubWindow = hubWindow;
    ctx.instance = g_instance;
    ctx.contentWidth = ContentWidth();

    int y = HubLayout::kHeaderH + HubLayout::kSectionGap;
    for (PanelInstance& inst : g_panelInstances) {
        ctx.panelTopY = y;
        if (inst.panel.Create != nullptr) {
            inst.panel.Create(ctx, nullptr, inst.panel.state);
        }
        y += inst.panel.height + HubLayout::kSectionGap;
    }

    CreateHotkeyList(hubWindow, y);
    y += HubLayout::kHotkeyListH;

    y += HubLayout::kFooterH;

    g_statusStatic = CreateWindowExA(
        0, "STATIC", "Ready", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
        HubLayout::kSidePad, y, ContentWidth(), HubLayout::kStatusH, hubWindow,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kStatusControlId)), g_instance, nullptr);
    HubTheme::ApplyFont(g_statusStatic, HubTheme::SmallFont());
}

void SetHubTopMost(HWND hwnd, bool topMost) {
    if (hwnd == nullptr || !IsWindow(hwnd)) {
        return;
    }
    SetWindowPos(hwnd, topMost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

bool IsHubMinimizedOrHidden(HWND hwnd) {
    if (hwnd == nullptr || !IsWindow(hwnd)) {
        return true;
    }
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
        return true;
    }
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (GetWindowPlacement(hwnd, &wp) && wp.showCmd == SW_SHOWMINIMIZED) {
        return true;
    }
    return false;
}

bool IsHubForeground(HWND hwnd) {
    HWND fg = GetForegroundWindow();
    if (fg == nullptr || hwnd == nullptr) {
        return false;
    }
    if (fg == hwnd) {
        return true;
    }
    return GetAncestor(fg, GA_ROOT) == hwnd;
}

void RaiseHubWindow(HWND hwnd, bool takeFocus) {
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
    }

    // Pin above ZModeler while restoring/bringing forward.
    SetHubTopMost(hwnd, true);
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);

    if (takeFocus) {
        SetForegroundWindow(hwnd);
    }
}

void ToggleHubVisibility(HWND hwnd) {
    // Behind ZModeler still counts as "visible", so only minimize when the hub
    // is already the foreground window. Otherwise restore / bring to front.
    if (IsHubMinimizedOrHidden(hwnd) || !IsHubForeground(hwnd)) {
        const bool wasMinimized = IsHubMinimizedOrHidden(hwnd);
        RaiseHubWindow(hwnd, true);
        ToolHubSetStatus(wasMinimized ? "Hub restored." : "Hub brought to front.");
    } else {
        ShowWindow(hwnd, SW_MINIMIZE);
        ToolHubSetStatus("Hub minimized.");
    }
}

bool DispatchCommand(WPARAM wParam, LPARAM lParam) {
    const int id = LOWORD(wParam);
    const int code = HIWORD(wParam);

    if (id == kDarkThemeChkId && code == BN_CLICKED) {
        HubTheme::ToggleDark(g_hubWindow);
        const bool dark = HubTheme::IsDark();
        HWND chk = GetDlgItem(g_hubWindow, kDarkThemeChkId);
        if (chk != nullptr) {
            SendMessageA(chk, BM_SETCHECK, dark ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        return true;
    }

    ToolHubContext ctx{};
    ctx.hubWindow = g_hubWindow;
    ctx.instance = g_instance;
    ctx.contentWidth = ContentWidth();

    for (PanelInstance& inst : g_panelInstances) {
        if (inst.panel.OnCommand != nullptr &&
            inst.panel.OnCommand(ctx, wParam, lParam, inst.panel.state)) {
            return true;
        }
    }
    return false;
}

void DispatchHotkey() {
    ToolHubContext ctx{};
    ctx.hubWindow = g_hubWindow;
    ctx.instance = g_instance;
    ctx.contentWidth = ContentWidth();

    for (PanelInstance& inst : g_panelInstances) {
        if (inst.panel.OnHotkey != nullptr && inst.panel.OnHotkey(ctx, inst.panel.state)) {
            return;
        }
    }
}

void UpdateScrollBar(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int pageH = rc.bottom - rc.top;
    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask  = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin   = 0;
    si.nMax   = g_contentHeight - 1;
    si.nPage  = static_cast<UINT>(pageH);
    si.nPos   = g_scrollY;
    SetScrollInfo(hwnd, SB_VERT, &si, TRUE);
}

void DoScroll(HWND hwnd, int newY) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int pageH = rc.bottom - rc.top;
    const int maxY  = g_contentHeight - pageH;
    if (newY < 0)    newY = 0;
    if (newY > maxY) newY = (maxY > 0 ? maxY : 0);
    const int delta = g_scrollY - newY;
    if (delta == 0) return;
    g_scrollY = newY;
    ScrollWindowEx(hwnd, 0, delta, nullptr, nullptr, nullptr, nullptr,
                   SW_INVALIDATE | SW_ERASE | SW_SCROLLCHILDREN);
    UpdateScrollBar(hwnd);
    UpdateWindow(hwnd);
}

LRESULT CALLBACK HubWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        g_hubWindow = hwnd;
        CreateHeader(hwnd);
        CreatePanelLayout(hwnd);
        HubTheme::ApplyDarkModeTitleBar(hwnd);
        DebugLog::Step("UI-02", "ToolHub window created (%d panel(s))",
                       static_cast<int>(g_panelInstances.size()));
        return 0;

    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(reinterpret_cast<HDC>(wParam), &rc, HubTheme::BgBrush());
        return 1;
    }

    case WM_CTLCOLORSTATIC:
        return HubTheme::HandleCtlColor(reinterpret_cast<HDC>(wParam),
                                        reinterpret_cast<HWND>(lParam), CTLCOLOR_STATIC);

    case WM_CTLCOLOREDIT:
        return HubTheme::HandleCtlColor(reinterpret_cast<HDC>(wParam),
                                        reinterpret_cast<HWND>(lParam), CTLCOLOR_EDIT);

    case WM_CTLCOLORBTN:
        return HubTheme::HandleCtlColor(reinterpret_cast<HDC>(wParam),
                                        reinterpret_cast<HWND>(lParam), CTLCOLOR_BTN);

    case WM_CTLCOLORDLG:
        return HubTheme::HandleCtlColor(reinterpret_cast<HDC>(wParam),
                                        reinterpret_cast<HWND>(lParam), CTLCOLOR_DLG);

    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT* item = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        if (item != nullptr && item->CtlType == ODT_BUTTON) {
            HubTheme::PaintDrawItemButton(*item);
            return TRUE;
        }
        break;
    }

    case WM_COMMAND:
        if (DispatchCommand(wParam, lParam)) {
            return 0;
        }
        break;

    case WM_ACTIVATE:
        return 0;

    case WM_ACTIVATEAPP:
        // Stay above ZModeler while working; drop always-on-top when alt-tabbing away
        // so ToolHub does not cover games, browsers, File Explorer, etc.
        SetHubTopMost(hwnd, wParam != FALSE);
        DebugLog::Step("UI-TOP", "WM_ACTIVATEAPP active=%d -> topmost=%d",
                       static_cast<int>(wParam != FALSE), static_cast<int>(wParam != FALSE));
        return 0;

    case WM_HOTKEY:
        if (wParam == kHotkeyId) {
            DebugLog::Step("UI-HK", "hotkey fired (ToolHub) tid=%lu", GetCurrentThreadId());
            CrashTrace::SetStep(Diag::Step::S07);
            DispatchHotkey();
            CrashTrace::StepDone(Diag::Step::S07);
            return 0;
        }
        if (wParam == kPasteHotkeyId) {
            DebugLog::Step("UI-HK", "Ctrl+Shift+V — paste selected (CCopyTool duplicate)");
            RunPasteAction();
            return 0;
        }
        if (wParam == kToggleHotkeyId) {
            DebugLog::Step("UI-TOG", "Ctrl+Shift+X — minimize/restore ToolHub");
            ToggleHubVisibility(hwnd);
            return 0;
        }
        break;

    case WM_TIMER:
        if (RotationDebugMonitor_IsRunning()) {
            RotationDebugMonitor_OnTimer();
            return 0;
        }
        break;

    case WM_SIZE:
        UpdateScrollBar(hwnd);
        return 0;

    case WM_VSCROLL: {
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask  = SIF_ALL;
        GetScrollInfo(hwnd, SB_VERT, &si);
        int newY = g_scrollY;
        switch (LOWORD(wParam)) {
            case SB_LINEUP:     newY -= 20; break;
            case SB_LINEDOWN:   newY += 20; break;
            case SB_PAGEUP:     newY -= static_cast<int>(si.nPage); break;
            case SB_PAGEDOWN:   newY += static_cast<int>(si.nPage); break;
            case SB_THUMBTRACK: newY  = HIWORD(wParam); break;
            case SB_TOP:        newY  = 0; break;
            case SB_BOTTOM:     newY  = g_contentHeight; break;
        }
        DoScroll(hwnd, newY);
        return 0;
    }

    case WM_MOUSEWHEEL: {
        const int lines = 3;
        const int step  = 20 * lines;
        const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        DoScroll(hwnd, g_scrollY + (delta > 0 ? -step : step));
        return 0;
    }

    case WM_CLOSE:
        ShowWindow(hwnd, SW_MINIMIZE);
        return 0;

    case WM_DESTROY:
        RotationDebugMonitor_Stop(hwnd);
        UnregisterHotKey(hwnd, kHotkeyId);
        UnregisterHotKey(hwnd, kToggleHotkeyId);
        UnregisterHotKey(hwnd, kPasteHotkeyId);
        HubTheme::Shutdown();
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

bool RegisterHubWindowClass() {
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = HubWndProc;
    wc.hInstance = g_instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kWindowClass;
    return RegisterClassExA(&wc) != 0;
}

DWORD WINAPI HubThread(LPVOID /*param*/) {
    DebugLog::Step("UI-01", "ToolHub thread started");
    Diag::SetStep(Diag::Step::S06);

    if (!RegisterHubWindowClass()) {
        DebugLog::Step("UI-ERR", "RegisterClassEx failed (GetLastError=%lu)", GetLastError());
        return 0;
    }

    g_contentHeight = ComputeHubHeight();
    g_scrollY = 0;
    const int initialH = (g_contentHeight < 600) ? g_contentHeight : 600;
    HWND hwnd = CreateWindowExA(
        WS_EX_APPWINDOW, kWindowClass, "ToolHub",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_SIZEBOX | WS_VSCROLL,
        CW_USEDEFAULT, CW_USEDEFAULT,
        HubLayout::kHubWidth, initialH, nullptr, nullptr, g_instance, nullptr);

    if (hwnd == nullptr) {
        DebugLog::Step("UI-ERR", "CreateWindowEx failed (GetLastError=%lu)", GetLastError());
        return 0;
    }

    AngleDialog_SetIgnoreWindow(hwnd);

    if (!RegisterHotKey(hwnd, kHotkeyId, kHotkeyMods, kHotkeyVk)) {
        DebugLog::Step("UI-WARN", "RegisterHotKey Ctrl+Shift+R failed (GetLastError=%lu)",
                       GetLastError());
    } else {
        DebugLog::Step("UI-03", "Ctrl+Shift+R registered on ToolHub");
    }

    if (!RegisterHotKey(hwnd, kToggleHotkeyId, kHotkeyMods, kToggleHotkeyVk)) {
        DebugLog::Step("UI-WARN", "RegisterHotKey Ctrl+Shift+X failed (GetLastError=%lu)",
                       GetLastError());
    } else {
        DebugLog::Step("UI-04", "Ctrl+Shift+X registered (minimize/restore hub)");
    }

    if (!RegisterHotKey(hwnd, kPasteHotkeyId, kPasteHotkeyMods, kPasteHotkeyVk)) {
        DebugLog::Step("UI-WARN", "RegisterHotKey Ctrl+Shift+V failed (GetLastError=%lu)", GetLastError());
    } else {
        DebugLog::Step("UI-05", "Ctrl+Shift+V registered (paste / duplicate selected)");
    }

    ShowWindow(hwnd, SW_SHOWNA);
    SetHubTopMost(hwnd, true);
    UpdateWindow(hwnd);
    UpdateScrollBar(hwnd);
    ToolHubSetStatus("Ready.");

    MSG msg;
    while (GetMessageA(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    DebugLog::Step("UI-99", "ToolHub thread exiting");
    return 0;
}

} // namespace

void ToolHubSetStatus(const char* message) {
    if (g_statusStatic != nullptr && message != nullptr) {
        SetWindowTextA(g_statusStatic, message);
    }
}

int ToolHubContentToClientY(int contentY) {
    return contentY - g_scrollY;
}

void ToolHubSetPanelHeight(const char* panelId, int newHeight) {
    if (panelId == nullptr || g_hubWindow == nullptr || newHeight < 0) {
        return;
    }

    bool found = false;
    for (PanelInstance& inst : g_panelInstances) {
        if (inst.panel.id != nullptr && std::strcmp(inst.panel.id, panelId) == 0) {
            inst.panel.height = newHeight;
            found = true;
            break;
        }
    }
    if (!found) {
        return;
    }

    int contentY = HubLayout::kHeaderH + HubLayout::kSectionGap;
    for (const PanelInstance& inst : g_panelInstances) {
        contentY += inst.panel.height + HubLayout::kSectionGap;
    }

    const int x = HubLayout::kSidePad;
    const int w = ContentWidth();
    const int lineH = 18;
    if (g_hotkeyLine1 != nullptr) {
        SetWindowPos(g_hotkeyLine1, nullptr, x, ToolHubContentToClientY(contentY), w, lineH,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (g_hotkeyLine2 != nullptr) {
        SetWindowPos(g_hotkeyLine2, nullptr, x, ToolHubContentToClientY(contentY + lineH + 4), w,
                     lineH, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    contentY += HubLayout::kHotkeyListH;
    contentY += HubLayout::kFooterH;

    if (g_statusStatic != nullptr) {
        SetWindowPos(g_statusStatic, nullptr, HubLayout::kSidePad,
                     ToolHubContentToClientY(contentY), ContentWidth(), HubLayout::kStatusH,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }

    g_contentHeight = ComputeHubHeight();

    // Content may have shrunk (collapsed sections) — clamp scroll so layout stays packed.
    RECT rc{};
    GetClientRect(g_hubWindow, &rc);
    const int pageH = rc.bottom - rc.top;
    const int maxY = g_contentHeight - pageH;
    const int clamped = (maxY > 0) ? maxY : 0;
    if (g_scrollY > clamped) {
        DoScroll(g_hubWindow, clamped);
    } else {
        UpdateScrollBar(g_hubWindow);
    }
    InvalidateRect(g_hubWindow, nullptr, TRUE);
}

void ToolHubRegisterPanel(const ToolHubPanel& panel) {
    PanelInstance inst{};
    inst.panel = panel;
    g_panelInstances.push_back(inst);
}

void StartToolHub(HINSTANCE instance) {
    DebugLog::Step("UI-00", "StartToolHub enter");

    g_instance = instance;
    g_panelInstances.clear();
    HubTheme::Init(instance);

    RegisterAllToolHubPanels();

    if (g_panelInstances.empty()) {
        DebugLog::Step("UI-WARN", "No panels registered — hub not started");
        HubTheme::Shutdown();
        return;
    }

    HANDLE thread = CreateThread(nullptr, 0, HubThread, nullptr, 0, nullptr);
    if (thread != nullptr) {
        CloseHandle(thread);
    } else {
        DebugLog::Step("UI-ERR", "CreateThread failed (GetLastError=%lu)", GetLastError());
        HubTheme::Shutdown();
    }
}
