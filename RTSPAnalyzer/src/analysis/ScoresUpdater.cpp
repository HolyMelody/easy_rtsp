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

AudioScore buildAudioScore(const ScoresContext& ctx,
                           const QVector<RTPStats>& qosSamples,
                           const AudioStreamInfo* streamInfo,
                           const AudioVideoSyncMetrics* syncMetrics)
{
    Q_UNUSED(ctx);
    AudioScore score;
    score.hasAudioTrack = streamInfo && !streamInfo->codec.isEmpty() && streamInfo->codec != "No audio stream";

    if (!score.hasAudioTrack) {
        score.overallScore = 0.0;
        return score;
    }

    const RTPStats latestStats = qosSamples.isEmpty() ? RTPStats() : qosSamples.last();
    const bool hasRuntimeStats = streamInfo && (
        streamInfo->packetsReceived > 0 ||
        streamInfo->packetsLost > 0 ||
        streamInfo->silenceFrames > 0 ||
        streamInfo->averageJitterMs > 0.0 ||
        streamInfo->firstRtpTimestampUs >= 0 ||
        streamInfo->firstRealTimeUs >= 0 ||
        streamInfo->lastSeqNum > 0);

    score.hasRuntimeMetrics = hasRuntimeStats;
    score.packetLossRate = latestStats.totalPackets > 0
        ? (static_cast<double>(latestStats.lostPackets) * 100.0 / static_cast<double>(latestStats.totalPackets))
        : 0.0;
    score.jitterMs = streamInfo ? streamInfo->averageJitterMs : 0.0;
    score.delayMs = syncMetrics ? qRound64(syncMetrics->videoToAudioDelayMs) : 0;
    score.decodedFrames = streamInfo ? streamInfo->sinkWrites : 0;
    score.droppedBytes = streamInfo ? streamInfo->droppedBytes : 0;
    score.backpressureEvents = streamInfo ? streamInfo->backpressureEvents : 0;

    const double continuityPenalty = (score.droppedBytes > 0 ? 20.0 : 0.0)
        + (score.backpressureEvents > 0 ? qMin(20.0, static_cast<double>(score.backpressureEvents) * 2.0) : 0.0)
        + (streamInfo && streamInfo->silenceFrames > 0 ? qMin(15.0, static_cast<double>(streamInfo->silenceFrames) * 1.5) : 0.0);
    score.continuity = std::max(0.0, 100.0 - continuityPenalty);

    double streamIntegrity = 100.0;
    if (score.packetLossRate > 0.1) {
        if (score.packetLossRate <= 1.0) {
            streamIntegrity -= (score.packetLossRate - 0.1) * 8.0;
        } else if (score.packetLossRate <= 3.0) {
            streamIntegrity -= 7.2 + (score.packetLossRate - 1.0) * 12.0;
        } else {
            streamIntegrity -= 31.2 + (score.packetLossRate - 3.0) * 15.0;
        }
    }
    if (score.jitterMs > 10.0) {
        streamIntegrity -= qMin(25.0, (score.jitterMs - 10.0) * 0.5);
    }
    if (!hasRuntimeStats) {
        streamIntegrity = 70.0;
    }
    score.streamIntegrity = std::max(0.0, streamIntegrity);

    double syncAlignment = 100.0;
    const double absDelay = std::abs(static_cast<double>(score.delayMs));
    if (absDelay > 100.0) {
        if (absDelay <= 300.0) {
            syncAlignment -= (absDelay - 100.0) * 0.25;
        } else {
            syncAlignment -= 50.0 + (absDelay - 300.0) * 0.35;
        }
    }
    if (syncMetrics) {
        if (syncMetrics->status == SyncStatus::SEVERE_DESYNC) {
            syncAlignment -= 25.0;
        } else if (syncMetrics->status == SyncStatus::MILD_DESYNC) {
            syncAlignment -= 10.0;
        }
        if (!syncMetrics->secondaryIssues.isEmpty()) {
            syncAlignment -= qMin(10.0, static_cast<double>(syncMetrics->secondaryIssues.size()) * 2.0);
        }
    }
    score.syncAlignment = std::max(0.0, syncAlignment);

    score.overallScore = (score.streamIntegrity * 0.45)
        + (score.syncAlignment * 0.35)
        + (score.continuity * 0.20);
    if (!score.hasRuntimeMetrics) {
        score.overallScore *= 0.85;
    }
    score.overallScore = std::max(0.0, std::min(100.0, score.overallScore));
    return score;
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
    snapshot.audio = buildAudioScore(ctx,
                                     ctx.qosSamples ? *ctx.qosSamples : QVector<RTPStats>(),
                                     ctx.audioStreamInfo,
                                     ctx.audioSyncMetrics);

    const int dimensionCount = snapshot.audio.hasAudioTrack ? 4 : 3;
    snapshot.overallScore = snapshot.audio.hasAudioTrack
        ? (snapshot.compliance.overallScore + snapshot.transport.overallScore + snapshot.codec.overallScore + snapshot.audio.overallScore) / 4.0
        : (snapshot.compliance.overallScore + snapshot.transport.overallScore + snapshot.codec.overallScore) / 3.0;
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
    if (snapshot.audio.hasAudioTrack) {
        snapshot.matrixRows.push_back({
            "Audio",
            "Audio runtime continuity",
            "Audio packet continuity and sink backpressure should stay stable",
            QString("loss=%1%% jitter=%2 ms delay=%3 ms dropped=%4 backpressure=%5")
                .arg(QString::number(snapshot.audio.packetLossRate, 'f', 2))
                .arg(QString::number(snapshot.audio.jitterMs, 'f', 2))
                .arg(QString::number(static_cast<double>(snapshot.audio.delayMs), 'f', 0))
                .arg(QString::number(snapshot.audio.droppedBytes))
                .arg(QString::number(snapshot.audio.backpressureEvents)),
            snapshot.audio.overallScore,
            snapshot.audio.overallScore < 80.0
        });
    }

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
    if (ctx.audioScoreLabel) {
        if (snapshot.audio.hasAudioTrack) {
            ctx.audioScoreLabel->setText(QString("%1 / 100").arg(snapshot.audio.overallScore, 0, 'f', 1));
        } else {
            ctx.audioScoreLabel->setText("N/A");
        }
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
