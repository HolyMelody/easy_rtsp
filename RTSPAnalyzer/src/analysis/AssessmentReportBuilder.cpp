#include "analysis/AssessmentReportBuilder.h"

#include <algorithm>

namespace nccs {

namespace {

QString escapeMarkdownCell(QString text)
{
    text.replace('\r', ' ');
    text.replace('\n', ' ');
    text.replace('|', "\\|");
    return text.trimmed();
}

QString mapDeductionsToMarkdown(const QMap<QString, QString>& deductions)
{
    if (deductions.isEmpty()) {
        return "No deductions were recorded.\n";
    }

    QString section = "## Recommendations\n";
    QStringList keys = deductions.keys();
    std::sort(keys.begin(), keys.end());
    for (const QString& key : keys) {
        section += QString("- **%1**: %2\n")
            .arg(escapeMarkdownCell(key), escapeMarkdownCell(deductions.value(key)));
    }
    section += "\n";
    return section;
}

} // namespace

QString buildAssessmentRecommendationText(const QMap<QString, QString>& deductions)
{
    if (deductions.isEmpty()) {
        return "No deductions recorded.";
    }

    QString text = "RTSP Assessment Recommendations\n";
    QStringList keys = deductions.keys();
    std::sort(keys.begin(), keys.end());
    for (const QString& key : keys) {
        text += QString("- %1: %2\n").arg(key, deductions.value(key));
    }
    return text;
}

QString buildAssessmentReportMarkdown(const AssessmentReportInput& input)
{
    QString markdown;
    markdown += "# RTSP Assessment Report\n\n";
    markdown += QString("- Generated: %1\n").arg(input.generatedAt.toString(Qt::ISODate));
    markdown += QString("- Target URL: %1\n").arg(input.targetUrl.isEmpty() ? QString("unknown") : input.targetUrl);
    markdown += QString("- Overall score: %1 (%2)\n\n")
        .arg(QString::number(input.snapshot.overallScore, 'f', 1),
             input.snapshot.category);

    markdown += "## Dimension Summary\n";
    markdown += QString("- Signaling: %1 / 100\n").arg(QString::number(input.snapshot.compliance.overallScore, 'f', 1));
    markdown += QString("- Transport: %1 / 100\n").arg(QString::number(input.snapshot.transport.overallScore, 'f', 1));
    markdown += QString("- Codec: %1 / 100\n").arg(QString::number(input.snapshot.codec.overallScore, 'f', 1));
    markdown += QString("- Audio: %1 / 100\n\n").arg(input.snapshot.audio.hasAudioTrack
                                                      ? QString::number(input.snapshot.audio.overallScore, 'f', 1)
                                                      : QString("N/A"));

    markdown += "## Compliance Matrix\n";
    markdown += "| Status | Dimension | Checkpoint | Standard | Evidence | Score |\n";
    markdown += "|---|---|---|---|---|---|\n";
    for (const auto& row : input.snapshot.matrixRows) {
        markdown += QString("| %1 | %2 | %3 | %4 | %5 | %6 |\n")
            .arg(row.failed ? "FAIL" : "PASS",
                 escapeMarkdownCell(row.dimension),
                 escapeMarkdownCell(row.checkpoint),
                 escapeMarkdownCell(row.standard),
                 escapeMarkdownCell(row.evidence),
                 QString::number(row.score, 'f', 1));
    }
    markdown += "\n";

    markdown += mapDeductionsToMarkdown(input.deductions);
    return markdown;
}

} // namespace nccs

