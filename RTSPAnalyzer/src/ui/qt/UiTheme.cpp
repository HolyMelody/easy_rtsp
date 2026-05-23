#include "ui/qt/UiTheme.h"

#include "ui/qt/DesignTokens.h"
#include "ui/qt/MicaHelper.h"
#include "ui/qt/ThemeManager.h"

#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QLabel>
#include <QStyleFactory>
#include <QWidget>

namespace nccs::theme {

namespace t = nccs::tokens;

namespace {

QString pickFamily()
{
    const auto families = QFontDatabase::families();
    for (const char* candidate :
         {"Segoe UI Variable", "Segoe UI", "Microsoft YaHei UI", "PingFang SC"}) {
        if (families.contains(QString::fromLatin1(candidate))) {
            return QString::fromLatin1(candidate);
        }
    }
    return QStringLiteral("sans-serif");
}

QString globalQss()
{
    return QStringLiteral(R"(
        QWidget {
            color: %txtPrimary;
            background-color: %surfaceBase;
            font-family: %font;
            font-size: %bodypx;
        }

        QMainWindow, QDialog {
            background-color: %surfaceBase;
        }

        QWidget#themedRoot {
            background-color: %surfaceBase;
        }

        QToolTip {
            color: %txtPrimary;
            background-color: %surfaceElevated;
            border: 1px solid %strokeDefault;
            border-radius: %radSmpx;
            padding: 6px 10px;
        }

        QLineEdit, QPlainTextEdit, QTextEdit, QComboBox, QSpinBox, QDoubleSpinBox {
            background: %surfaceCard;
            color: %txtPrimary;
            border: 1px solid %strokeDefault;
            border-radius: %radSmpx;
            padding: 6px 10px;
            selection-background-color: %accentGhost;
            selection-color: %txtPrimary;
        }
        QLineEdit:hover, QComboBox:hover, QSpinBox:hover, QDoubleSpinBox:hover {
            border-color: %strokeHover;
        }
        QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus,
        QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
            border: 1px solid %accent;
        }
        QLineEdit:disabled, QComboBox:disabled {
            color: %txtMuted;
            background: %surfaceMuted;
        }

        QPushButton {
            background: %surfaceCard;
            color: %txtSecondary;
            border: 1px solid %strokeDefault;
            border-radius: %radSmpx;
            padding: 6px 14px;
            min-height: 28px;
            font-weight: 600;
        }
        QPushButton:hover {
            background: %surfaceSubtle;
            border-color: %strokeHover;
            color: %txtPrimary;
        }
        QPushButton:pressed {
            background: %surfaceMuted;
        }
        QPushButton:disabled {
            color: %txtMuted;
            background: %surfaceMuted;
            border-color: %strokeSubtle;
        }
        QPushButton:default, QPushButton[primary="true"] {
            background: %accent;
            color: #FFFFFF;
            border-color: %accent;
        }
        QPushButton:default:hover, QPushButton[primary="true"]:hover {
            background: %accentHover;
            border-color: %accentHover;
        }
        QPushButton:default:pressed, QPushButton[primary="true"]:pressed {
            background: %accentPressed;
            border-color: %accentPressed;
        }

        QCheckBox, QRadioButton {
            color: %txtSecondary;
            spacing: 8px;
        }
        QCheckBox::indicator, QRadioButton::indicator {
            width: 16px; height: 16px;
        }

        QGroupBox {
            color: %txtPrimary;
            background: %surfaceCard;
            border: 1px solid %strokeDefault;
            border-radius: %radMdpx;
            margin-top: 12px;
            padding: 12px;
            font-weight: 600;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            left: 12px;
            padding: 0 6px;
        }

        QMenu {
            background: %surfaceElevated;
            border: 1px solid %strokeDefault;
            border-radius: %radSmpx;
            padding: 4px;
        }
        QMenu::item {
            padding: 6px 18px;
            border-radius: %radXspx;
        }
        QMenu::item:selected {
            background: %accentGhost;
            color: %accent;
        }

        QMenuBar {
            background: transparent;
            color: %txtPrimary;
        }
        QMenuBar::item:selected {
            background: %surfaceMuted;
            border-radius: %radXspx;
        }

