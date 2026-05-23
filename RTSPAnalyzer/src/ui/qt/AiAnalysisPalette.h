#pragma once

#include <QColor>
#include <QString>

namespace nccs {

// Painter palette for the AI Analysis tab. Centralizes all colors used by
// AiChatDelegate and AiToolCardWidget so a single ThemeManager mode switch
// flips both at once.
//
// Scope is intentionally narrow — only this tab is theme-aware right now
// (see the AskUserQuestion answer in the originating session). The rest of
// the app stays on the light token set.
struct AiAnalysisPalette {
    // Chat bubble surfaces ---------------------------------------------------
    QColor userFill;
    QColor userBorder;
    QColor aiFill;
    QColor aiBorder;
    QColor sysFill;
    QColor sysBorder;

    // Role badges + timestamp -----------------------------------------------
    QColor userBadge;
    QColor aiBadge;
    QColor sysBadge;
    QColor timestamp;

    // Body text ------------------------------------------------------------
    QColor bodyDefault;
    QColor bodySystem;
    QColor divider;
    QColor muted;

    // Diagnosis card -------------------------------------------------------
    QColor kickerBlue;
    QColor confFill;
    QColor confBorder;
    QColor confTitle;
    QColor confBody;
    QColor sourceFill;
    QColor sourceBorder;
    QColor sourceTitle;
    QColor sourceSub;

    // Tool call card -------------------------------------------------------
    QColor toolCardFill;
    QColor toolCardBorder;
    QColor toolAccent;
    QColor toolName;
    QColor jsonFill;
    QColor jsonText;

    // Status pill (ok / err / pending) ------------------------------------
    QColor statusOkFg;
    QColor statusOkBg;
    QColor statusErrFg;
    QColor statusErrBg;
    QColor statusPendFg;
    QColor statusPendBg;

    // Default rendering colour used for the body when a QTextDocument is
    // drawn (so links and inline highlights aren't black on dark surfaces).
    QColor defaultTextColor(bool isSystem) const {
        return isSystem ? bodySystem : bodyDefault;
    }
};

// Returns a palette matching the current ThemeManager::mode().
const AiAnalysisPalette& aiAnalysisPalette();

} // namespace nccs
