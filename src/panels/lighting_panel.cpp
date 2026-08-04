#include "panels/lighting_panel.h"
#include "hub_theme.h"
#include "lighting_mesh_scale.h"
#include "lighting_rotation.h"
#include "rotation_debug_monitor.h"
#include "tool_hub.h"
#include "trigger_lighting.h"
#include "trigger_rename.h"
#include "debug_log.h"
#include <commctrl.h>
#include <commdlg.h>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <shlobj.h>
#include <windows.h>

#pragma comment(lib, "comctl32.lib")

namespace {

constexpr int kStep1BtnId = 1401;
constexpr int kStep2BtnId = 1402;

constexpr int kStep4HintId     = 1423;
constexpr int kStep4ScaleEditId = 1424;
constexpr int kStep4ApplyId    = 1425;
constexpr int kStep4SnapshotId = 1426;

constexpr int kStep3HintId     = 1403;
constexpr int kCarcolsEditId   = 1404;
constexpr int kCarcolsBrowseId = 1405;
constexpr int kCarcolsRememberId = 1406;

constexpr int kPresetFrontId  = 1410;
constexpr int kPresetRightId  = 1411;
constexpr int kPresetRearId   = 1412;
constexpr int kPresetLeftId   = 1413;
constexpr int kPresetFrId     = 1414;
constexpr int kPresetFlId     = 1415;
constexpr int kPresetBrId     = 1416;
constexpr int kPresetBlId     = 1417;

constexpr int kCustomDegEditId = 1418;
constexpr int kCustomApplyId   = 1419;

constexpr int kRotTraceStartId = 1420;
constexpr int kRotTraceStopId  = 1421;
constexpr int kRotTraceSnapId  = 1422;

constexpr int kLodSubHintId   = 1427;
constexpr int kLodRenameBtnId = 1428;

constexpr int kColorRedId    = 1430;
constexpr int kColorBlueId   = 1431;
constexpr int kColorWhiteId  = 1432;
constexpr int kColorAmberId  = 1433;
constexpr int kColorYellowId = 1434;
constexpr int kColorGreenId  = 1435;

constexpr int kSecColorsId      = 1440;
constexpr int kSecDirectionsId  = 1441;
constexpr int kSecScalingId     = 1442;
constexpr int kSecLodId         = 1443;

constexpr int kSectionHeaderH = 24;
constexpr int kSectionGapAfterHeader = 4;

enum class CollapseSection : int {
    Colors = 0,
    Directions = 1,
    Scaling = 2,
    Lod = 3,
    Count = 4,
};

constexpr int kSectionCount = static_cast<int>(CollapseSection::Count);

constexpr int kAlwaysVisibleH =
    26 + (HubLayout::kBtnH + 6) + (HubLayout::kBtnH + 10) + 22 + (HubLayout::kRowH + 4) +
    (HubLayout::kRowH + 4) + (HubLayout::kRowH + 8);

constexpr int kColorsContentH = 24 + 4 + 24 + 8;
constexpr int kDirectionsContentH = 24 + 4 + 24 + 8;
constexpr int kScalingContentH = 30 + HubLayout::kBtnH + 12;
constexpr int kLodContentH = 18 + 6 + HubLayout::kBtnH;

struct LightingPanelState {
    HWND carcolsEdit = nullptr;
    HWND rememberChk = nullptr;
    HWND scaleEdit = nullptr;
    char carcolsPath[512]{};
    bool rememberCarcols = false;

    HWND hubWindow = nullptr;
    HINSTANCE instance = nullptr;
    int panelTopY = 0;
    int sectionsStartY = 0;
    int contentWidth = 0;

    bool sectionOpen[kSectionCount] = {true, true, true, true};
    HWND sectionHeader[kSectionCount]{};
    HWND sectionBody[kSectionCount]{};
    int sectionContentH[kSectionCount] = {kColorsContentH, kDirectionsContentH, kScalingContentH,
                                          kLodContentH};
};

bool GetAppDataFile(const char* fileName, char* outPath, size_t outPathSize) {
    if (fileName == nullptr || outPath == nullptr || outPathSize == 0) {
        return false;
    }

    char appData[MAX_PATH] = {};
    if (SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appData) != S_OK) {
        return false;
    }