        QStatusBar {
            background: transparent;
            color: %txtTertiary;
        }

        QScrollBar:vertical {
            background: transparent;
            width: 10px;
            margin: 4px 2px;
        }
        QScrollBar::handle:vertical {
            background: %strokeHover;
            border-radius: 4px;
            min-height: 24px;
        }
        QScrollBar::handle:vertical:hover { background: %txtMuted; }
        QScrollBar:horizontal {
            background: transparent;
            height: 10px;
            margin: 2px 4px;
        }
        QScrollBar::handle:horizontal {
            background: %strokeHover;
            border-radius: 4px;
            min-width: 24px;
        }
        QScrollBar::handle:horizontal:hover { background: %txtMuted; }
        QScrollBar::add-line, QScrollBar::sub-line { background: transparent; border: none; }
        QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

        QSplitter::handle { background: %strokeSubtle; }
        QSplitter::handle:horizontal { width: 2px; }
        QSplitter::handle:vertical { height: 2px; }

        QHeaderView::section {
            background: %surfaceSubtle;
            color: %txtSecondary;
            border: none;
            border-bottom: 1px solid %strokeDefault;
            padding: 8px 10px;
            font-weight: 700;
        }

        QProgressBar {
            background: %surfaceMuted;
            border: none;
            border-radius: %radXspx;
            text-align: center;
            color: %txtSecondary;
            min-height: 8px;
        }
        QProgressBar::chunk {
            background: %accent;
            border-radius: %radXspx;
        }
    )")
        .replace("%txtPrimary",   t::color::textPrimary)
        .replace("%txtSecondary", t::color::textSecondary)
        .replace("%txtTertiary",  t::color::textTertiary)
        .replace("%txtMuted",     t::color::textMuted)
        .replace("%surfaceBase",     t::color::surfaceBase)
        .replace("%surfaceCard",     t::color::surfaceCard)
        .replace("%surfaceElevated", t::color::surfaceElevated)
        .replace("%surfaceMuted",    t::color::surfaceMuted)
        .replace("%surfaceSubtle",   t::color::surfaceSubtle)
        .replace("%strokeDefault", t::color::strokeDefault)
        .replace("%strokeHover",   t::color::strokeHover)
        .replace("%strokeSubtle",  t::color::strokeSubtle)
        .replace("%accentGhost",   t::color::accentGhost)
        .replace("%accentHover",   t::color::accentHover)
        .replace("%accentPressed", t::color::accentPressed)
        .replace("%accent",        t::color::accent)
        .replace("%font", t::font::family)
        .replace("%bodypx", QString::number(t::font::body) + "px")
        .replace("%radXspx", QString::number(t::radius::xs) + "px")
        .replace("%radSmpx", QString::number(t::radius::sm) + "px")
        .replace("%radMdpx", QString::number(t::radius::md) + "px");
}

} // namespace

void applyGlobal(QApplication* app)
{
    if (!app) {
        return;
    }
    // Critical: QSS only fully styles non-native styles. Fusion is required.
    app->setStyle(QStyleFactory::create("Fusion"));

    QFont base(pickFamily(), t::font::body);
    base.setHintingPreference(QFont::PreferFullHinting);
    app->setFont(base);

    app->setStyleSheet(globalQss());
}

void applyWindowChrome(QWidget* window, bool dark)
{
    if (!window) {
        return;
    }
    // Keep the top-level window opaque so the app stays on the light surface
    // palette instead of exposing system Mica/dark backdrop through gaps.
    if (window->objectName().isEmpty()) {
        window->setObjectName(QStringLiteral("themedRoot"));
    }
    window->setAutoFillBackground(true);
    window->setAttribute(Qt::WA_StyledBackground, true);
    applyMicaBackdrop(window, dark);
}

// ─── Component getters ───────────────────────────────────────────────────────

QString cardStyle()
{
    return QStringLiteral(
        "background-color: %1; border: 1px solid %2; border-radius: %3px;")
        .arg(t::color::surfaceCard, t::color::strokeDefault)
        .arg(t::radius::md);
}

QString elevatedCardStyle()
{
    return QStringLiteral(
        "background-color: %1; border: 1px solid %2; border-radius: %3px;")
        .arg(t::color::surfaceElevated, t::color::strokeHover)
        .arg(t::radius::lg);
}

