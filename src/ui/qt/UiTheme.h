#pragma once

#include <QString>

class QLabel;

namespace nccs::theme {

QString deepToolbarStyle();
QString deepFilterBarStyle();
QString deepToggleButtonStyle();
QString deepExportButtonStyle();
QString deepProtocolTreeStyle();

QString metricLabelStyle(const QString& colorHex);
QString refreshLabelIdleStyle();
QString refreshLabelWarningStyle();
QString refreshLabelActiveStyle();

QString environmentOkStyle();
QString environmentBadStyle();

void applyMetricLabelStyle(QLabel* label, const QString& colorHex, const QString& extra = QString());

} // namespace nccs::theme

