#include "AiAnalysisPalette.h"

#include "DesignTokens.h"
#include "ThemeManager.h"

namespace nccs {

namespace {

namespace t = nccs::tokens;

AiAnalysisPalette buildLight()
{
    AiAnalysisPalette p;
    // Chat bubbles -------------------------------------------------------
    p.userFill   = QColor("#DBEAFE");
    p.userBorder = QColor("#93C5FD");
    p.aiFill     = QColor(t::color::surfaceCard);
    p.aiBorder   = QColor(t::color::strokeHover);
    p.sysFill    = QColor("#FFFBEB");
    p.sysBorder  = QColor("#FCD34D");

    p.userBadge  = QColor("#1D4ED8");
    p.aiBadge    = QColor("#334155");
    p.sysBadge   = QColor("#9A3412");
    p.timestamp  = QColor(t::color::textMuted);

    p.bodyDefault = QColor(t::color::textPrimary);
    p.bodySystem  = QColor("#78350F");
    p.divider     = QColor(t::color::strokeDefault);
    p.muted       = QColor(t::color::textTertiary);

    // Diagnosis card -----------------------------------------------------
    p.kickerBlue   = QColor(t::color::accent);
    p.confFill     = QColor("#F8FBFF");
    p.confBorder   = QColor("#BFDBFE");
    p.confTitle    = QColor("#1D4ED8");
    p.confBody     = QColor(t::color::textSecondary);
    p.sourceFill   = QColor(t::color::surfaceCard);
    p.sourceBorder = QColor(t::color::strokeDefault);
    p.sourceTitle  = QColor(t::color::textPrimary);
    p.sourceSub    = QColor(t::color::textTertiary);

    // Tool card ---------------------------------------------------------
    p.toolCardFill   = QColor("#F8FAFC");
    p.toolCardBorder = QColor(t::color::strokeDefault);
    p.toolAccent     = QColor(t::color::accent);
    p.toolName       = QColor(t::color::textPrimary);
    p.jsonFill       = QColor("#F1F5F9");
    p.jsonText       = QColor("#243447");

    // Status pills ------------------------------------------------------
    p.statusOkFg   = QColor("#10B981");
    p.statusOkBg   = QColor("#ECFDF5");
    p.statusErrFg  = QColor("#EF4444");
    p.statusErrBg  = QColor("#FEF2F2");
    p.statusPendFg = QColor("#F59E0B");
    p.statusPendBg = QColor("#FFFBEB");
    return p;
}

AiAnalysisPalette buildDark()
{
    namespace d = nccs::tokens::darkColor;
    AiAnalysisPalette p;
    // Chat bubbles -------------------------------------------------------
    p.userFill   = QColor("#1a3a52");        // slightly lightened accentGhost
    p.userBorder = QColor("#007ACC");        // accent (blue)
    p.aiFill     = QColor(d::surfaceCard);
    p.aiBorder   = QColor(d::strokeDefault);
    p.sysFill    = QColor("#3a3a1f");        // warningGhost
    p.sysBorder  = QColor("#dcdcaa");        // warning (yellow)

    p.userBadge  = QColor("#569cd6");        // link (blue)
    p.aiBadge    = QColor(d::textSecondary);
    p.sysBadge   = QColor("#dcdcaa");        // warning (yellow)
    p.timestamp  = QColor(d::textMuted);

    p.bodyDefault = QColor(d::textPrimary);
    p.bodySystem  = QColor("#dcdcaa");       // warning (yellow)
    p.divider     = QColor(d::strokeDefault);
    p.muted       = QColor(d::textTertiary);

    // Diagnosis card -----------------------------------------------------
    p.kickerBlue   = QColor(d::accent);
    p.confFill     = QColor("#1a2a3a");      // infoGhost
    p.confBorder   = QColor("#007ACC");      // accent (blue)
    p.confTitle    = QColor("#569cd6");      // link (blue)
    p.confBody     = QColor(d::textSecondary);
    p.sourceFill   = QColor(d::surfaceElevated);
    p.sourceBorder = QColor(d::strokeDefault);
    p.sourceTitle  = QColor(d::textPrimary);
    p.sourceSub    = QColor(d::textTertiary);

    // Tool card ---------------------------------------------------------
    p.toolCardFill   = QColor(d::surfaceSubtle);
    p.toolCardBorder = QColor(d::strokeDefault);
    p.toolAccent     = QColor(d::accent);
    p.toolName       = QColor(d::textPrimary);
    p.jsonFill       = QColor("#252526");    // surfaceCard for contrast
    p.jsonText       = QColor("#c7d2de");    // light gray

    // Status pills ------------------------------------------------------
    p.statusOkFg   = QColor("#4ec9b0");      // success (green)
    p.statusOkBg   = QColor("#1a3a33");      // successGhost
    p.statusErrFg  = QColor("#f48771");      // danger (red)
    p.statusErrBg  = QColor("#3a1f1f");      // dangerGhost
    p.statusPendFg = QColor("#dcdcaa");      // warning (yellow)
    p.statusPendBg = QColor("#3a3a1f");      // warningGhost
    return p;
}

} // namespace

const AiAnalysisPalette& aiAnalysisPalette()
{
    static const AiAnalysisPalette light = buildLight();
    static const AiAnalysisPalette dark  = buildDark();
    return ThemeManager::instance().mode() == ThemeManager::Mode::Dark
        ? dark : light;
}

} // namespace nccs