QString primaryButtonStyle()
{
    return QStringLiteral(
        "QPushButton { background: %1; color: #FFFFFF; border: 1px solid %1;"
        " border-radius: %4px; padding: 7px 16px; font-weight: 700; }"
        " QPushButton:hover { background: %2; border-color: %2; }"
        " QPushButton:pressed { background: %3; border-color: %3; }"
        " QPushButton:disabled { background: %5; color: %6; border-color: %5; }")
        .arg(t::color::accent, t::color::accentHover, t::color::accentPressed)
        .arg(t::radius::sm)
        .arg(t::color::surfaceMuted, t::color::textMuted);
}

QString secondaryButtonStyle()
{
    return QStringLiteral(
        "QPushButton { background: %1; color: %2; border: 1px solid %3;"
        " border-radius: %6px; padding: 7px 14px; font-weight: 600; }"
        " QPushButton:hover { background: %4; border-color: %5; color: %2; }"
        " QPushButton:pressed { background: %7; }")
        .arg(t::color::surfaceCard, t::color::textPrimary, t::color::strokeDefault,
             t::color::surfaceSubtle, t::color::strokeHover)
        .arg(t::radius::sm)
        .arg(t::color::surfaceMuted);
}

QString ghostButtonStyle()
{
    return QStringLiteral(
        "QPushButton { background: transparent; color: %1; border: none;"
        " border-radius: %3px; padding: 6px 12px; font-weight: 600; }"
        " QPushButton:hover { background: %2; color: %4; }"
        " QPushButton:pressed { background: %5; }")
        .arg(t::color::textSecondary, t::color::surfaceSubtle)
        .arg(t::radius::sm)
        .arg(t::color::textPrimary, t::color::surfaceMuted);
}

QString destructiveButtonStyle()
{
    return QStringLiteral(
        "QPushButton { background: %1; color: #FFFFFF; border: 1px solid %1;"
        " border-radius: %3px; padding: 7px 16px; font-weight: 700; }"
        " QPushButton:hover { background: %2; border-color: %2; }")
        .arg(t::color::danger, "#DC2626")
        .arg(t::radius::sm);
}

QString inputStyle()
{
    return QStringLiteral(
        "QLineEdit, QComboBox { background: %1; color: %2; border: 1px solid %3;"
        " border-radius: %6px; padding: 7px 11px; }"
        " QLineEdit:hover, QComboBox:hover { border-color: %4; }"
        " QLineEdit:focus, QComboBox:focus { border: 1px solid %5; }")
        .arg(t::color::surfaceCard, t::color::textPrimary, t::color::strokeDefault,
             t::color::strokeHover, t::color::accent)
        .arg(t::radius::sm);
}

QString tabBarStyle()
{
    return QStringLiteral(
        "QTabWidget::pane { border: none; background: transparent; top: -1px; }"
        " QTabBar { qproperty-drawBase: 0; }"
        " QTabBar::tab { background: transparent; padding: 9px 18px;"
        " color: %1; font-weight: 600; border: none;"
        " border-bottom: 2px solid transparent; margin-right: 4px; }"
        " QTabBar::tab:hover { color: %2; }"
        " QTabBar::tab:selected { color: %3; font-weight: 700;"
        " border-bottom: 2px solid %3; }")
        .arg(t::color::textTertiary, t::color::textPrimary, t::color::accent);
}

QString tableStyle()
{
    return QStringLiteral(
        "QTableWidget, QTableView { background-color: %1; border: 1px solid %2;"
        " border-radius: %6px; gridline-color: transparent;"
        " selection-background-color: %3; selection-color: %4; }"
        " QTableWidget::item, QTableView::item { padding: 8px;"
        " border-bottom: 1px solid %5; }"
        " QTableWidget::item:selected, QTableView::item:selected {"
        " background-color: %3; color: %4; }"
        " QHeaderView::section { background-color: %7; border: none;"
        " border-bottom: 1px solid %2; padding: 9px 10px; font-weight: 700;"
        " color: %8; }")
        .arg(t::color::surfaceCard, t::color::strokeDefault,
             t::color::accentGhost, t::color::accentHover, t::color::strokeSubtle)
        .arg(t::radius::md)
        .arg(t::color::surfaceSubtle, t::color::textSecondary);
}