    char folder[MAX_PATH] = {};
    std::snprintf(folder, sizeof(folder), "%s\\AutoNameTool", appData);
    CreateDirectoryA(folder, nullptr);
    std::snprintf(outPath, outPathSize, "%s\\%s", folder, fileName);
    return true;
}

bool GetCarcolsPrefPath(char* outPath, size_t outPathSize) {
    return GetAppDataFile("carcols.ini", outPath, outPathSize);
}

bool GetSectionsPrefPath(char* outPath, size_t outPathSize) {
    return GetAppDataFile("sections.ini", outPath, outPathSize);
}

void SaveCarcolsPreference(bool remember, const char* path) {
    char prefPath[MAX_PATH] = {};
    if (!GetCarcolsPrefPath(prefPath, sizeof(prefPath))) {
        return;
    }

    FILE* file = nullptr;
    if (fopen_s(&file, prefPath, "w") != 0 || file == nullptr) {
        return;
    }

    fprintf(file, "remember=%d\n", remember ? 1 : 0);
    if (remember && path != nullptr && path[0] != '\0') {
        fprintf(file, "path=%s\n", path);
    }
    fclose(file);
}

void LoadCarcolsPreference(bool* rememberOut, char* pathOut, size_t pathOutSize) {
    if (rememberOut != nullptr) {
        *rememberOut = false;
    }
    if (pathOut != nullptr && pathOutSize > 0) {
        pathOut[0] = '\0';
    }

    char prefPath[MAX_PATH] = {};
    if (!GetCarcolsPrefPath(prefPath, sizeof(prefPath))) {
        return;
    }

    FILE* file = nullptr;
    if (fopen_s(&file, prefPath, "r") != 0 || file == nullptr) {
        return;
    }

    char line[560] = {};
    bool remember = false;
    char savedPath[512] = {};
    while (fgets(line, sizeof(line), file) != nullptr) {
        size_t len = std::strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (std::strncmp(line, "remember=", 9) == 0) {
            remember = (line[9] == '1');
        } else if (std::strncmp(line, "path=", 5) == 0) {
            std::snprintf(savedPath, sizeof(savedPath), "%s", line + 5);
        }
    }
    fclose(file);

    if (rememberOut != nullptr) {
        *rememberOut = remember;
    }
    if (remember && pathOut != nullptr && pathOutSize > 0 && savedPath[0] != '\0') {
        std::snprintf(pathOut, pathOutSize, "%s", savedPath);
    }
}

// FiveM / Dawnstar dummy-angle table (Rotation Y degrees).
struct DirectionPreset {
    int buttonId;
    float degrees;
    const char* label;
};

constexpr DirectionPreset kCardinalPresets[] = {
    {kPresetFrontId, 0.f, "Front"},
    {kPresetRightId, 90.f, "Right"},
    {kPresetRearId, 180.f, "Back"},
    {kPresetLeftId, -90.f, "Left"},
};

constexpr DirectionPreset kDiagonalPresets[] = {
    {kPresetFrId, 45.f, "Front R"},
    {kPresetFlId, -45.f, "Front L"},
    {kPresetBrId, 135.f, "Back R"},
    {kPresetBlId, -135.f, "Back L"},
};

struct ColorPreset {
    int buttonId;
    uint32_t argb;
    const char* label;
};

constexpr ColorPreset kColorPresets[] = {
    {kColorRedId, 0xFFFF0000u, "Red"},
    {kColorBlueId, 0xFF0000FFu, "Blue"},
    {kColorWhiteId, 0xFFFFFFFFu, "White"},
    {kColorAmberId, 0xFFFFD700u, "Amber"},
    {kColorYellowId, 0xFFFFFF00u, "Yellow"},
    {kColorGreenId, 0xFF00FF00u, "Green"},
};

