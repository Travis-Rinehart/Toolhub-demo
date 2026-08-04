#include "angle_dialog.h"
#include "debug_log.h"
#include <cstdio>
#include <cstring>

namespace {

HWND g_ignoreWindow = nullptr;

constexpr int kPropertiesDlgItemId = 0x3ea;

constexpr uintptr_t kNodesBrowserSingletonRva = 0x504c0;
constexpr uintptr_t kBrowserOffsetHwnd = 0x40;
constexpr uintptr_t kBrowserOffsetActiveTab = 0x440;

enum class RotationInputKind {
    None,
    PropertiesY,
    AngleDialog,
};

struct RotationInputTarget {
    RotationInputKind kind = RotationInputKind::None;
    HWND container = nullptr;
    HWND edit = nullptr;
    char label[128]{};
};

void* GetNodesBrowser() {
    HMODULE nodesSvc = GetModuleHandleA("NodesService.zms");
    if (nodesSvc == nullptr) {
        return nullptr;
    }

    auto* singleton = reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(nodesSvc) +
                                               kNodesBrowserSingletonRva);
    return *singleton;
}

HWND GetBrowserHwnd(void* browser) {
    if (browser == nullptr) {
        return nullptr;
    }

    HWND hwnd = *reinterpret_cast<HWND*>(reinterpret_cast<char*>(browser) + kBrowserOffsetHwnd);
    return (hwnd != nullptr && IsWindow(hwnd)) ? hwnd : nullptr;
}

HWND GetPropertiesPanelHwnd(void* browser) {
    const HWND browserHwnd = GetBrowserHwnd(browser);
    if (browserHwnd == nullptr) {
        return nullptr;
    }

    HWND propsPanel = GetDlgItem(browserHwnd, kPropertiesDlgItemId);
    return (propsPanel != nullptr && IsWindow(propsPanel)) ? propsPanel : nullptr;
}

bool IsPlainEdit(HWND hwnd) {
    if (hwnd == nullptr || !IsWindowVisible(hwnd)) {
        return false;
    }

    char className[64] = {};
    GetClassNameA(hwnd, className, sizeof(className));
    return std::strcmp(className, "Edit") == 0;
}

// allowEmpty: Properties inline edits may be blank; angle dialog needs a value.
bool TextLooksNumeric(const char* text, bool allowEmpty) {
    if (text == nullptr) {
        return false;
    }
    if (text[0] == '\0') {
        return allowEmpty;
    }

    bool sawDigit = false;
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p >= '0' && *p <= '9') {
            sawDigit = true;
            continue;
        }
        if (*p == '-' || *p == '+' || *p == '.' || *p == ',') {
            continue;
        }
        return false;
    }
    return sawDigit;
}

void PressKey(WORD vk) {
    INPUT down{};
    down.type = INPUT_KEYBOARD;
    down.ki.wVk = vk;
    SendInput(1, &down, sizeof(INPUT));

    INPUT up{};
    up.type = INPUT_KEYBOARD;
    up.ki.wVk = vk;
    up.ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &up, sizeof(INPUT));
}

void TypeAscii(const char* text) {
    if (text == nullptr) {
        return;
    }

    for (const char* p = text; *p != '\0'; ++p) {
        SHORT vk = VkKeyScanA(*p);
        if (vk == -1) {
            continue;
        }

        const BYTE vkCode = LOBYTE(vk);
        const bool needsShift = (HIBYTE(vk) & 1) != 0;

        if (needsShift) {
            INPUT shiftDown{};
            shiftDown.type = INPUT_KEYBOARD;
            shiftDown.ki.wVk = VK_SHIFT;
            SendInput(1, &shiftDown, sizeof(INPUT));
        }

        PressKey(vkCode);

        if (needsShift) {
            INPUT shiftUp{};
            shiftUp.type = INPUT_KEYBOARD;
            shiftUp.ki.wVk = VK_SHIFT;
            shiftUp.ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(1, &shiftUp, sizeof(INPUT));
        }
    }
}

