#pragma once

#include <windows.h>

namespace HubLayout {
constexpr int kHubWidth    = 380;
constexpr int kMargin      = 14;
constexpr int kRowH        = 26;
constexpr int kBtnH        = 28;
constexpr int kHeaderH     = 48;
constexpr int kSectionGap  = 10;
constexpr int kStatusH     = 28;
constexpr int kHotkeyListH = 42;
constexpr int kFooterH     = 34;
constexpr int kSidePad     = kMargin + 4;
} // namespace HubLayout

namespace HubTheme {

void Init(HINSTANCE instance);
void Shutdown();

bool IsDark();
void SetDark(bool dark);
void ToggleDark(HWND hubWindow);

HFONT TitleFont();
HFONT SectionFont();
HFONT BodyFont();
HFONT SmallFont();

COLORREF ColorBg();
COLORREF ColorPanel();
COLORREF ColorText();
COLORREF ColorMuted();
COLORREF ColorAccent();
COLORREF ColorBorder();
COLORREF ColorBtnFace();
COLORREF ColorBtnText();

void ApplyDarkModeTitleBar(HWND hwnd);
void ApplyFont(HWND control, HFONT font);
void UsePlainControlStyle(HWND control);
void RefreshChildren(HWND hubWindow);

HWND CreateSectionLabel(HWND parent, HINSTANCE instance, int x, int y, int width,
                        const char* text);
HWND CreatePrimaryButton(HWND parent, HINSTANCE instance, int id, int x, int y, int width,
                         int height, const char* label);
HWND CreateSecondaryButton(HWND parent, HINSTANCE instance, int id, int x, int y, int width,
                           int height, const char* label);
HWND CreateSectionHeaderButton(HWND parent, HINSTANCE instance, int id, int x, int y, int width,
                               int height, const char* label);

void PaintDrawItemButton(const DRAWITEMSTRUCT& item);

HBRUSH BgBrush();
LRESULT HandleCtlColor(HDC hdc, HWND control, int ctlType);
bool IsMutedHintControl(int controlId);

} // namespace HubTheme
