#pragma once

// Production-safe diagnostics. Customer-visible codes only (Axx / Sxx).
// Decode with DIAG_STEP_MAP.md (private — do not ship).

namespace Diag {

// Bump when shipping a build customers will report against.
constexpr const char* kBuildId = "2026.07.11";

namespace Action {
constexpr const char* Unknown  = "A00";
constexpr const char* Rename   = "A01";
constexpr const char* LodRename = "A02";
constexpr const char* Rotate   = "A03";
constexpr const char* Scale    = "A04";
constexpr const char* AxesReset = "A05";
constexpr const char* NestParent = "A06";
constexpr const char* SirenColor = "A07";
constexpr const char* Paste    = "A08";
constexpr const char* Snapshot = "A09";
constexpr const char* Register = "A10";
} // namespace Action

namespace Step {
// Load / hub
constexpr const char* S01 = "S01";
constexpr const char* S02 = "S02";
constexpr const char* S03 = "S03";
constexpr const char* S04 = "S04";
constexpr const char* S05 = "S05";
constexpr const char* S06 = "S06";
constexpr const char* S07 = "S07";

// Rename
constexpr const char* S10 = "S10";
constexpr const char* S11 = "S11";
constexpr const char* S12 = "S12";
constexpr const char* S13 = "S13";
constexpr const char* S14 = "S14";
constexpr const char* S15 = "S15";
constexpr const char* S16 = "S16";
constexpr const char* S17 = "S17";

// Hierarchy
constexpr const char* S20 = "S20";
constexpr const char* S21 = "S21";

// Lighting step 1/2
constexpr const char* S30 = "S30";
constexpr const char* S31 = "S31";
constexpr const char* S32 = "S32";
constexpr const char* S33 = "S33";
constexpr const char* S34 = "S34";
constexpr const char* S35 = "S35";
constexpr const char* S36 = "S36";

// Rotate (PropertiesService)
constexpr const char* S37 = "S37";
constexpr const char* S38 = "S38";
constexpr const char* S39 = "S39";
constexpr const char* S40 = "S40";
constexpr const char* S41 = "S41";
constexpr const char* S42 = "S42";
constexpr const char* S43 = "S43";

// Scale (PropertiesService)
constexpr const char* S50 = "S50";
constexpr const char* S51 = "S51";
constexpr const char* S52 = "S52";
constexpr const char* S53 = "S53";
constexpr const char* S54 = "S54";

// Paste / color
constexpr const char* S60 = "S60";
constexpr const char* S61 = "S61";
constexpr const char* S70 = "S70";
constexpr const char* S71 = "S71";
} // namespace Step

void Init();
void Shutdown();

void Begin(const char* actionCode);
void End();

void SetStep(const char* stepCode);
void StepDone();

const char* CurrentAction();
const char* CurrentStep();

// Writes / updates %AppData%\AutoNameTool\diag.txt (opaque codes only).
// Sections: [STATUS], [LAST_CRASH], [HISTORY].
void OnCrash(unsigned long exceptionCode, void* faultAddress, const char* origin);

// Refresh [STATUS] in diag.txt (keeps LAST_CRASH / HISTORY).
void WriteHeartbeat();

// RAII: Begin(action) on construct, End() on destroy.
struct Scope {
    explicit Scope(const char* actionCode);
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};

} // namespace Diag
