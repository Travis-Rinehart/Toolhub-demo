#include "hub_theme.h"
#include <cstdio>
#include <cstring>
#include <dwmapi.h>
#include <shlobj.h>
#include <uxtheme.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

namespace HubTheme {

namespace {

HINSTANCE g_instance = nullptr;
bool g_dark = false;

HFONT g_titleFont = nullptr;
HFONT g_sectionFont = nullptr;
HFONT g_bodyFont = nullptr;
HFONT g_smallFont = nullptr;

HBRUSH g_bgBrush = nullptr;
HBRUSH g_panelBrush = nullptr;
HBRUSH g_editBrush = nullptr;
HBRUSH g_btnBrush = nullptr;

bool GetThemePrefPath(char* outPath, size_t outPathSize) {
    if (outPath == nullptr || outPathSize == 0) {
        return false;
    }

    char appData[MAX_PATH] = {};
    if (SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appData) != S_OK) {
        return false;
    }

    char folder[MAX_PATH] = {};
    std::snprintf(folder, sizeof(folder), "%s\\AutoNameTool", appData);
    CreateDirectoryA(folder, nullptr);
    std::snprintf(outPath, outPathSize, "%s\\theme.ini", folder);
    return true;
}

bool LoadDarkPreference(bool* outDark) {
    if (outDark == nullptr) {
        return false;
    }

    char path[MAX_PATH] = {};
    if (!GetThemePrefPath(path, sizeof(path))) {
        return false;
    }

    FILE* file = nullptr;
    if (fopen_s(&file, path, "r") != 0 || file == nullptr) {
        return false;
    }

    char line[32] = {};
    const bool ok = fgets(line, sizeof(line), file) != nullptr;
    fclose(file);
    if (!ok) {
        return false;
    }

    *outDark = (line[0] == '1');
    return true;
}

bool SaveDarkPreference(bool dark) {
    char path[MAX_PATH] = {};
    if (!GetThemePrefPath(path, sizeof(path))) {
        return false;
    }

    FILE* file = nullptr;
    if (fopen_s(&file, path, "w") != 0 || file == nullptr) {
        return false;
    }

    fprintf(file, "%d\n", dark ? 1 : 0);
    fclose(file);
    return true;
}

enum class OwnerButtonKind : LONG_PTR {
    Action = 0,
    SectionHeader = 1,
};

struct ThemePalette {
    COLORREF bg;
    COLORREF panel;
    COLORREF text;
    COLORREF muted;
    COLORREF accent;
    COLORREF border;
    COLORREF btnFace;
    COLORREF btnText;
    COLORREF headerBtnFace;
    COLORREF headerBtnText;
    COLORREF editBg;
    COLORREF editText;
};

ThemePalette Palette() {
    if (g_dark) {
        // Controls use soft light grey (not pure white) on the dark shell.
        // Section headers use a darker mid-grey so they read as chrome, not actions.
        return {RGB(32, 32, 32),  RGB(42, 42, 42),  RGB(235, 235, 235), RGB(160, 160, 160),
                RGB(0, 120, 212), RGB(62, 62, 62),  RGB(196, 196, 196), RGB(30, 30, 30),
                RGB(72, 72, 72),  RGB(220, 220, 220), RGB(196, 196, 196), RGB(30, 30, 30)};
    }
    return {RGB(243, 243, 243), RGB(255, 255, 255), RGB(30, 30, 30), RGB(100, 100, 100),
            RGB(0, 95, 184),   RGB(220, 220, 220), RGB(252, 252, 252), RGB(20, 20, 20),
            RGB(198, 198, 198), RGB(30, 30, 30), RGB(255, 255, 255), RGB(30, 30, 30)};
}

void SetOwnerButtonKind(HWND btn, OwnerButtonKind kind) {
    if (btn != nullptr) {
        SetWindowLongPtrA(btn, GWLP_USERDATA, static_cast<LONG_PTR>(kind));
    }
}

OwnerButtonKind GetOwnerButtonKind(HWND btn) {
    if (btn == nullptr) {
        return OwnerButtonKind::Action;
    }
    return static_cast<OwnerButtonKind>(GetWindowLongPtrA(btn, GWLP_USERDATA));
}

void DeleteBrush(HBRUSH& brush) {
    if (brush != nullptr) {
        DeleteObject(brush);
        brush = nullptr;
    }
}

void RebuildBrushes() {
    DeleteBrush(g_bgBrush);
    DeleteBrush(g_panelBrush);
    DeleteBrush(g_editBrush);
    DeleteBrush(g_btnBrush);
    const ThemePalette p = Palette();
    g_bgBrush = CreateSolidBrush(p.bg);
    g_panelBrush = CreateSolidBrush(p.panel);
    g_editBrush = CreateSolidBrush(p.editBg);
    g_btnBrush = CreateSolidBrush(p.btnFace);
}

HFONT MakeFont(int height, int weight) {
    return CreateFontA(height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, "Segoe UI Variable");
}

} // namespace

