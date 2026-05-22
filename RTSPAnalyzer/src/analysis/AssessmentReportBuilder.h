#pragma once

#include <QDateTime>
#include <QMap>
#include <QString>

#include "analysis/ScoresUpdater.h"

namespace nccs {

struct AssessmentReportInput {
    QString targetUrl;
    AssessmentSnapshot snapshot;
    QMap<QString, QString> deductions;
    QDateTime generatedAt = QDateTime::currentDateTime();
};

QString buildAssessmentReportMarkdown(const AssessmentReportInput& input);
QString buildAssessmentRecommendationText(const QMap<QString, QString>& deductions);

} // namespace nccs

