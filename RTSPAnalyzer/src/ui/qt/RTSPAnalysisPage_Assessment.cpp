#include "RTSPAnalysisPage.h"

#include <QClipboard>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QListWidgetItem>
#include <QTextStream>

#include "ModernMessageDialog.h"
#include "analysis/AssessmentReportBuilder.h"
#include "analysis/ScoresUpdater.h"
#include "infrastructure/EnvironmentChecker.h"
#include "ui/qt/UiTheme.h"

namespace nccs {

namespace {

QMap<QString, QString> collectDeductions(const QSet<QString>& keys, const QMap<QString, QString>& details)
{
    QMap<QString, QString> result;
    for (const auto& key : keys) {
        const QString detail = details.value(key);
        if (!detail.isEmpty()) {
            result.insert(key, detail);
        }
    }
    return result;
}

} // namespace

void RTSPAnalysisPage::updateEnvironmentStatus()
{
    const auto status = EnvironmentChecker::checkAll();
    const auto setLabel = [](QLabel* label, bool ok, const QString& okText, const QString& badText) {
        if (!label) {
            return;
        }
        label->setText(ok ? okText : badText);
        label->setStyleSheet(ok ? theme::environmentOkStyle() : theme::environmentBadStyle());
    };

    setLabel(m_tsharkStatusLabel, status.tsharkAvailable, "Available", "Missing");
    setLabel(m_npcapStatusLabel, status.npcapAvailable, "Available", "Missing");

    if (m_probeInlineSummaryLabel) {
        m_probeInlineSummaryLabel->setText(status.isAdmin
            ? "Admin privileges detected"
            : "Admin privileges are required for local capture");
    }
    if (m_probeInlineSummaryLabel && !status.isAdmin) {
        m_probeInlineSummaryLabel->setText("Admin privileges required for backend capture");
    }
}

void RTSPAnalysisPage::setDeductions(const QMap<QString, QString>& activeDeductions)
{
    if (!m_deductionList) {
        return;
    }

    for (auto it = activeDeductions.begin(); it != activeDeductions.end(); ++it) {
        m_historicalDeductionKeys.insert(it.key());
        m_historicalDeductionDetails[it.key()] = it.value();
    }

    m_deductionList->setUpdatesEnabled(false);
    m_deductionList->clear();
    if (m_historicalDeductionKeys.isEmpty()) {
        m_deductionList->addItem("No active deductions.");
        m_deductionList->setUpdatesEnabled(true);
        return;
    }

    QStringList allKeys = m_historicalDeductionKeys.values();
    allKeys.sort();
    for (const QString& key : allKeys) {
        const bool active = activeDeductions.contains(key);
        const QString& detail = m_historicalDeductionDetails[key];
        QString text;
        text.reserve(key.size() + detail.size() + 16);
        text = key + ": " + detail;
        if (!active) {
            text += " (history)";
        }
        auto* item = new QListWidgetItem(text, m_deductionList);
        item->setForeground(active ? QColor("#D13438") : QColor("#8E8E93"));
        if (active) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
    }
    m_deductionList->setUpdatesEnabled(true);
}

void RTSPAnalysisPage::copyDeductionsToClipboard()
{
    QMap<QString, QString> deductions = collectDeductions(m_historicalDeductionKeys, m_historicalDeductionDetails);
    if (deductions.isEmpty()) {
        ScoresContext ctx;
        ctx.analyzer = m_analyzer;
        ctx.complianceScorer = m_complianceScorer.get();
        ctx.transportScorer = m_transportScorer.get();
        ctx.codecScorer = m_codecScorer.get();
        ctx.complianceTable = m_complianceTable;
        ctx.overallScoreLabel = m_overallScoreLabel;
        ctx.scoreCategoryLabel = m_scoreCategoryLabel;
        ctx.transportScoreLabel = m_transportScoreLabel;
        ctx.codecScoreLabel = m_codecScoreLabel;
        ctx.complianceScoreLabel = m_complianceScoreLabel;
        ctx.audioScoreLabel = m_audioScoreLabel;
        ctx.qosSamples = &m_sessionStore.qosSamples();
        ctx.gopHistory = &m_sessionStore.naluHistory();
        ctx.lastSdpInfo = &m_lastSdpInfo;
        ctx.audioStreamInfo = &m_currentAudioStreamInfo;
        AudioVideoSyncMetrics audioSyncMetrics;
        if (m_analyzer && m_analyzer->getAudioVideoSyncAnalyzer()) {
            audioSyncMetrics = m_analyzer->getAudioVideoSyncAnalyzer()->getCurrentMetrics();
            ctx.audioSyncMetrics = &audioSyncMetrics;
        }
        const AssessmentSnapshot snapshot = buildAssessmentSnapshot(ctx);
        deductions = snapshot.compliance.deductionDetails;
    }

    QGuiApplication::clipboard()->setText(buildAssessmentRecommendationText(deductions));
    ModernMessageDialog::showInfo(this, "Copied", "Recommendations copied to the clipboard.");
}

void RTSPAnalysisPage::exportDashboardMarkdown()
{
    const QString filePath = QFileDialog::getSaveFileName(
        this,
        "Export Assessment Report",
        QString("rtsp_assessment_%1.md").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "Markdown Files (*.md)");

    if (filePath.isEmpty()) {
        return;
    }

    ScoresContext ctx;
    ctx.analyzer = m_analyzer;
    ctx.complianceScorer = m_complianceScorer.get();
    ctx.transportScorer = m_transportScorer.get();
    ctx.codecScorer = m_codecScorer.get();
    ctx.complianceTable = m_complianceTable;
    ctx.overallScoreLabel = m_overallScoreLabel;
    ctx.scoreCategoryLabel = m_scoreCategoryLabel;
    ctx.transportScoreLabel = m_transportScoreLabel;
    ctx.codecScoreLabel = m_codecScoreLabel;
    ctx.complianceScoreLabel = m_complianceScoreLabel;
    ctx.audioScoreLabel = m_audioScoreLabel;
    ctx.qosSamples = &m_sessionStore.qosSamples();
    ctx.gopHistory = &m_sessionStore.naluHistory();
    ctx.lastSdpInfo = &m_lastSdpInfo;
    ctx.audioStreamInfo = &m_currentAudioStreamInfo;
    AudioVideoSyncMetrics audioSyncMetrics;
    if (m_analyzer && m_analyzer->getAudioVideoSyncAnalyzer()) {
        audioSyncMetrics = m_analyzer->getAudioVideoSyncAnalyzer()->getCurrentMetrics();
        ctx.audioSyncMetrics = &audioSyncMetrics;
    }
    const AssessmentSnapshot snapshot = buildAssessmentSnapshot(ctx);
    QMap<QString, QString> deductions = collectDeductions(m_historicalDeductionKeys, m_historicalDeductionDetails);
    for (auto it = snapshot.compliance.deductionDetails.begin(); it != snapshot.compliance.deductionDetails.end(); ++it) {
        deductions[it.key()] = it.value();
    }

    AssessmentReportInput reportInput;
    reportInput.targetUrl = m_urlInput ? m_urlInput->text() : QString("unknown");
    reportInput.snapshot = snapshot;
    reportInput.deductions = deductions;
    reportInput.generatedAt = QDateTime::currentDateTime();
    const QString markdown = buildAssessmentReportMarkdown(reportInput);

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        ModernMessageDialog::showError(this, "Export Failed", file.errorString());
        return;
    }
    QTextStream out(&file);
    out << markdown;
    file.close();
    ModernMessageDialog::showInfo(this, "Export Complete", QString("Assessment report saved to:\n%1").arg(filePath));
}

} // namespace nccs