struct CollectEditsCtx {
    HWND best = nullptr;
    LONG bestY = 0;
};

BOOL CALLBACK CollectNumericEdits(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<CollectEditsCtx*>(lParam);
    if (ctx == nullptr) {
        return TRUE;
    }

    char className[64] = {};
    GetClassNameA(hwnd, className, sizeof(className));
    if (std::strcmp(className, "Edit") == 0 && IsWindowVisible(hwnd)) {
        char text[64] = {};
        GetWindowTextA(hwnd, text, sizeof(text));
        if (TextLooksNumeric(text, /*allowEmpty=*/true)) {
            RECT rect{};
            GetWindowRect(hwnd, &rect);
            if (ctx->best == nullptr || rect.top > ctx->bestY) {
                ctx->best = hwnd;
                ctx->bestY = rect.top;
            }
        }
    }

    EnumChildWindows(hwnd, CollectNumericEdits, lParam);
    return TRUE;
}

HWND FindFocusedOrChildEdit(HWND root) {
    HWND focus = GetFocus();
    if (IsPlainEdit(focus)) {
        return focus;
    }

    CollectEditsCtx ctx{};
    EnumChildWindows(root, CollectNumericEdits, reinterpret_cast<LPARAM>(&ctx));
    return ctx.best;
}

bool FindPropertiesRotationY(RotationInputTarget* out) {
    if (out == nullptr) {
        return false;
    }

    void* browser = GetNodesBrowser();
    if (browser == nullptr) {
        return false;
    }

    const int activeTab =
        *reinterpret_cast<int*>(reinterpret_cast<char*>(browser) + kBrowserOffsetActiveTab);
    if (activeTab != 2) {
        return false;
    }

    HWND browserHwnd = GetBrowserHwnd(browser);
    HWND propsPanel = GetPropertiesPanelHwnd(browser);
    if (browserHwnd == nullptr || propsPanel == nullptr) {
        return false;
    }

    SetForegroundWindow(GetAncestor(propsPanel, GA_ROOT));
    SetFocus(propsPanel);
    PressKey(VK_F2);
    Sleep(80);

    HWND edit = FindFocusedOrChildEdit(propsPanel);
    if (edit == nullptr) {
        edit = FindFocusedOrChildEdit(browserHwnd);
    }
    if (edit == nullptr) {
        return false;
    }

    out->kind = RotationInputKind::PropertiesY;
    out->container = propsPanel;
    out->edit = edit;
    std::snprintf(out->label, sizeof(out->label), "Properties > Rotation > Y (inline edit)");
    return true;
}

struct DialogScanResult {
    HWND dialog = nullptr;
    HWND edit = nullptr;
    char title[256]{};
    char className[64]{};
    char editText[128]{};
    int score = 0;
};

bool IsIgnoredWindow(HWND hwnd, const char* className, const char* title) {
    if (hwnd != nullptr && hwnd == g_ignoreWindow) {
        return true;
    }
    if (className != nullptr && std::strcmp(className, "ZModToolHub") == 0) {
        return true;
    }
    if (title != nullptr && std::strcmp(title, "ToolHub") == 0) {
        return true;
    }
    return false;
}

bool TitleLooksLikeAngleDialog(const char* title) {
    if (title == nullptr || title[0] == '\0') {
        return false;
    }

    char lower[256];
    std::snprintf(lower, sizeof(lower), "%s", title);
    for (char* p = lower; *p != '\0'; ++p) {
        if (*p >= 'A' && *p <= 'Z') {
            *p = static_cast<char>(*p - 'A' + 'a');
        }
    }

    return std::strstr(lower, "angle") != nullptr || std::strstr(lower, "rotate") != nullptr ||
           std::strstr(lower, "rotation") != nullptr;
}

struct DialogScanCtx {
    DialogScanResult best;
};