void ReadCarcolsPath(LightingPanelState* state) {
    if (state == nullptr || state->carcolsEdit == nullptr) {
        return;
    }
    GetWindowTextA(state->carcolsEdit, state->carcolsPath, sizeof(state->carcolsPath));
}

void PersistCarcolsIfEnabled(LightingPanelState* state) {
    if (state == nullptr) {
        return;
    }
    ReadCarcolsPath(state);
    if (state->rememberCarcols) {
        SaveCarcolsPreference(true, state->carcolsPath);
    } else {
        SaveCarcolsPreference(false, nullptr);
    }
}

void BrowseCarcolsFile(HWND hubWindow, LightingPanelState* state) {
    if (state == nullptr) {
        return;
    }

    char filePath[512];
    filePath[0] = '\0';
    if (state->carcolsPath[0] != '\0') {
        std::snprintf(filePath, sizeof(filePath), "%s", state->carcolsPath);
    }

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hubWindow;
    ofn.lpstrFilter = "Meta files (*.meta)\0*.meta\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = filePath;
    ofn.nMaxFile = sizeof(filePath);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = "Select carcols.meta";

    if (GetOpenFileNameA(&ofn)) {
        SetWindowTextA(state->carcolsEdit, filePath);
        std::snprintf(state->carcolsPath, sizeof(state->carcolsPath), "%s", filePath);
        PersistCarcolsIfEnabled(state);
    }
}

void RunStep3Preset(LightingPanelState* state, float dummyAngleDegrees) {
    ReadCarcolsPath(state);
    const char* path = state->carcolsPath[0] != '\0' ? state->carcolsPath : nullptr;
    LightingStepResult rr = TriggerLightingStep3_SetDummyAngle(dummyAngleDegrees, path);
    ToolHubSetStatus(rr.message);
    DebugLog::Print("Lighting panel step 3 preset (%.0f deg): %s", dummyAngleDegrees, rr.message);
}

void RunStep3Delta(LightingPanelState* state, float deltaDegrees) {
    ReadCarcolsPath(state);
    const char* path = state->carcolsPath[0] != '\0' ? state->carcolsPath : nullptr;
    LightingStepResult rr = TriggerLightingStep3_RotateDummiesDelta(deltaDegrees, path);
    ToolHubSetStatus(rr.message);
    DebugLog::Print("Lighting panel step 3 delta (%.0f deg): %s", deltaDegrees, rr.message);
}

void RunSirenColor(LightingPanelState* state, uint32_t colorArgb, const char* colorLabel) {
    ReadCarcolsPath(state);
    const char* path = state->carcolsPath[0] != '\0' ? state->carcolsPath : nullptr;
    LightingStepResult rr = TriggerLightingSetSirenColor(path, colorArgb, colorLabel);
    ToolHubSetStatus(rr.message);
    DebugLog::Print("Lighting panel color %s: %s", colorLabel, rr.message);
}

const ColorPreset* ColorPresetForButton(int id) {
    for (const ColorPreset& preset : kColorPresets) {
        if (preset.buttonId == id) {
            return &preset;
        }
    }
    return nullptr;
}

float DegreesForPresetButton(int id) {
    for (const DirectionPreset& preset : kCardinalPresets) {
        if (preset.buttonId == id) {
            return preset.degrees;
        }
    }
    for (const DirectionPreset& preset : kDiagonalPresets) {
        if (preset.buttonId == id) {
            return preset.degrees;
        }
    }
    return 0.f;
}

void CreateColorButton(HWND parent, HINSTANCE instance, const ColorPreset& preset, int x, int y,
                       int w) {
    HubTheme::CreateSecondaryButton(parent, instance, preset.buttonId, x, y, w, 24, preset.label);
}

