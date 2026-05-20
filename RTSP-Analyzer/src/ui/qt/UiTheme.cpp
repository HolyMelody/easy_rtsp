#include "ui/qt/UiTheme.h"

#include <QLabel>

namespace nccs::theme {

QString deepToolbarStyle()
{
    return "background: #F9FAFB; border-bottom: 1px solid #E5E7EB; padding: 4px;";
}

QString deepFilterBarStyle()
{
    return "background: #F9FAFB; border-bottom: 1px solid #E5E7EB; padding: 4px;";
}

QString deepToggleButtonStyle()
{
    return "QPushButton { border: 1px solid #E5E7EB; padding: 6px 12px; border-radius: 6px; background: #FFFFFF; font-weight: 600; color: #4B5563; } "
           "QPushButton:hover { background: #F9FAFB; border-color: #D1D5DB; color: #111827; } "
           "QPushButton:checked { background: #EFF6FF; color: #2563EB; border-color: #BFDBFE; }";
}

QString deepExportButtonStyle()
{
    return "background: #2563EB; color: white; border: none; padding: 8px 18px; border-radius: 6px; font-weight: bold;";
}

QString deepProtocolTreeStyle()
{
    return "QTreeWidget { background: #FFFFFF; border: 1.5px solid #E5E7EB; border-radius: 8px; font-family: 'Consolas', monospace; font-size: 12px; color: #1F2937; padding: 6px; } "
           "QTreeWidget::item { padding: 6px; border-bottom: 1px solid #F3F4F6; } "
           "QTreeWidget::item:selected { background-color: #EFF6FF; color: #1D4ED8; }";
}

QString metricLabelStyle(const QString& colorHex)
{
    return QString("font-weight: bold; color: %1; font-size: 14px;").arg(colorHex);
}

QString refreshLabelIdleStyle()
{
    return "font-weight: bold; color: #9CA3AF;";
}

QString refreshLabelWarningStyle()
{
    return "color: #EF4444; font-weight: bold;";
}

QString refreshLabelActiveStyle()
{
    return "color: #3B82F6; font-weight: bold;";
}

QString environmentOkStyle()
{
    return "color: #10B981; font-weight: 700;";
}

QString environmentBadStyle()
{
    return "color: #EF4444; font-weight: 700;";
}

void applyMetricLabelStyle(QLabel* label, const QString& colorHex, const QString& extra)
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

QString modernTabWidgetStyle()
{
    return "QTabWidget::pane { border: none; background: transparent; } "
           "QTabBar::tab { background: transparent; padding: 8px 20px; color: #6B7280; font-weight: 600; border-bottom: 2.5px solid transparent; } "
           "QTabBar::tab:selected { color: #2563EB; font-weight: 700; border-bottom: 2.5px solid #2563EB; } "
           "QTabBar::tab:hover { color: #374151; }";
}

QString modernTableStyle()
{
    return "QTableWidget { background-color: #FFFFFF; border: 1.5px solid #E5E7EB; border-radius: 8px; gridline-color: transparent; } "
           "QHeaderView::section { background-color: #F9FAFB; border: none; border-bottom: 1px solid #E5E7EB; padding: 10px; font-weight: 700; color: #4B5563; } "
           "QTableWidget::item { padding: 8px; border-bottom: 1px solid #F3F4F6; } "
           "QTableWidget::item:selected { background-color: #EFF6FF; color: #1D4ED8; }";
}

QString modernCardStyle()
{
    return "background-color: #FFFFFF; border: 1.5px solid #E5E7EB; border-radius: 12px;";
}

QString metricPillStyle()
{
    return "background-color: #F3F4F6; border: none; border-radius: 14px;";
}

QString aiAnalysisPageStyle()
{
    return R"(
        QWidget#aiAnalysisRoot {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                                        stop:0 #F8FAFC, stop:1 #EEF2F7);
        }

        QFrame#aiHeroCard,
        QFrame#aiSidebarCard,
        QFrame#aiResultPanel,
        QFrame#aiInputBar {
            background: #FFFFFF;
            border: 1px solid #E2E8F0;
            border-radius: 16px;
        }

        QFrame#aiHeroCard {
            border-color: #DCE7F2;
        }

        QLabel#aiTitle {
            color: #0F172A;
            font-size: 24px;
            font-weight: 800;
            letter-spacing: 0.2px;
        }

        QLabel#aiSubtitle {
            color: #64748B;
            font-size: 13px;
        }

        QLabel#AiStatus {
            background: #EFF6FF;
            color: #1D4ED8;
            border: 1px solid #BFDBFE;
            border-radius: 14px;
            padding: 5px 12px;
            font-size: 12px;
            font-weight: 700;
        }

        QLabel#aiCardTitle {
            color: #0F172A;
            font-size: 14px;
            font-weight: 800;
        }

        QLabel#aiCardHint {
            color: #64748B;
            font-size: 12px;
        }

        QLabel#aiSectionKicker {
            color: #2563EB;
            font-size: 11px;
            font-weight: 800;
            letter-spacing: 1px;
            text-transform: uppercase;
        }

        QLabel#aiFieldLabel {
            color: #475569;
            font-size: 12px;
            font-weight: 700;
        }

        QTextEdit#ChatInput,
        QTextBrowser#AiChatHistory,
        QTextEdit#AiEvidence {
            background: #FFFFFF;
            color: #0F172A;
            border: none;
        }

        QTextEdit#AiEvidence {
            background: #F8FAFC;
            border: 1px solid #E2E8F0;
            border-radius: 12px;
            color: #334155;
            font-family: Consolas, "Fira Code", monospace;
            font-size: 12px;
        }

        QFrame#aiInputBar {
            border-color: #D9E2EC;
            padding: 2px;
        }

        QLineEdit,
        QComboBox {
            background: #FFFFFF;
            color: #0F172A;
            border: 1px solid #CBD5E1;
            border-radius: 10px;
            padding: 7px 11px;
            selection-background-color: #DBEAFE;
            selection-color: #0F172A;
        }

        QLineEdit:focus,
        QComboBox:focus {
            border: 1px solid #2563EB;
        }

        QPushButton {
            background: #FFFFFF;
            color: #334155;
            border: 1px solid #CBD5E1;
            border-radius: 10px;
            padding: 7px 14px;
            min-height: 34px;
            font-weight: 600;
        }

        QPushButton:hover {
            background: #F8FAFC;
            border-color: #94A3B8;
            color: #0F172A;
        }

        QPushButton#aiPrimaryButton,
        QPushButton#aiSendButton {
            background: #2563EB;
            color: #FFFFFF;
            border: 1px solid #2563EB;
            font-weight: 700;
        }

        QPushButton#aiPrimaryButton:hover,
        QPushButton#aiSendButton:hover {
            background: #1D4ED8;
            border-color: #1D4ED8;
        }

        QPushButton#aiGhostButton {
            background: #F8FAFC;
        }

        QPushButton#aiGhostButton:hover {
            background: #EEF2F7;
        }
    )";
}

} // namespace nccs::theme
