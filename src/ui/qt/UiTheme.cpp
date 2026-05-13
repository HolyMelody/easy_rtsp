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

} // namespace nccs::theme

