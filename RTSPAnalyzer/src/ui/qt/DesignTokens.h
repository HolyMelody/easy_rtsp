#pragma once

// Design tokens for the Fluent x Apple hybrid theme.
// All visual constants (color, spacing, radius, shadow, font, motion) live here.
// QSS strings in UiTheme.cpp must reference these tokens — never hardcode values.

namespace nccs::tokens {

namespace color {

inline constexpr const char* surfaceBase     = "#F6F8FA";
inline constexpr const char* surfaceCard     = "#FFFFFF";
inline constexpr const char* surfaceElevated = "#FCFCFD";
inline constexpr const char* surfaceMuted    = "#F1F5F9";
inline constexpr const char* surfaceSubtle   = "#F8FAFC";

inline constexpr const char* strokeDefault = "#E2E8F0";
inline constexpr const char* strokeHover   = "#CBD5E1";
inline constexpr const char* strokeFocus   = "#2563EB";
inline constexpr const char* strokeSubtle  = "#EEF2F7";

inline constexpr const char* textPrimary   = "#0F172A";
inline constexpr const char* textSecondary = "#475569";
inline constexpr const char* textTertiary  = "#64748B";
inline constexpr const char* textMuted     = "#94A3B8";
inline constexpr const char* textInverse   = "#FFFFFF";
inline constexpr const char* textLink      = "#2563EB";

inline constexpr const char* accent        = "#2563EB";
inline constexpr const char* accentHover   = "#1D4ED8";
inline constexpr const char* accentPressed = "#1E40AF";
inline constexpr const char* accentGhost   = "#EFF6FF";
inline constexpr const char* accentGhostBorder = "#BFDBFE";

inline constexpr const char* success       = "#10B981";
inline constexpr const char* successGhost  = "#ECFDF5";
inline constexpr const char* warning       = "#F59E0B";
inline constexpr const char* warningGhost  = "#FFFBEB";
inline constexpr const char* danger        = "#EF4444";
inline constexpr const char* dangerGhost   = "#FEF2F2";
inline constexpr const char* info          = "#3B82F6";
inline constexpr const char* infoGhost     = "#EFF6FF";
inline constexpr const char* neutralGhost  = "#F3F4F6";

inline constexpr const char* shadowAmbient = "rgba(15, 23, 42, 0.06)";
inline constexpr const char* shadowHover   = "rgba(15, 23, 42, 0.10)";
inline constexpr const char* shadowFloat   = "rgba(15, 23, 42, 0.14)";

// Canvas/painter palette for custom-painted widgets (GopBar, Jitter, Pie,
// NativeFlow). Keep aligned with the QSS Tailwind/slate tokens above so all
// surfaces speak one language. Anything painted outside QSS MUST come from here.
namespace chart {

// Frame-type encoding
inline constexpr const char* idr      = "#EF4444"; // red-500 — key frames
inline constexpr const char* pFrame   = "#2563EB"; // blue-600 — P/B slices
inline constexpr const char* spsPps   = "#10B981"; // emerald-500 — parameter sets

// Health-state encoding
inline constexpr const char* healthy        = "#10B981"; // emerald-500
inline constexpr const char* healthyMuted   = "#A7F3D0"; // emerald-200 — non-IDR healthy
inline constexpr const char* damaged        = "#F59E0B"; // amber-500
inline constexpr const char* critical       = "#EF4444"; // red-500
inline constexpr const char* criticalDark   = "#7F1D1D"; // red-900 — IDR text on light bg

// Painter surfaces (legend bands, ribbons, gutters)
inline constexpr const char* canvasBg   = "#F8FAFC"; // == surfaceSubtle
inline constexpr const char* gutterBg   = "#F1F5F9"; // == surfaceMuted
inline constexpr const char* legendBg   = "#F1F5F9";
inline constexpr const char* ribbonDark = "#1F2937"; // slate-800 — local-dark ribbon (intentional)
inline constexpr const char* ribbonLite = "#F1F5F9";
inline constexpr const char* dividerStrong = "#CBD5E1"; // == strokeHover
inline constexpr const char* dividerMuted  = "#E2E8F0"; // == strokeDefault
inline constexpr const char* labelOnBand   = "#475569"; // == textSecondary
inline constexpr const char* placeholder   = "#94A3B8"; // == textMuted

// Accent for streams / overlays
inline constexpr const char* rtcp = "#F59E0B"; // amber-500 — was #FF9500
inline constexpr const char* rtp  = "#2563EB"; // blue-600

} // namespace chart

} // namespace color

// Dark counterpart of `color`. VSCode Dark+ palette for consistent dark theme.
namespace darkColor {

inline constexpr const char* surfaceBase     = "#1e1e1e";
inline constexpr const char* surfaceCard     = "#252526";
inline constexpr const char* surfaceElevated = "#2d2d30";
inline constexpr const char* surfaceMuted    = "#3e3e42";
inline constexpr const char* surfaceSubtle   = "#252526";

inline constexpr const char* strokeDefault = "#464647";
inline constexpr const char* strokeHover   = "#595959";
inline constexpr const char* strokeFocus   = "#007ACC";
inline constexpr const char* strokeSubtle  = "#3e3e42";

inline constexpr const char* textPrimary   = "#cccccc";
inline constexpr const char* textSecondary = "#b4b4b4";
inline constexpr const char* textTertiary  = "#858585";
inline constexpr const char* textMuted     = "#6a6a6a";
inline constexpr const char* textInverse   = "#1e1e1e";
inline constexpr const char* textLink      = "#569cd6";

inline constexpr const char* accent        = "#007ACC";
inline constexpr const char* accentHover   = "#1a87d6";
inline constexpr const char* accentPressed = "#005b9e";
inline constexpr const char* accentGhost   = "#1a2847";
inline constexpr const char* accentGhostBorder = "#004a8c";

inline constexpr const char* success       = "#4ec9b0";
inline constexpr const char* successGhost  = "#1a3a33";
inline constexpr const char* warning       = "#dcdcaa";
inline constexpr const char* warningGhost  = "#3a3a1f";
inline constexpr const char* danger        = "#f48771";
inline constexpr const char* dangerGhost   = "#3a1f1f";
inline constexpr const char* info          = "#569cd6";
inline constexpr const char* infoGhost     = "#1a2a3a";
inline constexpr const char* neutralGhost  = "#3e3e42";

inline constexpr const char* shadowAmbient = "rgba(0, 0, 0, 0.40)";
inline constexpr const char* shadowHover   = "rgba(0, 0, 0, 0.55)";
inline constexpr const char* shadowFloat   = "rgba(0, 0, 0, 0.70)";

} // namespace darkColor

namespace space {

inline constexpr int xs   = 4;
inline constexpr int sm   = 8;
inline constexpr int md   = 12;
inline constexpr int lg   = 16;
inline constexpr int xl   = 20;
inline constexpr int xxl  = 24;
inline constexpr int xxxl = 32;

} // namespace space

namespace radius {

inline constexpr int xs   = 4;
inline constexpr int sm   = 8;
inline constexpr int md   = 10;
inline constexpr int lg   = 14;
inline constexpr int xl   = 18;
inline constexpr int pill = 999;

} // namespace radius

namespace font {

inline constexpr const char* family =
    "\"Segoe UI Variable\", \"Segoe UI\", \"Microsoft YaHei UI\", \"PingFang SC\", sans-serif";
inline constexpr const char* monoFamily =
    "\"Cascadia Mono\", \"Cascadia Code\", Consolas, \"Fira Code\", monospace";

inline constexpr int caption  = 11;
inline constexpr int body     = 13;
inline constexpr int subtitle = 14;
inline constexpr int title    = 18;
inline constexpr int hero     = 24;

inline constexpr int weightRegular  = 400;
inline constexpr int weightMedium   = 500;
inline constexpr int weightSemibold = 600;
inline constexpr int weightBold     = 700;
inline constexpr int weightHeavy    = 800;

} // namespace font

namespace motion {

inline constexpr int durationMicro  = 120;
inline constexpr int durationSmall  = 180;
inline constexpr int durationMedium = 280;
inline constexpr int durationLarge  = 400;

inline constexpr const char* easeFastOut    = "cubic-bezier(0.1, 0.9, 0.2, 1.0)";
inline constexpr const char* easeStandard   = "cubic-bezier(0.4, 0.0, 0.2, 1.0)";
inline constexpr const char* easeEmphasized = "cubic-bezier(0.2, 0.0, 0.0, 1.0)";

} // namespace motion

} // namespace nccs::tokens