void Init(HINSTANCE instance) {
    g_instance = instance;
    bool savedDark = false;
    if (LoadDarkPreference(&savedDark)) {
        g_dark = savedDark;
    }
    g_titleFont = MakeFont(-22, FW_SEMIBOLD);
    g_sectionFont = MakeFont(-15, FW_SEMIBOLD);
    g_bodyFont = MakeFont(-14, FW_NORMAL);
    g_smallFont = MakeFont(-12, FW_NORMAL);
    RebuildBrushes();
}

void Shutdown() {
    DeleteBrush(g_bgBrush);
    DeleteBrush(g_panelBrush);
    DeleteBrush(g_editBrush);
    DeleteBrush(g_btnBrush);
    if (g_titleFont != nullptr) {
        DeleteObject(g_titleFont);
        g_titleFont = nullptr;
    }
    if (g_sectionFont != nullptr) {
        DeleteObject(g_sectionFont);
        g_sectionFont = nullptr;
    }
    if (g_bodyFont != nullptr) {
        DeleteObject(g_bodyFont);
        g_bodyFont = nullptr;
    }
    if (g_smallFont != nullptr) {
        DeleteObject(g_smallFont);
        g_smallFont = nullptr;
    }
}

bool IsDark() {
    return g_dark;
}

void SetDark(bool dark) {
    g_dark = dark;
    RebuildBrushes();
    SaveDarkPreference(g_dark);
}

void ToggleDark(HWND hubWindow) {
    SetDark(!g_dark);
    ApplyDarkModeTitleBar(hubWindow);
    RefreshChildren(hubWindow);
    InvalidateRect(hubWindow, nullptr, TRUE);
}

HFONT TitleFont() {
    return g_titleFont;
}
HFONT SectionFont() {
    return g_sectionFont;
}
HFONT BodyFont() {
    return g_bodyFont;
}
HFONT SmallFont() {
    return g_smallFont;
}

COLORREF ColorBg() {
    return Palette().bg;
}
COLORREF ColorPanel() {
    return Palette().panel;
}
COLORREF ColorText() {
    return Palette().text;
}
COLORREF ColorMuted() {
    return Palette().muted;
}
COLORREF ColorAccent() {
    return Palette().accent;
}
COLORREF ColorBorder() {
    return Palette().border;
}
COLORREF ColorBtnFace() {
    return Palette().btnFace;
}
COLORREF ColorBtnText() {
    return Palette().btnText;
}

void ApplyDarkModeTitleBar(HWND hwnd) {
    const BOOL useDark = g_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDark, sizeof(useDark));
}

