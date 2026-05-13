#include "ScoresUpdater.h"

#include <QColor>
#include <QHeaderView>

#include "analysis/CodecScorer.h"
#include "analysis/ComplianceScorer.h"
#include "analysis/RTSPAnalyzerThread.h"
#include "analysis/StandardsComplianceMatrix.h"
#include "analysis/TransportHealthScorer.h"

namespace nccs {

void updateScores(const ScoresContext& ctx)
{
    if (!ctx.analyzer || !ctx.complianceScorer || !ctx.transportScorer || !ctx.codecScorer) {
        return;
    }

    const QVector<SignalingRecord> signalingRecords = ctx.analyzer->getSignalingRecords();
    const QVector<Anomaly> anomalies = ctx.analyzer->getAnomalies();
    SDPInfo sdpInfo = ctx.lastSdpInfo ? *ctx.lastSdpInfo : ctx.analyzer->getSDPInfo();

    const ComplianceScore compliance = ctx.complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies);
    const TransportHealthScore transport = ctx.transportScorer->calculateScore(ctx.qosSamples ? *ctx.qosSamples : QVector<RTPStats>());
    const CodecScore codec = ctx.codecScorer->calculateScore(
        ctx.gopHistory ? *ctx.gopHistory : QVector<NALUInfo>(),
        ctx.analyzer->getGopMetrics(),
        sdpInfo);

    const double overallScore = (compliance.overallScore + transport.overallScore + codec.overallScore) / 3.0;

    QString category = "Critical";
    QString color = "#D13438";
    if (overallScore >= 90.0) {
        category = "Excellent";
        color = "#107C10";
    } else if (overallScore >= 75.0) {
        category = "Good";
        color = "#D97706";
    } else if (overallScore >= 60.0) {
        category = "Fair";
        color = "#0078D4";
    }

    if (ctx.overallScoreLabel) {
        ctx.overallScoreLabel->setText(QString::number(overallScore, 'f', 1));
        ctx.overallScoreLabel->setStyleSheet(QString("font-size: 64px; font-weight: 900; color: %1;").arg(color));
    }
    if (ctx.scoreCategoryLabel) {
        ctx.scoreCategoryLabel->setText(category);
        ctx.scoreCategoryLabel->setStyleSheet(QString(
            "font-size: 16px; font-weight: bold; color: %1; "
            "padding: 5px; background: rgba(0,0,0,0.05); border-radius: 4px;").arg(color));
    }
    if (ctx.transportScoreLabel) {
        ctx.transportScoreLabel->setText(QString("%1 / 100").arg(transport.overallScore, 0, 'f', 1));
    }
    if (ctx.codecScoreLabel) {
        ctx.codecScoreLabel->setText(QString("%1 / 100").arg(codec.overallScore, 0, 'f', 1));
    }
    if (ctx.complianceScoreLabel) {
        ctx.complianceScoreLabel->setText(QString("%1 / 100").arg(compliance.overallScore, 0, 'f', 1));
    }

    if (!ctx.complianceTable) {
        return;
    }

    ctx.complianceTable->setRowCount(0);
    ctx.complianceTable->setUpdatesEnabled(false);

    ComplianceMatrixContext matrixCtx;
    matrixCtx.signalingRecords = signalingRecords;
    matrixCtx.anomalies = anomalies;
    matrixCtx.sdpInfo = sdpInfo;
    matrixCtx.qosSamples = ctx.qosSamples ? *ctx.qosSamples : QVector<RTPStats>();
    matrixCtx.gopHistory = ctx.gopHistory ? *ctx.gopHistory : QVector<NALUInfo>();
    matrixCtx.gopMetrics = ctx.analyzer->getGopMetrics();
    matrixCtx.compliance = compliance;
    matrixCtx.transport = transport;
    matrixCtx.codec = codec;

    const QVector<ComplianceMatrixRow> rows = buildComplianceMatrix(matrixCtx);
    for (const auto& rowData : rows) {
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

} // namespace nccs