BOOL CALLBACK EnumChildForEdit(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<DialogScanCtx*>(lParam);
    if (ctx == nullptr) {
        return TRUE;
    }

    char className[64] = {};
    GetClassNameA(hwnd, className, sizeof(className));
    if (std::strcmp(className, "Edit") != 0 || !IsWindowVisible(hwnd)) {
        return TRUE;
    }

    char text[128] = {};
    GetWindowTextA(hwnd, text, sizeof(text));
    if (!TextLooksNumeric(text, /*allowEmpty=*/false)) {
        return TRUE;
    }

    ctx->best.edit = hwnd;
    std::snprintf(ctx->best.editText, sizeof(ctx->best.editText), "%s", text);
    return FALSE;
}

int ScoreAngleDialogCandidate(const char* className, const char* title, bool hasNumericEdit) {
    if (IsIgnoredWindow(nullptr, className, title)) {
        return -1;
    }

    int score = 0;
    if (TitleLooksLikeAngleDialog(title)) {
        score += 100;
    }
    if (className != nullptr && std::strcmp(className, "#32770") == 0) {
        score += 50;
    }
    if (hasNumericEdit) {
        score += 40;
    }
    if (title != nullptr && title[0] == '\0' && hasNumericEdit) {
        score += 10;
    }
    return score;
}

BOOL CALLBACK EnumTopLevelWindow(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<DialogScanCtx*>(lParam);
    if (ctx == nullptr || !IsWindowVisible(hwnd)) {
        return TRUE;
    }

    char title[256] = {};
    GetWindowTextA(hwnd, title, sizeof(title));

    char className[64] = {};
    GetClassNameA(hwnd, className, sizeof(className));

    if (IsIgnoredWindow(hwnd, className, title)) {
        return TRUE;
    }

    DialogScanResult candidate{};
    candidate.dialog = hwnd;
    std::snprintf(candidate.title, sizeof(candidate.title), "%s", title);
    std::snprintf(candidate.className, sizeof(candidate.className), "%s", className);

    DialogScanCtx childCtx{};
    EnumChildWindows(hwnd, EnumChildForEdit, reinterpret_cast<LPARAM>(&childCtx));

    candidate.edit = childCtx.best.edit;
    std::snprintf(candidate.editText, sizeof(candidate.editText), "%s", childCtx.best.editText);
    candidate.score = ScoreAngleDialogCandidate(className, title, candidate.edit != nullptr);

    if (candidate.score > ctx->best.score) {
        ctx->best = candidate;
    }

    return TRUE;
}

DialogScanResult ScanForAngleDialog() {
    DialogScanCtx ctx{};
    EnumWindows(EnumTopLevelWindow, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.best.score < 40) {
        ctx.best = DialogScanResult{};
    }
    return ctx.best;
}

struct OkButtonCtx {
    HWND okButton = nullptr;
};

BOOL CALLBACK EnumChildForOkButton(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<OkButtonCtx*>(lParam);
    if (ctx == nullptr || ctx->okButton != nullptr) {
        return TRUE;
    }

    char className[64] = {};
    GetClassNameA(hwnd, className, sizeof(className));
    if (std::strcmp(className, "Button") != 0 || !IsWindowVisible(hwnd)) {
        return TRUE;
    }

    char text[32] = {};
    GetWindowTextA(hwnd, text, sizeof(text));
    if (std::strcmp(text, "OK") == 0 || std::strcmp(text, "&OK") == 0) {
        ctx->okButton = hwnd;
        return FALSE;
    }

    return TRUE;
}

HWND FindOkButton(HWND dialog) {
    if (dialog == nullptr) {
        return nullptr;
    }

    HWND ok = GetDlgItem(dialog, IDOK);
    if (ok != nullptr && IsWindowVisible(ok)) {
        return ok;
    }

    OkButtonCtx ctx{};
    EnumChildWindows(dialog, EnumChildForOkButton, reinterpret_cast<LPARAM>(&ctx));
    return ctx.okButton;
}

LightingStepResult Fail(const char* message) {
    LightingStepResult result{};
    result.ok = false;
    std::snprintf(result.message, sizeof(result.message), "%s", message);
    return result;
}