void CreatePresetButton(HWND parent, HINSTANCE instance, const DirectionPreset& preset, int x, int y,
                        int w) {
    char label[32];
    std::snprintf(label, sizeof(label), "%s %.0f", preset.label, preset.degrees);
    HubTheme::CreateSecondaryButton(parent, instance, preset.buttonId, x, y, w, 24, label);
}

const char* SectionTitle(CollapseSection section) {
    switch (section) {
    case CollapseSection::Colors:
        return "Siren Colors";
    case CollapseSection::Directions:
        return "Lighting Directions";
    case CollapseSection::Scaling:
        return "Auto Scaling";
    case CollapseSection::Lod:
        return "Auto LOD";
    default:
        return "Section";
    }
}

int SectionButtonId(CollapseSection section) {
    switch (section) {
    case CollapseSection::Colors:
        return kSecColorsId;
    case CollapseSection::Directions:
        return kSecDirectionsId;
    case CollapseSection::Scaling:
        return kSecScalingId;
    case CollapseSection::Lod:
        return kSecLodId;
    default:
        return 0;
    }
}

CollapseSection SectionFromButtonId(int id) {
    if (id == kSecColorsId) {
        return CollapseSection::Colors;
    }
    if (id == kSecDirectionsId) {
        return CollapseSection::Directions;
    }
    if (id == kSecScalingId) {
        return CollapseSection::Scaling;
    }
    return CollapseSection::Lod;
}

void FormatSectionHeader(CollapseSection section, bool open, char* out, size_t outSize) {
    std::snprintf(out, outSize, "%s %s", open ? "v" : ">", SectionTitle(section));
}

void SaveSectionPreferences(const LightingPanelState* state) {
    if (state == nullptr) {
        return;
    }
    char prefPath[MAX_PATH] = {};
    if (!GetSectionsPrefPath(prefPath, sizeof(prefPath))) {
        return;
    }
    FILE* file = nullptr;
    if (fopen_s(&file, prefPath, "w") != 0 || file == nullptr) {
        return;
    }
    fprintf(file, "colors=%d\n", state->sectionOpen[0] ? 1 : 0);
    fprintf(file, "directions=%d\n", state->sectionOpen[1] ? 1 : 0);
    fprintf(file, "scaling=%d\n", state->sectionOpen[2] ? 1 : 0);
    fprintf(file, "lod=%d\n", state->sectionOpen[3] ? 1 : 0);
    fclose(file);
}

void LoadSectionPreferences(LightingPanelState* state) {
    if (state == nullptr) {
        return;
    }
    for (int i = 0; i < kSectionCount; ++i) {
        state->sectionOpen[i] = true;
    }

    char prefPath[MAX_PATH] = {};
    if (!GetSectionsPrefPath(prefPath, sizeof(prefPath))) {
        return;
    }
    FILE* file = nullptr;
    if (fopen_s(&file, prefPath, "r") != 0 || file == nullptr) {
        return;
    }

    char line[64] = {};
    while (fgets(line, sizeof(line), file) != nullptr) {
        size_t len = std::strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        auto apply = [&](const char* key, int index) {
            const size_t keyLen = std::strlen(key);
            if (std::strncmp(line, key, keyLen) == 0 && line[keyLen] == '=') {
                state->sectionOpen[index] = (line[keyLen + 1] == '1');
            }
        };
        apply("colors", 0);
        apply("directions", 1);
        apply("scaling", 2);
        apply("lod", 3);
    }
    fclose(file);
}

int ComputeLightingPanelHeight(const LightingPanelState* state) {
    int height = kAlwaysVisibleH;
    for (int i = 0; i < kSectionCount; ++i) {
        height += kSectionHeaderH + kSectionGapAfterHeader;
        if (state == nullptr || state->sectionOpen[i]) {
            height += state != nullptr ? state->sectionContentH[i]
                                       : (i == 0   ? kColorsContentH
                                          : i == 1 ? kDirectionsContentH
                                          : i == 2 ? kScalingContentH
                                                   : kLodContentH);
        }
    }
    return height;
}