QString treeStyle()
{
    return QStringLiteral(
        "QTreeWidget, QTreeView { background: %1; border: 1px solid %2;"
        " border-radius: %5px; padding: 6px; color: %3;"
        " font-family: %4; font-size: 12px;"
        " selection-background-color: %6; selection-color: %7; }"
        " QTreeWidget::item, QTreeView::item { padding: 5px;"
        " border-bottom: 1px solid %8; }"
        " QTreeWidget::item:selected, QTreeView::item:selected {"
        " background-color: %6; color: %7; }"
        " QTreeWidget::item:hover, QTreeView::item:hover {"
        " background-color: %9; }")
        .arg(t::color::surfaceCard, t::color::strokeDefault,
             t::color::textPrimary, t::font::monoFamily)
        .arg(t::radius::md)
        .arg(t::color::accentGhost, t::color::accentHover,
             t::color::strokeSubtle, t::color::surfaceSubtle);
}

QString toolbarStyle()
{
    return QStringLiteral(
        "background: %1; border-bottom: 1px solid %2; padding: 6px;")
        .arg(t::color::surfaceSubtle, t::color::strokeDefault);
}

QString filterBarStyle()
{
    return toolbarStyle();
}

QString toggleButtonStyle()
{
    return QStringLiteral(
        "QPushButton { border: 1px solid %1; padding: 6px 12px;"
        " border-radius: %5px; background: %2; font-weight: 600; color: %3; }"
        " QPushButton:hover { background: %4; border-color: %6; color: %7; }"
        " QPushButton:checked { background: %8; color: %9;"
        " border-color: %10; }")
        .arg(t::color::strokeDefault, t::color::surfaceCard,
             t::color::textSecondary, t::color::surfaceSubtle)
        .arg(t::radius::sm)
        .arg(t::color::strokeHover, t::color::textPrimary,
             t::color::accentGhost, t::color::accent,
             t::color::accentGhostBorder);
}

QString statusPillStyle(const QString& tone)
{
    const char* bg = t::color::accentGhost;
    const char* fg = t::color::accentHover;
    const char* border = t::color::accentGhostBorder;
    if (tone == "success") {
        bg = t::color::successGhost; fg = t::color::success; border = t::color::success;
    } else if (tone == "warning") {
        bg = t::color::warningGhost; fg = t::color::warning; border = t::color::warning;
    } else if (tone == "danger") {
        bg = t::color::dangerGhost; fg = t::color::danger; border = t::color::danger;
    } else if (tone == "muted") {
        bg = t::color::neutralGhost; fg = t::color::textSecondary; border = t::color::strokeDefault;
    }
    return QStringLiteral(
        "background-color: %1; color: %2; border: 1px solid %3;"
        " border-radius: %4px; padding: 4px 12px; font-weight: 700;")
        .arg(bg, fg, border)
        .arg(t::radius::pill);
}

QString scrollBarStyle()
{
    return QStringLiteral(
        "QScrollBar:vertical { background: transparent; width: 10px; margin: 4px 2px; }"
        " QScrollBar::handle:vertical { background: %1; border-radius: 4px; min-height: 24px; }"
        " QScrollBar::handle:vertical:hover { background: %2; }"
        " QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px 4px; }"
        " QScrollBar::handle:horizontal { background: %1; border-radius: 4px; min-width: 24px; }"
        " QScrollBar::handle:horizontal:hover { background: %2; }"
        " QScrollBar::add-line, QScrollBar::sub-line { background: transparent; border: none; }"
        " QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }")
        .arg(t::color::strokeHover, t::color::textMuted);
}

// ─── Inline label helpers ────────────────────────────────────────────────────

QString metricLabelStyle(const QString& colorHex)
{
    return QStringLiteral("font-weight: 700; color: %1; font-size: %2px;")
        .arg(colorHex)
        .arg(t::font::subtitle);
}

QString refreshLabelIdleStyle()
{
    return QStringLiteral("font-weight: 700; color: %1;").arg(t::color::textMuted);
}

QString refreshLabelWarningStyle()
{
    return QStringLiteral("font-weight: 700; color: %1;").arg(t::color::danger);
}