void ApplyFont(HWND control, HFONT font) {
    if (control != nullptr && font != nullptr) {
        SendMessageA(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
}

void UsePlainControlStyle(HWND control) {
    if (control != nullptr) {
        SetWindowTheme(control, L"", L"");
    }
}

void RefreshChildren(HWND hubWindow) {
    EnumChildWindows(
        hubWindow,
        [](HWND child, LPARAM) -> BOOL {
            char className[16];
            if (GetClassNameA(child, className, sizeof(className)) > 0) {
                if (std::strcmp(className, "Edit") == 0) {
                    UsePlainControlStyle(child);
                } else if (std::strcmp(className, "Button") == 0) {
                    const LONG style = GetWindowLongA(child, GWL_STYLE);
                    if ((style & BS_OWNERDRAW) == 0) {
                        UsePlainControlStyle(child);
                    }
                }
            }
            InvalidateRect(child, nullptr, TRUE);
            return TRUE;
        },
        0);
}

HWND CreateSectionLabel(HWND parent, HINSTANCE instance, int x, int y, int width,
                        const char* text) {
    HWND label = CreateWindowExA(
        0, "STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT,
        x, y, width, 22, parent, nullptr, instance, nullptr);
    ApplyFont(label, SectionFont());
    return label;
}

HWND CreatePrimaryButton(HWND parent, HINSTANCE instance, int id, int x, int y, int width,
                         int height, const char* label) {
    HWND btn = CreateWindowExA(
        0, "BUTTON", label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        x, y, width, height, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance,
        nullptr);
    ApplyFont(btn, BodyFont());
    SetOwnerButtonKind(btn, OwnerButtonKind::Action);
    return btn;
}

HWND CreateSecondaryButton(HWND parent, HINSTANCE instance, int id, int x, int y, int width,
                           int height, const char* label) {
    HWND btn = CreateWindowExA(
        0, "BUTTON", label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        x, y, width, height, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance,
        nullptr);
    ApplyFont(btn, SmallFont());
    SetOwnerButtonKind(btn, OwnerButtonKind::Action);
    return btn;
}

HWND CreateSectionHeaderButton(HWND parent, HINSTANCE instance, int id, int x, int y, int width,
                               int height, const char* label) {
    HWND btn = CreateWindowExA(
        0, "BUTTON", label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        x, y, width, height, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance,
        nullptr);
    ApplyFont(btn, SectionFont());
    SetOwnerButtonKind(btn, OwnerButtonKind::SectionHeader);
    return btn;
}

void PaintDrawItemButton(const DRAWITEMSTRUCT& item) {
    if (item.CtlType != ODT_BUTTON) {
        return;
    }

    const ThemePalette p = Palette();
    HDC hdc = item.hDC;
    RECT rc = item.rcItem;
    const bool isHeader = GetOwnerButtonKind(item.hwndItem) == OwnerButtonKind::SectionHeader;

    COLORREF face = isHeader ? p.headerBtnFace : p.btnFace;
    COLORREF textColor = isHeader ? p.headerBtnText : p.btnText;
    if ((item.itemState & ODS_SELECTED) != 0) {
        face = RGB(GetRValue(face) - 18, GetGValue(face) - 18, GetBValue(face) - 18);
    } else if ((item.itemState & ODS_DISABLED) != 0) {
        face = RGB(GetRValue(face) + 20, GetGValue(face) + 20, GetBValue(face) + 20);
    }

    HBRUSH faceBrush = CreateSolidBrush(face);
    FillRect(hdc, &rc, faceBrush);
    DeleteObject(faceBrush);

    const COLORREF border = isHeader ? (g_dark ? RGB(95, 95, 95) : RGB(150, 150, 150))
                                     : RGB(120, 120, 120);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
    HBRUSH nullBrush = static_cast<HBRUSH>(GetStockObject(NULL_BRUSH));
    HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, nullBrush));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);

    char label[256];
    label[0] = '\0';
    if (item.hwndItem != nullptr) {
        GetWindowTextA(item.hwndItem, label, sizeof(label));
    }

    SetBkMode(hdc, TRANSPARENT);
    if ((item.itemState & ODS_DISABLED) != 0) {
        textColor = p.muted;
    }
    SetTextColor(hdc, textColor);

    HFONT font = BodyFont();
    if (item.hwndItem != nullptr) {
        HFONT ctrlFont = reinterpret_cast<HFONT>(SendMessageA(item.hwndItem, WM_GETFONT, 0, 0));
        if (ctrlFont != nullptr) {
            font = ctrlFont;
        }
    }

    HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, font));
    DrawTextA(hdc, label, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(hdc, oldFont);

    if ((item.itemState & ODS_FOCUS) != 0) {
        RECT focusRc = rc;
        InflateRect(&focusRc, -3, -3);
        DrawFocusRect(hdc, &focusRc);
    }
}

HBRUSH BgBrush() {
    return g_bgBrush;
}

bool IsMutedHintControl(int controlId) {
    return controlId == 1103 || controlId == 1104 || controlId == 102 || controlId == 103 ||
           controlId == 1403;
}

LRESULT HandleCtlColor(HDC hdc, HWND control, int ctlType) {
    const ThemePalette p = Palette();
    SetBkMode(hdc, TRANSPARENT);

    switch (ctlType) {
    case CTLCOLOR_STATIC: {
        char className[16];
        if (GetClassNameA(control, className, sizeof(className)) > 0 &&
            std::strcmp(className, "Edit") == 0) {
            SetTextColor(hdc, p.editText);
            SetBkColor(hdc, p.editBg);
            return reinterpret_cast<LRESULT>(g_editBrush);
        }
        if (IsMutedHintControl(GetDlgCtrlID(control))) {
            SetTextColor(hdc, p.muted);
        } else {
            SetTextColor(hdc, p.text);
        }
        return reinterpret_cast<LRESULT>(g_bgBrush);
    }
    case CTLCOLOR_EDIT:
        SetTextColor(hdc, p.editText);
        SetBkColor(hdc, p.editBg);
        return reinterpret_cast<LRESULT>(g_editBrush);
    case CTLCOLOR_BTN:
        SetTextColor(hdc, p.btnText);
        SetBkColor(hdc, p.btnFace);
        return reinterpret_cast<LRESULT>(g_btnBrush);
    case CTLCOLOR_DLG:
        return reinterpret_cast<LRESULT>(g_bgBrush);
    default:
        break;
    }
    return 0;
}

} // namespace HubTheme