void RelayoutLightingSections(LightingPanelState* state) {
    if (state == nullptr || state->hubWindow == nullptr) {
        return;
    }

    const int x = HubLayout::kSidePad;
    const int w = state->contentWidth;
    int contentY = state->sectionsStartY > 0 ? state->sectionsStartY
                                             : (state->panelTopY + kAlwaysVisibleH);

    for (int i = 0; i < kSectionCount; ++i) {
        char title[64];
        FormatSectionHeader(static_cast<CollapseSection>(i), state->sectionOpen[i], title,
                            sizeof(title));
        if (state->sectionHeader[i] != nullptr) {
            SetWindowTextA(state->sectionHeader[i], title);
            SetWindowPos(state->sectionHeader[i], nullptr, x, ToolHubContentToClientY(contentY), w,
                         kSectionHeaderH, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        contentY += kSectionHeaderH + kSectionGapAfterHeader;

        if (state->sectionBody[i] != nullptr) {
            if (state->sectionOpen[i]) {
                SetWindowPos(state->sectionBody[i], nullptr, x, ToolHubContentToClientY(contentY),
                             w, state->sectionContentH[i],
                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                contentY += state->sectionContentH[i];
            } else {
                ShowWindow(state->sectionBody[i], SW_HIDE);
            }
        }
    }

    const int newHeight = contentY - state->panelTopY;
    ToolHubSetPanelHeight("lighting", newHeight);
}

HWND CreateSectionBody(HWND hub, HINSTANCE instance, int height) {
    HWND body = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_CLIPSIBLINGS | SS_LEFT, 0, 0,
                                HubLayout::kHubWidth, height, hub, nullptr, instance, nullptr);
    SetWindowSubclass(
        body,
        [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR) -> LRESULT {
            if (msg == WM_DRAWITEM) {
                const DRAWITEMSTRUCT* item = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
                if (item != nullptr && item->CtlType == ODT_BUTTON) {
                    HubTheme::PaintDrawItemButton(*item);
                    return TRUE;
                }
            }
            if (msg == WM_CTLCOLORSTATIC) {
                return HubTheme::HandleCtlColor(reinterpret_cast<HDC>(wParam),
                                                reinterpret_cast<HWND>(lParam), CTLCOLOR_STATIC);
            }
            if (msg == WM_CTLCOLOREDIT) {
                return HubTheme::HandleCtlColor(reinterpret_cast<HDC>(wParam),
                                                reinterpret_cast<HWND>(lParam), CTLCOLOR_EDIT);
            }
            if (msg == WM_CTLCOLORBTN) {
                return HubTheme::HandleCtlColor(reinterpret_cast<HDC>(wParam),
                                                reinterpret_cast<HWND>(lParam), CTLCOLOR_BTN);
            }
            if (msg == WM_COMMAND) {
                // Forward button clicks to ToolHub so panel OnCommand still runs.
                HWND hub = GetParent(hwnd);
                if (hub != nullptr) {
                    return SendMessageA(hub, WM_COMMAND, wParam, lParam);
                }
            }
            if (msg == WM_ERASEBKGND) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                FillRect(reinterpret_cast<HDC>(wParam), &rc, HubTheme::BgBrush());
                return 1;
            }
            return DefSubclassProc(hwnd, msg, wParam, lParam);
        },
        1, 0);
    return body;
}

void BuildColorsBody(LightingPanelState* state, HWND body) {
    const int w = state->contentWidth;
    const int gap = 4;
    const int colW = (w - gap * 2) / 3;
    int y = 0;
    CreateColorButton(body, state->instance, kColorPresets[0], 0, y, colW);
    CreateColorButton(body, state->instance, kColorPresets[1], colW + gap, y, colW);
    CreateColorButton(body, state->instance, kColorPresets[2], (colW + gap) * 2, y, colW);
    y += 24 + gap;
    CreateColorButton(body, state->instance, kColorPresets[3], 0, y, colW);
    CreateColorButton(body, state->instance, kColorPresets[4], colW + gap, y, colW);
    CreateColorButton(body, state->instance, kColorPresets[5], (colW + gap) * 2, y, colW);
}

void BuildDirectionsBody(LightingPanelState* state, HWND body) {
    const int w = state->contentWidth;
    const int gap = 4;
    const int colW = (w - gap * 3) / 4;
    int y = 0;
    CreatePresetButton(body, state->instance, kCardinalPresets[0], 0, y, colW);
    CreatePresetButton(body, state->instance, kCardinalPresets[1], colW + gap, y, colW);
    CreatePresetButton(body, state->instance, kCardinalPresets[2], (colW + gap) * 2, y, colW);
    CreatePresetButton(body, state->instance, kCardinalPresets[3], (colW + gap) * 3, y, colW);
    y += 24 + gap;
    CreatePresetButton(body, state->instance, kDiagonalPresets[0], 0, y, colW);
    CreatePresetButton(body, state->instance, kDiagonalPresets[1], colW + gap, y, colW);
    CreatePresetButton(body, state->instance, kDiagonalPresets[2], (colW + gap) * 2, y, colW);
    CreatePresetButton(body, state->instance, kDiagonalPresets[3], (colW + gap) * 3, y, colW);
}

void BuildScalingBody(LightingPanelState* state, HWND body) {
    const int w = state->contentWidth;
    int y = 0;
    HWND step4Hint = CreateWindowExA(
        0, "STATIC", "Select mesh(es), enter scale (default 0.1), then Apply.",
        WS_CHILD | WS_VISIBLE, 0, y, w, 28, body,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kStep4HintId)), state->instance, nullptr);
    HubTheme::ApplyFont(step4Hint, HubTheme::SmallFont());
    y += 30;

    const int scaleLabelW = 44;
    const int step4ApplyW = 72;
    const int step4SnapW = 72;
    HubTheme::ApplyFont(
        CreateWindowExA(0, "STATIC", "Scale:", WS_CHILD | WS_VISIBLE, 0, y + 4, scaleLabelW,
                        HubLayout::kRowH, body, nullptr, state->instance, nullptr),
        HubTheme::SmallFont());

    state->scaleEdit = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "0.1", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        scaleLabelW + 4, y, 64, HubLayout::kRowH, body,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kStep4ScaleEditId)), state->instance, nullptr);
    HubTheme::ApplyFont(state->scaleEdit, HubTheme::SmallFont());
    HubTheme::UsePlainControlStyle(state->scaleEdit);

    HubTheme::CreateSecondaryButton(body, state->instance, kStep4SnapshotId,
                                    w - step4ApplyW - step4SnapW - 6, y, step4SnapW,
                                    HubLayout::kBtnH, "Snapshot");
    HubTheme::CreatePrimaryButton(body, state->instance, kStep4ApplyId, w - step4ApplyW, y,
                                  step4ApplyW, HubLayout::kBtnH, "Apply");
}