QString refreshLabelActiveStyle()
{
    return QStringLiteral("font-weight: 700; color: %1;").arg(t::color::info);
}

QString environmentOkStyle()
{
    return QStringLiteral("color: %1; font-weight: 700;").arg(t::color::success);
}

QString environmentBadStyle()
{
    return QStringLiteral("color: %1; font-weight: 700;").arg(t::color::danger);
}

void applyMetricLabelStyle(QLabel* label, const QString& colorHex,
                           const QString& extra)
{
    if (!label) {
        return;
    }
    QString style = metricLabelStyle(colorHex);
    if (!extra.isEmpty()) {
        style += " " + extra;
    }
    label->setStyleSheet(style);
}

// ─── Legacy aliases ──────────────────────────────────────────────────────────

QString deepToolbarStyle()       { return toolbarStyle(); }
QString deepFilterBarStyle()     { return filterBarStyle(); }
QString deepToggleButtonStyle()  { return toggleButtonStyle(); }
QString deepExportButtonStyle()
{
    return QStringLiteral(
        "background: %1; color: white; border: none; padding: 8px 18px;"
        " border-radius: %2px; font-weight: 700;")
        .arg(t::color::accent)
        .arg(t::radius::sm);
}
QString deepProtocolTreeStyle()  { return treeStyle(); }
QString modernTabWidgetStyle()   { return tabBarStyle(); }
QString modernTableStyle()       { return tableStyle(); }
QString modernCardStyle()        { return cardStyle(); }
QString metricPillStyle()        { return statusPillStyle("info"); }

