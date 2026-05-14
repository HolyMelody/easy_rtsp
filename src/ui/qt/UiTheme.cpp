#include "ui/qt/UiTheme.h"

#include <QLabel>

namespace nccs::theme {

QString deepToolbarStyle()
{
    return "background: #f8f9fa; border-bottom: 1px solid #dee2e6;";
}

QString deepFilterBarStyle()
{
    return "background: #f8f9fa; border-bottom: 1px solid #dee2e6;";
}

QString deepToggleButtonStyle()
{
    return "QPushButton { border: 1px solid #ccc; padding: 6px; border-radius: 4px; background: #fff; font-weight: bold; } "
           "QPushButton:checked { background: #0078d4; color: white; }";
}

QString deepExportButtonStyle()
{
    return "background: #6c757d; color: white; border: none; padding: 8px 18px; border-radius: 4px; font-weight: bold;";
}

QString deepProtocolTreeStyle()
{
    return "QTreeWidget { background: white; font-family: 'Consolas'; }";
}

QString metricLabelStyle(const QString& colorHex)
{
    return QString("font-weight: bold; color: %1; font-size: 14px;").arg(colorHex);
}

QString refreshLabelIdleStyle()
{
    return "font-weight: bold; color: #666;";
}

QString refreshLabelWarningStyle()
{
    return "color: #FF3B30; font-weight: bold;";
}

QString refreshLabelActiveStyle()
{
    return "color: #007AFF; font-weight: bold;";
}

QString environmentOkStyle()
{
    return "color:#107C10;font-weight:600;";
}

QString environmentBadStyle()
{
    return "color:#D13438;font-weight:600;";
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
           "QTabBar::tab { background: transparent; padding: 8px 20px; color: #6B7280; font-weight: 500; border-bottom: 2px solid transparent; } "
           "QTabBar::tab:selected { color: #111827; font-weight: 700; border-bottom: 2px solid #0F6CBD; } "
           "QTabBar::tab:hover { color: #111827; }";
}

QString modernTableStyle()
{
    return "QTableWidget { background-color: #FFFFFF; border: 1px solid #E5E7EB; border-radius: 8px; gridline-color: transparent; } "
           "QHeaderView::section { background-color: #F9FAFB; border: none; border-bottom: 1px solid #E5E7EB; padding: 10px; font-weight: 600; color: #6B7280; } "
           "QTableWidget::item { padding: 8px; border-bottom: 1px solid #F3F4F6; } "
           "QTableWidget::item:selected { background-color: #EFF6FF; color: #111827; }";
}

QString modernCardStyle()
{
    return "background-color: #FFFFFF; border: 1px solid #E5E7EB; border-radius: 8px;";
}

QString metricPillStyle()
{
    return "background-color: #F3F4F6; border: none; border-radius: 12px;";
}

} // namespace nccs::theme