void BuildLodBody(LightingPanelState* state, HWND body) {
    const int w = state->contentWidth;
    int y = 0;
    HWND lodSubHint = CreateWindowExA(
        0, "STATIC", "Adds _L0-4 to selected items", WS_CHILD | WS_VISIBLE, 0, y, w, 18, body,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLodSubHintId)), state->instance, nullptr);
    HubTheme::ApplyFont(lodSubHint, HubTheme::SmallFont());
    y += 18 + 6;
    HubTheme::CreatePrimaryButton(body, state->instance, kLodRenameBtnId, 0, y, w, HubLayout::kBtnH,
                                  "Rename Selected");
}

void CreateLightingPanel(const ToolHubContext& ctx, HWND /*groupBox*/, void* statePtr) {
    auto* state = static_cast<LightingPanelState*>(statePtr);
    state->hubWindow = ctx.hubWindow;
    state->instance = ctx.instance;
    state->panelTopY = ctx.panelTopY;
    state->contentWidth = ctx.contentWidth;

    LoadSectionPreferences(state);

    const int x = HubLayout::kSidePad;
    const int w = ctx.contentWidth;
    int y = ctx.panelTopY;

    HubTheme::CreateSectionLabel(ctx.hubWindow, ctx.instance, x, y, w, "Lighting Siren Setup");
    y += 26;

    HubTheme::CreatePrimaryButton(ctx.hubWindow, ctx.instance, kStep1BtnId, x, y, w,
                                  HubLayout::kBtnH, "Step 1: Reset axes (world, then center)");
    y += HubLayout::kBtnH + 6;

    HubTheme::CreatePrimaryButton(ctx.hubWindow, ctx.instance, kStep2BtnId, x, y, w,
                                  HubLayout::kBtnH,
                                  "Step 2: Nest Copies - Parent Convert Dummy");
    y += HubLayout::kBtnH + 10;

    HubTheme::CreateSectionLabel(ctx.hubWindow, ctx.instance, x, y, w, "Rotate + carcols");
    y += 22;

    const int browseW = 72;
    state->carcolsEdit = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, x, y,
        w - browseW - 6, HubLayout::kRowH, ctx.hubWindow,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCarcolsEditId)), ctx.instance, nullptr);
    HubTheme::ApplyFont(state->carcolsEdit, HubTheme::SmallFont());
    HubTheme::UsePlainControlStyle(state->carcolsEdit);

    HubTheme::CreateSecondaryButton(ctx.hubWindow, ctx.instance, kCarcolsBrowseId, x + w - browseW,
                                    y, browseW, HubLayout::kRowH, "Browse...");
    y += HubLayout::kRowH + 4;

    state->rememberChk = CreateWindowExA(
        0, "BUTTON", "Remember carcols path",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, x, y, w, HubLayout::kRowH,
        ctx.hubWindow, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCarcolsRememberId)),
        ctx.instance, nullptr);
    HubTheme::ApplyFont(state->rememberChk, HubTheme::SmallFont());
    HubTheme::UsePlainControlStyle(state->rememberChk);

    char savedPath[512] = {};
    LoadCarcolsPreference(&state->rememberCarcols, savedPath, sizeof(savedPath));
    SendMessageA(state->rememberChk, BM_SETCHECK,
                 state->rememberCarcols ? BST_CHECKED : BST_UNCHECKED, 0);
    if (state->rememberCarcols && savedPath[0] != '\0') {
        SetWindowTextA(state->carcolsEdit, savedPath);
        std::snprintf(state->carcolsPath, sizeof(state->carcolsPath), "%s", savedPath);
    }
    y += HubLayout::kRowH + 4;

    HWND carcolsHint = CreateWindowExA(
        0, "STATIC", "Select carcols.meta file for the car you're editing", WS_CHILD | WS_VISIBLE,
        x, y + 4, w, HubLayout::kRowH, ctx.hubWindow, nullptr, ctx.instance, nullptr);
    HubTheme::ApplyFont(carcolsHint, HubTheme::SmallFont());
    y += HubLayout::kRowH + 8;

    state->sectionsStartY = y;

    for (int i = 0; i < kSectionCount; ++i) {
        const auto section = static_cast<CollapseSection>(i);
        char title[64];
        FormatSectionHeader(section, state->sectionOpen[i], title, sizeof(title));
        state->sectionHeader[i] = HubTheme::CreateSectionHeaderButton(
            ctx.hubWindow, ctx.instance, SectionButtonId(section), x, y, w, kSectionHeaderH, title);
        y += kSectionHeaderH + kSectionGapAfterHeader;

        state->sectionBody[i] =
            CreateSectionBody(ctx.hubWindow, ctx.instance, state->sectionContentH[i]);
        if (section == CollapseSection::Colors) {
            BuildColorsBody(state, state->sectionBody[i]);
        } else if (section == CollapseSection::Directions) {
            BuildDirectionsBody(state, state->sectionBody[i]);
        } else if (section == CollapseSection::Scaling) {
            BuildScalingBody(state, state->sectionBody[i]);
        } else {
            BuildLodBody(state, state->sectionBody[i]);
        }
    }

    RelayoutLightingSections(state);
}