LightingStepResult Ok(const char* message) {
    LightingStepResult result{};
    result.ok = true;
    std::snprintf(result.message, sizeof(result.message), "%s", message);
    return result;
}

bool FindAngleDialog(RotationInputTarget* out) {
    if (out == nullptr) {
        return false;
    }

    const DialogScanResult found = ScanForAngleDialog();
    if (found.dialog == nullptr || found.edit == nullptr || !IsWindowVisible(found.dialog)) {
        return false;
    }

    out->kind = RotationInputKind::AngleDialog;
    out->container = found.dialog;
    out->edit = found.edit;
    std::snprintf(out->label, sizeof(out->label), "%s",
                  found.title[0] != '\0' ? found.title : "Angle dialog");
    return true;
}

void PressChord(WORD modifier, WORD key) {
    INPUT inputs[4] = {};

    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = modifier;

    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = key;

    inputs[2].type = INPUT_KEYBOARD;
    inputs[2].ki.wVk = key;
    inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;

    inputs[3].type = INPUT_KEYBOARD;
    inputs[3].ki.wVk = modifier;
    inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;

    SendInput(4, inputs, sizeof(INPUT));
}

void CommitPropertiesEdit(HWND edit, const char* text) {
    SetFocus(edit);
    PressChord(VK_CONTROL, 'A');
    TypeAscii(text);
    PressKey(VK_RETURN);
}

} // namespace

void AngleDialog_SetIgnoreWindow(HWND hwnd) {
    g_ignoreWindow = hwnd;
}

bool AngleDialog_Find(AngleDialogTarget* out) {
    if (out == nullptr) {
        return false;
    }

    *out = AngleDialogTarget{};

    RotationInputTarget target{};
    if (FindPropertiesRotationY(&target) || FindAngleDialog(&target)) {
        out->dialog = target.container;
        out->edit = target.edit;
        std::snprintf(out->title, sizeof(out->title), "%s", target.label);
        return true;
    }

    return false;
}

LightingStepResult AngleDialog_FillDegrees(float degrees, bool clickOk) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.4f", degrees);

    RotationInputTarget target{};
    if (FindPropertiesRotationY(&target)) {
        DebugLog::Print("Rotation input: typing \"%s\" into %s (edit=%p)", text, target.label,
                        target.edit);

        if (target.edit != nullptr && IsPlainEdit(target.edit)) {
            SetForegroundWindow(GetAncestor(target.container, GA_ROOT));
            SetFocus(target.edit);
            SendMessageA(target.edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(text));
            SendMessageA(target.edit, EM_SETSEL, 0, static_cast<LPARAM>(-1));
            PressKey(VK_RETURN);
        } else {
            CommitPropertiesEdit(target.edit, text);
        }

        char msg[160];
        std::snprintf(msg, sizeof(msg),
                      "Set Properties Rotation Y to %.4f deg (select Y row first).", degrees);
        return Ok(msg);
    }

    if (!FindAngleDialog(&target)) {
        return Fail("Select Rotation > Y in Properties tab, then click preset. "
                    "(Or open Rotate angle dialog.)");
    }

    SetForegroundWindow(target.container);
    SetFocus(target.edit);
    SendMessageA(target.edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(text));
    SendMessageA(target.edit, EM_SETSEL, 0, static_cast<LPARAM>(-1));

    DebugLog::Print("Rotation input: set \"%s\" in %s", text, target.label);

    if (!clickOk) {
        char msg[128];
        std::snprintf(msg, sizeof(msg), "Set angle to %.4f — click OK in ZModeler.", degrees);
        return Ok(msg);
    }

    HWND okButton = FindOkButton(target.container);
    if (okButton == nullptr) {
        return Fail("Angle field updated but OK button not found — press OK manually.");
    }

    SendMessageA(okButton, BM_CLICK, 0, 0);

    char msg[128];
    std::snprintf(msg, sizeof(msg), "Applied %.4f deg via ZModeler angle dialog.", degrees);
    return Ok(msg);
}