QString aiAnalysisPageStyle()
{
    struct Colors {
        const char* pageBg;
        const char* surfaceBase;
        const char* surfaceCard;
        const char* surfaceSubtle;
        const char* surfaceMuted;
        const char* strokeDefault;
        const char* strokeHover;
        const char* accent;
        const char* accentHover;
        const char* accentPressed;
        const char* accentGhost;
        const char* accentGhostBorder;
        const char* txtPrimary;
        const char* txtSecondary;
        const char* txtTertiary;
        const char* txtMuted;
        const char* txtOnAccent;
        const char* txtOnAccentGhost;
        const char* dangerGhost;
        const char* dangerBorder;
        const char* dangerFg;
        const char* successGhost;
        const char* successBorder;
        const char* successFg;
    };

    const bool dark =
        ThemeManager::instance().mode() == ThemeManager::Mode::Dark;

    Colors c{};
    if (dark) {
        namespace d = nccs::tokens::darkColor;
        c.pageBg         = d::surfaceBase;
        c.surfaceBase    = d::surfaceBase;
        c.surfaceCard    = d::surfaceCard;
        c.surfaceSubtle  = d::surfaceSubtle;
        c.surfaceMuted   = d::surfaceMuted;
        c.strokeDefault  = d::strokeDefault;
        c.strokeHover    = d::strokeHover;
        c.accent         = d::accent;
        c.accentHover    = d::accentHover;
        c.accentPressed  = d::accentPressed;
        c.accentGhost    = d::accentGhost;
        c.accentGhostBorder = d::accentGhostBorder;
        c.txtPrimary     = d::textPrimary;
        c.txtSecondary   = d::textSecondary;
        c.txtTertiary    = d::textTertiary;
        c.txtMuted       = d::textMuted;
        c.txtOnAccent    = d::textPrimary;
        c.txtOnAccentGhost = d::textLink;
        c.dangerGhost    = d::dangerGhost;
        c.dangerBorder   = d::danger;
        c.dangerFg       = d::danger;
        c.successGhost   = d::successGhost;
        c.successBorder  = d::success;
        c.successFg      = d::success;
    } else {
        c.pageBg         = "#F8FAFC";
        c.surfaceBase    = t::color::surfaceBase;
        c.surfaceCard    = t::color::surfaceCard;
        c.surfaceSubtle  = "#FCFCFD";
        c.surfaceMuted   = "#F1F5F9";
        c.strokeDefault  = "#CBD5E1";
        c.strokeHover    = "#94A3B8";
        c.accent         = t::color::accent;
        c.accentHover    = t::color::accentHover;
        c.accentPressed  = t::color::accentPressed;
        c.accentGhost    = t::color::accentGhost;
        c.accentGhostBorder = t::color::accentGhostBorder;
        c.txtPrimary     = "#0F172A";
        c.txtSecondary   = "#475569";
        c.txtTertiary    = "#64748B";
        c.txtMuted       = t::color::textMuted;
        c.txtOnAccent    = "#FFFFFF";
        c.txtOnAccentGhost = "#1E3A8A";
        c.dangerGhost    = "#FEF2F2";
        c.dangerBorder   = "#FCA5A5";
        c.dangerFg       = "#991B1B";
        c.successGhost   = "#ECFDF5";
        c.successBorder  = "#86EFAC";
        c.successFg      = "#065F46";
    }

    return QStringLiteral(R"(
        QWidget#aiAnalysisRoot { background: %pageBg; }

        QWidget#aiHeaderStrip {
            background: %surfaceCard;
            border-bottom: 1px solid %strokeDefault;
        }
        QFrame#aiHeroCard {
            background: %surfaceCard;
            border: 1px solid %strokeDefault;
            border-radius: %radLgpx;
        }
        QFrame#aiSidebarCard,
        QFrame#aiResultPanel,
        QFrame#aiEvidencePanel,
        QFrame#aiInputBar {
            background: %surfaceCard;
            border: 1px solid %strokeDefault;
            border-radius: %radLgpx;
        }
        QFrame#aiResultPanel {
            border-color: %strokeHover;
        }
        QFrame#aiEvidencePanel {
            background: %surfaceSubtle;
        }
        QFrame#aiInputBar {
            border-color: %strokeHover;
            padding: 2px;
        }
        QLabel#aiTitle {
            color: %txtPrimary;
            font-size: 16px;
            font-weight: 800;
            letter-spacing: 0.3px;
        }
        QLabel#aiSubtitle { color: %txtSecondary; font-size: %bodypx; }
        QLabel#AiStatus {
            background: %surfaceMuted;
            color: %txtSecondary;
            border: 1px solid %strokeDefault;
            border-radius: %radPillpx;
            padding: 5px 12px;
            font-size: 12px;
            font-weight: 700;
            letter-spacing: 0.2px;
        }
        QLabel#AiStatus[state="streaming"] {
            background: %accentGhost;
            color: %txtOnAccentGhost;
            border-color: %accentGhostBorder;
        }
        QLabel#AiStatus[state="error"] {
            background: %dangerGhost;
            color: %dangerFg;
            border-color: %dangerBorder;
        }
        QLabel#AiStatus[state="ok"] {
            background: %successGhost;
            color: %successFg;
            border-color: %successBorder;
        }
        QLabel#aiCardTitle { color: %txtPrimary; font-size: %subtitlepx; font-weight: 800; }
        QLabel#aiCardHint  { color: %txtSecondary; font-size: 12px; }
        QLabel#aiSectionKicker {
            color: %accent; font-size: 11px; font-weight: 800;
            letter-spacing: 1.0px; text-transform: uppercase;
        }
        QLabel#aiFieldLabel { color: %txtSecondary; font-size: 12px; font-weight: 700; }

        /* Inputs */
        QFrame#aiSidebarCard QLineEdit,
        QFrame#aiSidebarCard QComboBox {
            background: %surfaceSubtle;
            border: 1px solid %strokeDefault;
            border-radius: %radSmpx;
            padding: 6px 10px;
            color: %txtPrimary;
            selection-background-color: %accentGhost;
        }
        QFrame#aiSidebarCard QLineEdit:focus,
        QFrame#aiSidebarCard QComboBox:focus,
        QFrame#aiSidebarCard QLineEdit:hover,
        QFrame#aiSidebarCard QComboBox:hover {
            border-color: %accent;
            background: %surfaceCard;
        }

        /* Chat surfaces */
        QTextEdit#ChatInput {
            background: %surfaceCard;
            color: %txtPrimary;
            border: 1px solid %strokeDefault;
            border-radius: %radMdpx;
            padding: 8px 10px;
            selection-background-color: %accentGhost;
        }
        QTextEdit#ChatInput:focus { border-color: %accent; }
        QListView#AiChatList {
            background: %surfaceCard;
            color: %txtPrimary;
            border: 1px solid %strokeDefault;
            border-radius: %radMdpx;
            padding: 4px;
        }
        QListView#AiChatList::item { border: none; padding: 0px; }
        QListView#AiChatList::item:selected { background: transparent; }
        QAbstractItemView#AiChatList { background: %surfaceCard; }
        QAbstractItemView#AiChatList::viewport { background: %surfaceCard; }
        QTextBrowser#AiChatHistory {
            background: %surfaceCard;
            color: %txtPrimary;
            border: 1px solid %strokeDefault;
            border-radius: %radMdpx;
            padding: 6px 4px;
        }
        QTextBrowser#AiChatHistory::viewport { background: %surfaceCard; }
        QTextEdit#AiEvidence {
            background: %surfaceSubtle;
            border: 1px solid %strokeDefault;
            border-radius: %radMdpx;
            color: %txtPrimary;
            font-family: %monoFont;
            font-size: 12px;
            padding: 6px 8px;
        }

        /* Theme toggle (sun/moon) */
        QPushButton#aiThemeToggle {
            background: %surfaceSubtle;
            border: 1px solid %strokeDefault;
            border-radius: %radPillpx;
            padding: 4px 12px;
            color: %txtSecondary;
            font-size: 12px;
            font-weight: 600;
            min-width: 64px;
        }
        QPushButton#aiThemeToggle:hover {
            background: %surfaceMuted;
            border-color: %strokeHover;
            color: %txtPrimary;
        }
        QPushButton#aiThemeToggle:pressed {
            background: %surfaceMuted;
        }

        /* Right rail tab widget */
        QTabWidget#aiRightRail::pane {
            border: 1px solid %strokeDefault;
            border-radius: %radLgpx;
            background: %surfaceCard;
            top: -1px;
        }
        QTabWidget#aiRightRail QTabBar::tab {
            background: transparent;
            color: %txtSecondary;
            padding: 8px 18px;
            margin-right: 4px;
            border: 1px solid transparent;
            border-top-left-radius: %radSmpx;
            border-top-right-radius: %radSmpx;
            font-size: 12px;
            font-weight: 600;
            min-width: 72px;
        }
        QTabWidget#aiRightRail QTabBar::tab:hover {
            background: %surfaceMuted;
            color: %txtPrimary;
        }
        QTabWidget#aiRightRail QTabBar::tab:selected {
            background: %surfaceCard;
            color: %accent;
            border: 1px solid %strokeDefault;
            border-bottom-color: %surfaceCard;
        }

        /* Evidence + tool call panel items */
        QFrame#aiEvidenceItem {
            background: %surfaceCard;
            border: 1px solid %strokeDefault;
            border-left: 3px solid %accent;
            border-radius: %radSmpx;
            padding: 8px 10px;
        }
        QFrame#aiToolCallItem {
            background: %surfaceSubtle;
            border: 1px solid %strokeDefault;
            border-left: 3px solid %accent;
            border-radius: %radSmpx;
            padding: 8px 10px;
        }
        QLabel#aiToolCallName {
            font-family: %monoFont;
            font-size: 12px;
            font-weight: 700;
            color: %txtPrimary;
        }
        QLabel#aiToolCallMeta {
            font-size: 11px;
            color: %txtTertiary;
        }

        /* Buttons */
        QPushButton#aiPrimaryButton,
        QPushButton#aiSendButton,
        QPushButton#aiTestToolButton {
            background: %accent;
            color: %txtOnAccent;
            border: 1px solid %accent;
            border-radius: %radSmpx;
            padding: 8px 18px;
            font-weight: 800;
            letter-spacing: 0.2px;
        }
        QPushButton#aiPrimaryButton:hover,
        QPushButton#aiSendButton:hover,
        QPushButton#aiTestToolButton:hover {
            background: %accentHover; border-color: %accentHover;
        }
        QPushButton#aiPrimaryButton:pressed,
        QPushButton#aiSendButton:pressed,
        QPushButton#aiTestToolButton:pressed {
            background: %accentPressed; border-color: %accentPressed;
        }
        QPushButton#aiPrimaryButton:disabled,
        QPushButton#aiSendButton:disabled,
        QPushButton#aiTestToolButton:disabled {
            background: %surfaceMuted; color: %txtMuted; border-color: %strokeDefault;
        }
        QPushButton#aiGhostButton {
            background: %surfaceCard;
            border: 1px solid %strokeDefault;
            border-radius: %radSmpx;
            padding: 7px 14px;
            color: %txtSecondary;
            font-weight: 600;
        }
        QPushButton#aiGhostButton:hover {
            background: %surfaceMuted;
            color: %txtPrimary;
            border-color: %accent;
        }
        QPushButton#aiGhostButton:pressed {
            background: %surfaceMuted;
        }

        /* List widgets viewports */
        QListWidget { background: %surfaceCard; color: %txtPrimary; }
        QListWidget::viewport { background: %surfaceCard; }
        QListView { background: %surfaceCard; color: %txtPrimary; }
        QListView::viewport { background: %surfaceCard; }

        /* Tab bar background */
        QTabBar { background: %surfaceBase; }
        QTabBar::tab { background: %surfaceCard; color: %txtSecondary; }

        /* Generic frame & widget defaults for AI tab */
        QWidget#aiAnalysisRoot QFrame { background: %surfaceCard; color: %txtPrimary; }
        QWidget#aiAnalysisRoot QLabel { color: %txtPrimary; background: transparent; }
        QWidget#aiAnalysisRoot QScrollArea { background: %surfaceCard; }
        QWidget#aiAnalysisRoot QScrollArea::viewport { background: %surfaceCard; }

        /* Scrollbar styling */
        QScrollBar:vertical {
            background: %surfaceBase;
            width: 12px;
            border: none;
        }
        QScrollBar::handle:vertical {
            background: %strokeDefault;
            border-radius: 6px;
            min-height: 20px;
            margin: 2px;
        }
        QScrollBar::handle:vertical:hover {
            background: %strokeHover;
        }
        QScrollBar:horizontal {
            background: %surfaceBase;
            height: 12px;
            border: none;
        }
        QScrollBar::handle:horizontal {
            background: %strokeDefault;
            border-radius: 6px;
            min-width: 20px;
            margin: 2px;
        }
        QScrollBar::handle:horizontal:hover {
            background: %strokeHover;
        }
        QScrollBar::add-line, QScrollBar::sub-line { border: none; background: none; }
    )")
        .replace("%pageBg",        c.pageBg)
        .replace("%surfaceBase",   c.surfaceBase)
        .replace("%surfaceCard",   c.surfaceCard)
        .replace("%surfaceSubtle", c.surfaceSubtle)
        .replace("%surfaceMuted",  c.surfaceMuted)
        .replace("%strokeDefault", c.strokeDefault)
        .replace("%strokeHover",   c.strokeHover)
        .replace("%accentGhostBorder", c.accentGhostBorder)
        .replace("%accentGhost",   c.accentGhost)
        .replace("%accentPressed", c.accentPressed)
        .replace("%accentHover",   c.accentHover)
        .replace("%accent",        c.accent)
        .replace("%txtOnAccentGhost", c.txtOnAccentGhost)
        .replace("%txtOnAccent",  c.txtOnAccent)
        .replace("%txtPrimary",   c.txtPrimary)
        .replace("%txtSecondary", c.txtSecondary)
        .replace("%txtTertiary",  c.txtTertiary)
        .replace("%txtMuted",     c.txtMuted)
        .replace("%dangerGhost",  c.dangerGhost)
        .replace("%dangerBorder", c.dangerBorder)
        .replace("%dangerFg",     c.dangerFg)
        .replace("%successGhost", c.successGhost)
        .replace("%successBorder",c.successBorder)
        .replace("%successFg",    c.successFg)
        .replace("%monoFont", t::font::monoFamily)
        .replace("%heropx",     QString::number(t::font::hero) + "px")
        .replace("%subtitlepx", QString::number(t::font::subtitle) + "px")
        .replace("%bodypx",     QString::number(t::font::body) + "px")
        .replace("%radSmpx",   QString::number(t::radius::sm) + "px")
        .replace("%radMdpx",   QString::number(t::radius::md) + "px")
        .replace("%radLgpx",   QString::number(t::radius::lg) + "px")
        .replace("%radPillpx", QString::number(t::radius::pill) + "px");
}

} // namespace nccs::theme