bool OnLightingCommand(const ToolHubContext& ctx, WPARAM wParam, LPARAM /*lParam*/,
                       void* statePtr) {
    if (HIWORD(wParam) != BN_CLICKED) {
        return false;
    }

    auto* state = static_cast<LightingPanelState*>(statePtr);
    const int id = LOWORD(wParam);

    if (id == kSecColorsId || id == kSecDirectionsId || id == kSecScalingId || id == kSecLodId) {
        const int index = static_cast<int>(SectionFromButtonId(id));
        state->sectionOpen[index] = !state->sectionOpen[index];
        SaveSectionPreferences(state);
        RelayoutLightingSections(state);
        ToolHubSetStatus(state->sectionOpen[index] ? "Section expanded." : "Section collapsed.");
        return true;
    }

    if (id == kStep1BtnId) {
        LightingStepResult rr = TriggerLightingStep1_ResetAxes();
        ToolHubSetStatus(rr.message);
        DebugLog::Print("Lighting panel step 1: %s", rr.message);
        return true;
    }
    if (id == kStep2BtnId) {
        LightingStepResult rr = TriggerLightingStep2_ParentMeshUnderMesh();
        ToolHubSetStatus(rr.message);
        DebugLog::Print("Lighting panel step 2: %s", rr.message);
        return true;
    }
    if (id == kStep4SnapshotId) {
        TriggerLightingStep4_LogTransformSnapshot("PANEL-SNAPSHOT");
        ToolHubSetStatus("Transform snapshot written to AutoNameTool_transform_debug.log");
        DebugLog::Print("Lighting panel: transform snapshot logged.");
        return true;
    }
    if (id == kStep4ApplyId) {
        char text[32];
        text[0] = '\0';
        if (state->scaleEdit != nullptr) {
            GetWindowTextA(state->scaleEdit, text, sizeof(text));
        }
        const float scale = static_cast<float>(atof(text));
        LightingStepResult rr = TriggerLightingStep4_ResetChildAndScale(scale);
        ToolHubSetStatus(rr.message);
        DebugLog::Print("Lighting panel step 4 (scale %.4f): %s", scale, rr.message);
        return true;
    }
    if (id == kLodRenameBtnId) {
        RenameResult rr = TriggerLodRename();
        ToolHubSetStatus(rr.message);
        DebugLog::Print("Lighting panel LOD: %s", rr.message);
        return true;
    }
    if (id == kCarcolsBrowseId) {
        BrowseCarcolsFile(ctx.hubWindow, state);
        return true;
    }
    if (id == kCarcolsRememberId) {
        state->rememberCarcols =
            SendMessageA(state->rememberChk, BM_GETCHECK, 0, 0) == BST_CHECKED;
        PersistCarcolsIfEnabled(state);
        ToolHubSetStatus(state->rememberCarcols ? "Carcols path will be remembered."
                                                : "Carcols path will not be saved.");
        return true;
    }

    if (id >= kPresetFrontId && id <= kPresetBlId) {
        RunStep3Preset(state, DegreesForPresetButton(id));
        return true;
    }

    if (const ColorPreset* colorPreset = ColorPresetForButton(id)) {
        RunSirenColor(state, colorPreset->argb, colorPreset->label);
        return true;
    }

    return false;
}

} // namespace

ToolHubPanel MakeLightingPanel() {
    static LightingPanelState state;
    LoadSectionPreferences(&state);

    ToolHubPanel panel{};
    panel.id = "lighting";
    panel.title = "Lighting Siren Setup";
    panel.height = ComputeLightingPanelHeight(&state);
    panel.Create = CreateLightingPanel;
    panel.OnCommand = OnLightingCommand;
    panel.OnHotkey = nullptr;
    panel.OnTimer = nullptr;
    panel.state = &state;
    return panel;
}
