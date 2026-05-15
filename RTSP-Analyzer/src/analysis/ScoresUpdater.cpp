#include "ScoresUpdater.h"

#include <QColor>
#include <QHeaderView>

#include "analysis/CodecScorer.h"
#include "analysis/ComplianceScorer.h"
#include "analysis/RTSPAnalyzerThread.h"
#include "analysis/StandardsComplianceMatrix.h"
#include "analysis/TransportHealthScorer.h"

namespace nccs {

namespace {

void evaluateScoreCategory(double overallScore, QString* category, QString* color)
{
    QString resolvedCategory = "Critical";
    QString resolvedColor = "#D13438";
    if (overallScore >= 90.0) {
        resolvedCategory = "Excellent";
        resolvedColor = "#107C10";
    } else if (overallScore >= 75.0) {
        resolvedCategory = "Good";
        resolvedColor = "#D97706";
    } else if (overallScore >= 60.0) {
        resolvedCategory = "Fair";
        resolvedColor = "#0078D4";
    }

    if (category) {
        *category = resolvedCategory;
    }
    if (color) {
        *color = resolvedColor;
    }
}

} // namespace

AssessmentSnapshot buildAssessmentSnapshot(const ScoresContext& ctx)
{
    AssessmentSnapshot snapshot;
    if (!ctx.analyzer || !ctx.complianceScorer || !ctx.transportScorer || !ctx.codecScorer) {
        evaluateScoreCategory(snapshot.overallScore, &snapshot.category, &snapshot.categoryColor);
        return snapshot;
    }

    const QVector<SignalingRecord> signalingRecords = ctx.analyzer->getSignalingRecords();
    const QVector<Anomaly> anomalies = ctx.analyzer->getAnomalies();
    SDPInfo sdpInfo = ctx.lastSdpInfo ? *ctx.lastSdpInfo : ctx.analyzer->getSDPInfo();

    snapshot.compliance = ctx.complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies);
    snapshot.transport = ctx.transportScorer->calculateScore(ctx.qosSamples ? *ctx.qosSamples : QVector<RTPStats>());
    snapshot.codec = ctx.codecScorer->calculateScore(
        ctx.gopHistory ? *ctx.gopHistory : QVector<NALUInfo>(),
        ctx.analyzer->getGopMetrics(),
        sdpInfo);

    snapshot.overallScore = (snapshot.compliance.overallScore + snapshot.transport.overallScore + snapshot.codec.overallScore) / 3.0;
    evaluateScoreCategory(snapshot.overallScore, &snapshot.category, &snapshot.categoryColor);

    ComplianceMatrixContext matrixCtx;
    matrixCtx.signalingRecords = signalingRecords;
    matrixCtx.anomalies = anomalies;
    matrixCtx.sdpInfo = sdpInfo;
    matrixCtx.qosSamples = ctx.qosSamples ? *ctx.qosSamples : QVector<RTPStats>();
    matrixCtx.gopHistory = ctx.gopHistory ? *ctx.gopHistory : QVector<NALUInfo>();
    matrixCtx.gopMetrics = ctx.analyzer->getGopMetrics();
    matrixCtx.compliance = snapshot.compliance;
    matrixCtx.transport = snapshot.transport;
    matrixCtx.codec = snapshot.codec;
    snapshot.matrixRows = buildComplianceMatrix(matrixCtx);

    return snapshot;
}

void applyAssessmentSnapshot(const ScoresContext& ctx, const AssessmentSnapshot& snapshot)
{
    if (!ctx.analyzer || !ctx.complianceScorer || !ctx.transportScorer || !ctx.codecScorer) {
        return;
    }

    if (ctx.overallScoreLabel) {
        ctx.overallScoreLabel->setText(QString::number(snapshot.overallScore, 'f', 1));
        ctx.overallScoreLabel->setStyleSheet(QString("font-size: 64px; font-weight: 900; color: %1;").arg(snapshot.categoryColor));
    }
    if (ctx.scoreCategoryLabel) {
        ctx.scoreCategoryLabel->setText(snapshot.category);
        ctx.scoreCategoryLabel->setStyleSheet(QString(
            "font-size: 16px; font-weight: bold; color: %1; "
            "padding: 5px; background: rgba(0,0,0,0.05); border-radius: 4px;").arg(snapshot.categoryColor));
    }
    if (ctx.transportScoreLabel) {
        ctx.transportScoreLabel->setText(QString("%1 / 100").arg(snapshot.transport.overallScore, 0, 'f', 1));
    }
    if (ctx.codecScoreLabel) {
        ctx.codecScoreLabel->setText(QString("%1 / 100").arg(snapshot.codec.overallScore, 0, 'f', 1));
    }
    if (ctx.complianceScoreLabel) {
        ctx.complianceScoreLabel->setText(QString("%1 / 100").arg(snapshot.compliance.overallScore, 0, 'f', 1));
    }

    if (!ctx.complianceTable) {
        return;
    }

    ctx.complianceTable->setRowCount(0);
    ctx.complianceTable->setUpdatesEnabled(false);

    for (const auto& rowData : snapshot.matrixRows) {
        const int row = ctx.complianceTable->rowCount();
        ctx.complianceTable->insertRow(row);

        auto* statusItem = new QTableWidgetItem(rowData.failed ? "FAIL" : "PASS");
        statusItem->setTextAlignment(Qt::AlignCenter);
        statusItem->setForeground(rowData.failed ? QColor("#D13438") : QColor("#107C10"));

        QColor background = QColor("#F0F7FF");
        if (rowData.dimension == "Transport") {
            background = QColor("#F0FFF4");
        } else if (rowData.dimension == "Codec") {
            background = QColor("#F9F0FF");
        } else if (rowData.dimension == "SDP") {
            background = QColor("#FFF9EB");
        } else if (rowData.dimension == "Audio") {
            background = QColor("#F5F3FF");
        }

        auto* dimensionItem = new QTableWidgetItem(rowData.dimension);
        auto* checkpointItem = new QTableWidgetItem(rowData.checkpoint);
        auto* standardItem = new QTableWidgetItem(rowData.standard);
        auto* evidenceItem = new QTableWidgetItem(rowData.evidence);
        evidenceItem->setToolTip(rowData.evidence);

        auto* scoreItem = new QTableWidgetItem(QString::number(rowData.score, 'f', 1));
        scoreItem->setTextAlignment(Qt::AlignCenter);

        ctx.complianceTable->setItem(row, 0, statusItem);
        ctx.complianceTable->setItem(row, 1, dimensionItem);
        ctx.complianceTable->setItem(row, 2, checkpointItem);
        ctx.complianceTable->setItem(row, 3, standardItem);
        ctx.complianceTable->setItem(row, 4, evidenceItem);
        ctx.complianceTable->setItem(row, 5, scoreItem);

        for (int col = 0; col < 6; ++col) {
            if (auto* item = ctx.complianceTable->item(row, col)) {
                item->setBackground(background);
            }
        }
    }

    ctx.complianceTable->setWordWrap(true);
    ctx.complianceTable->resizeRowsToContents();
    if (ctx.complianceTable->horizontalHeader()) {
        ctx.complianceTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        ctx.complianceTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        ctx.complianceTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        ctx.complianceTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
        ctx.complianceTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
        ctx.complianceTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    }

    ctx.complianceTable->setUpdatesEnabled(true);
}

void updateScores(const ScoresContext& ctx)
{
    applyAssessmentSnapshot(ctx, buildAssessmentSnapshot(ctx));
}

} // namespace nccs
