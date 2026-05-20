#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QCryptographicHash>
#include <QHeaderView>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStringList>
#include <QTextCursor>
#include <QTextStream>
#include <QTimer>

#include "ModernMessageDialog.h"
#include "analysis/GopUpdater.h"
#include "analysis/QoSUpdater.h"
#include "analysis/SDPTranslationHelper.h"
#include "analysis/ScoresUpdater.h"
#include "application/controllers/RTSPPlayerController.h"

namespace nccs {

namespace {

QString safeMethodLabel(const SignalingRecord& record)
{
    const QString method = record.method.trimmed().toUpper();
    if (method.isEmpty()) {
        return record.statusCode > 0 ? QString::number(record.statusCode) : QString("UNKNOWN");
    }
    if (method == "GET_PARAMETER") {
        return "KEEPALIVE / GET_PARAMETER";
    }
    if (method == "OPTIONS" && record.statusCode == 0 && record.rawBody.isEmpty()) {
        return "KEEPALIVE / OPTIONS";
    }
    return method;
}

QString rtspStateLabel(const SignalingRecord& record)
{
    const QString method = record.method.trimmed().toUpper();
    if (method == "GET_PARAMETER") return "keepalive";
    if (record.statusCode >= 400) return "error";
    if (method == "OPTIONS") return "waiting_for_describe_response";
    if (method == "DESCRIBE" && record.statusCode >= 200 && record.statusCode < 300) return "waiting_for_setup_response";
    if (method == "SETUP" && record.statusCode >= 200 && record.statusCode < 300) return "waiting_for_play_response";
    if (method == "PLAY" && record.statusCode >= 200 && record.statusCode < 300) return "waiting_for_first_rtp";
    return "active";
}

QString shortHash(const QByteArray& data)
{
    if (data.isEmpty()) return QString();
    return QString(QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex().left(8)).toUpper();
}

QString summarizeSpsPayload(const QByteArray& payload)
{
    if (payload.isEmpty()) return "payload unavailable";
    const MediaStreamInfo deep = NALUParser::parseSPS(payload);
    if (deep.width > 0 && deep.height > 0) {
        QStringList parts;
        parts << QString("%1x%2").arg(deep.width).arg(deep.height);
        if (!deep.profile.isEmpty()) parts << QString("profile %1").arg(deep.profile);
        if (!deep.level.isEmpty()) parts << QString("level %1").arg(deep.level);
        return parts.join(" | ");
    }
    return QString("payload %1 bytes").arg(payload.size());
}

QString displayProtocolBucket(const PacketSummary& packet)
{
    const QString proto = packet.protocol.trimmed().toUpper();
    if (packet.isKeepAlive) {
        return "RTSP";
    }
    if (proto.contains("RTSP")) {
        return "RTSP";
    }
    if (proto.contains("SDP")) {
        return "SDP";
    }
    if (proto.contains("RTCP")) {
        return "RTCP";
    }
    if (proto.contains("RTP")) {
        if (packet.hasSeqGap || packet.healthStatus != PacketSummary::HEALTHY) {
            return "RTP";
        }
        return packet.isKeyframe ? "RTP" : "data";
    }
    if (packet.naluType == 7 || packet.naluType == 8 || packet.naluType == 9) {
        return "data";
    }
    return proto.isEmpty() ? QString("Other") : proto;
}

bool isBenignShutdownError(const QString& error)
{
    const QString lowered = error.toLower();
    return lowered.contains("immediate exit requested")
        || lowered.contains("remote host closed the connection")
        || lowered.contains("operation canceled")
        || lowered.contains("operation cancelled")
        || lowered.contains("broken pipe")
        || lowered.contains("probe disconnected");
}

} // namespace

void RTSPAnalysisPage::updateLiveFingerprint(const SDPInfo& sdpInfo)
{
    if (!m_liveFingerprintText) {
        return;
    }

    const NALUInfo* live = nullptr;
    for (int i = m_gopHistory.size() - 1; i >= 0; --i) {
        const auto& n = m_gopHistory.at(i);
        if (n.type == NALUType::SPS || n.type == NALUType::VPS || n.type == NALUType::PPS) {
            live = &n;
            if (n.type == NALUType::SPS) {
                break;
            }
        }
    }

    QString liveFp;
    QString liveSummary = "waiting for in-stream SPS/PPS/VPS";
    QString state = "waiting";
    if (live) {
        liveFp = live->getFingerprint();
        liveSummary = summarizeSpsPayload(live->payload);
        if (m_lastLiveFingerprint.isEmpty()) state = "new";
        else if (m_lastLiveFingerprint == liveFp) state = "stable";
        else state = "changed";
    }

    QString matchedRef;
    QString refFp;
    QString refId;
    for (const auto& media : sdpInfo.mediaStreams) {
        QString b64;
        if (!media.spropParameterSets.isEmpty()) {
            b64 = media.spropParameterSets.split(',').value(0).trimmed();
        } else if (media.attributes.contains("sprop-sps")) {
            b64 = media.attributes.value("sprop-sps").trimmed();
        }
        if (b64.isEmpty()) continue;
        const QByteArray decoded = QByteArray::fromBase64(b64.toUtf8());
        if (decoded.isEmpty()) continue;
        refFp = shortHash(decoded);
        refId = media.controlUrl.isEmpty()
            ? QString("%1/pt%2").arg(media.mediaType, QString::number(media.payloadType))
            : media.controlUrl;
        if (!liveFp.isEmpty() && liveFp == refFp) {
            matchedRef = refId;
            break;
        }
    }

    m_lastLiveFingerprint = liveFp;
    m_lastLiveFingerprintSummary = QString("state=%1 live=%2 %3")
        .arg(state, liveFp.isEmpty() ? QString("n/a") : liveFp, liveSummary);
    if (!matchedRef.isEmpty()) {
        m_lastLiveFingerprintSummary += QString(" | matched_sdp=%1").arg(matchedRef);
    } else if (!refFp.isEmpty()) {
        m_lastLiveFingerprintSummary += QString(" | sdp_ref=%1").arg(refFp);
    }

    QStringList lines;
    lines << "Live SPS Fingerprint";
    lines << QString("Status: %1").arg(state);
    lines << QString("Live Fingerprint: %1").arg(liveFp.isEmpty() ? "waiting" : liveFp);
    lines << QString("Live Summary: %1").arg(liveSummary);
    lines << QString("SDP Match: %1").arg(matchedRef.isEmpty() ? "no exact match yet" : matchedRef);
    if (liveFp.isEmpty() && !refFp.isEmpty()) {
        lines << QString("SDP Reference: %1 (%2)").arg(refFp, refId);
    }
    m_liveFingerprintText->setPlainText(lines.join('\n'));
    markAiContextDirty();
}

void RTSPAnalysisPage::onSignalingRecordCaptured(const SignalingRecord& record)
{
    QString shadowEntry = QString("[%1] %2 %3 [%4]\n")
        .arg(record.timestampMs)
        .arg(record.direction)
        .arg(safeMethodLabel(record))
        .arg(rtspStateLabel(record));

    for (auto it = record.headers.begin(); it != record.headers.end(); ++it) {
        shadowEntry += QString("%1: %2\n").arg(it.key(), it.value());
    }
    if (!record.rawBody.isEmpty()) {
        shadowEntry += "\n" + QString::fromUtf8(record.rawBody) + "\n";
    }
    shadowEntry += "----------------------------------------\n";
    m_signalingShadowLog.append(shadowEntry);

    if (m_signalingTable) {
        addSignalingToTable(record);
    }
    if (m_sequenceDiagramWidget) {
        updateSequenceDiagram();
    }
    if (record.method.trimmed().compare("GET_PARAMETER", Qt::CaseInsensitive) == 0) {
        appendAiContextEvent("keepalive_event", "signaling",
                             QString("keepalive %1 %2ms").arg(record.direction, QString::number(record.latencyMs)),
                             record.statusCode >= 400 ? "warning" : "info");
    } else if (record.statusCode >= 400) {
        appendAiContextEvent("signaling_error", "signaling",
                             QString("%1 %2 -> %3").arg(record.direction, safeMethodLabel(record), QString::number(record.statusCode)),
                             "error");
    }
}

void RTSPAnalysisPage::onSignalingRecordSelected(const SignalingRecord& record)
{
    if (!m_packetManager || !m_expertModel || !m_packetTableView || !m_analysisTabs) {
        return;
    }

    const size_t count = m_packetManager->count();
    const double targetTime = record.timestampMs / 1000.0;
    uint64_t targetFrame = 0;
    for (size_t i = 0; i < count; ++i) {
        const PacketSummary packet = m_packetManager->getAt(i);
        if (packet.protocol != "RTSP") {
            continue;
        }
        if (qAbs(packet.timestamp - targetTime) > 0.5) {
            continue;
        }
        const bool match = record.statusCode > 0
            ? packet.info.contains(QString::number(record.statusCode))
            : packet.info.contains(record.method, Qt::CaseInsensitive);
        if (match) {
            targetFrame = packet.frameNumber;
            break;
        }
    }

    if (!targetFrame) {
        return;
    }

    const int tabIndex = getTabIndexByPriority(4);
    if (tabIndex >= 0) {
        m_analysisTabs->setCurrentIndex(tabIndex);
    }

    for (int row = 0; row < m_expertModel->rowCount(); ++row) {
        if (m_expertModel->getPacket(row).frameNumber == targetFrame) {
            const QModelIndex index = m_expertModel->index(row, 0);
            m_packetTableView->scrollTo(index, QAbstractItemView::PositionAtCenter);
            m_packetTableView->selectRow(row);
            m_packetTableView->setFocus();
            break;
        }
    }
}

void RTSPAnalysisPage::onAnomalyDetected(const QString& type, const QString& description)
{
    const QString timestamp = QDateTime::currentDateTime().toString(Qt::ISODate);
    m_anomalySnapshots.append(QString("### [%1]\n- Type: %2\n- Detail: %3\n").arg(timestamp, type, description));
    if (m_anomalySnapshots.size() > 20) {
        m_anomalySnapshots.removeFirst();
    }
    appendAiContextEvent("anomaly_detected", "analyzer",
                         QString("%1 - %2").arg(type, description),
                         "warning");
    if (m_statusLabel) {
        m_statusLabel->setText(QString("Warning: %1 - %2").arg(type, description));
    }
}

void RTSPAnalysisPage::onSdpParsed(const SDPInfo& sdpInfo)
{
    auto makeTrackKey = [](const SDPMediaDesc& media) {
        if (!media.controlUrl.isEmpty()) {
            return QString("control:%1").arg(media.controlUrl);
        }
        return QString("%1|pt=%2|%3|%4")
            .arg(media.mediaType)
            .arg(media.payloadType)
            .arg(media.codec)
            .arg(media.clockRate);
    };

    auto isRich = [](const SDPMediaDesc& media) {
        return !media.profileLevelId.isEmpty()
            || !media.spropParameterSets.isEmpty()
            || (media.attributes.contains("sprop-sps") && !media.attributes.value("sprop-sps").isEmpty())
            || (media.attributes.contains("sprop-pps") && !media.attributes.value("sprop-pps").isEmpty())
            || (media.attributes.contains("sprop-vps") && !media.attributes.value("sprop-vps").isEmpty());
    };

    SDPInfo merged = m_lastSdpInfo.mediaStreams.isEmpty() ? sdpInfo : m_lastSdpInfo;
    QMap<QString, int> keys;
    for (int i = 0; i < merged.mediaStreams.size(); ++i) {
        keys[makeTrackKey(merged.mediaStreams[i])] = i;
    }

    for (const auto& media : sdpInfo.mediaStreams) {
        const QString key = makeTrackKey(media);
        if (!keys.contains(key)) {
            merged.mediaStreams.push_back(media);
            keys[key] = merged.mediaStreams.size() - 1;
            continue;
        }

        auto& target = merged.mediaStreams[keys.value(key)];
        const bool mediaRich = isRich(media);
        const bool targetRich = isRich(target);

        if (target.mediaType.isEmpty()) target.mediaType = media.mediaType;
        if (target.port == 0) target.port = media.port;
        if (target.transport.isEmpty()) target.transport = media.transport;
        if (target.payloadType == 0) target.payloadType = media.payloadType;
        if (target.codec.isEmpty()) target.codec = media.codec;
        if (target.clockRate == 0) target.clockRate = media.clockRate;
        if (target.controlUrl.isEmpty()) target.controlUrl = media.controlUrl;

        if ((!targetRich || target.profileLevelId.isEmpty()) && !media.profileLevelId.isEmpty()) {
            target.profileLevelId = media.profileLevelId;
        }
        if ((!targetRich || target.spropParameterSets.isEmpty()) && !media.spropParameterSets.isEmpty()) {
            target.spropParameterSets = media.spropParameterSets;
        }
        if (!media.attributes.isEmpty() && (!targetRich || mediaRich)) {
            for (auto it = media.attributes.constBegin(); it != media.attributes.constEnd(); ++it) {
                if (!target.attributes.contains(it.key()) || target.attributes.value(it.key()).isEmpty() || mediaRich) {
                    target.attributes[it.key()] = it.value();
                }
            }
        }
    }

    m_lastSdpInfo = merged;
    updateSDPTranslation(merged);
    updateLiveFingerprint(merged);
    appendAiContextEvent("sdp_parsed", "sdp",
                         QString("SDP parsed with %1 media stream(s)").arg(merged.mediaStreams.size()),
                         merged.hasWarnings ? "warning" : "info");
}

void RTSPAnalysisPage::onRtpStatsUpdated(const RTPStats& stats)
{
    bool backendHealthy = m_useBackendTruth && m_probeClient && m_probeClient->isConnected();
    if (backendHealthy && m_lastBackendDataTime > 0) {
        backendHealthy = (QDateTime::currentMSecsSinceEpoch() - m_lastBackendDataTime) <= 3000;
        if (!backendHealthy) {
            m_useBackendTruth = false;
        }
    }

    RTPStats effectiveStats = stats;
    if (m_videoWidget && m_videoWidget->getPlayer()) {
        const auto playerStats = m_videoWidget->getPlayer()->getStreamStats();
        effectiveStats.demuxedPackets = playerStats.packetsReceived;
        effectiveStats.decodedFrames = playerStats.frameCount;
        effectiveStats.demuxLostPackets = playerStats.packetsLost;
        effectiveStats.corruptPackets = playerStats.packetsDisordered;
    }

    updateQoSDisplay(effectiveStats);
    if (!backendHealthy) {
        updateLossLabels(effectiveStats);
    }

    m_qosSamples.append(effectiveStats);
    if (m_qosSamples.size() > 120) {
        m_qosSamples.removeFirst();
    }
    markAiContextDirty();
}

void RTSPAnalysisPage::onNaluCaptured(const NALUInfo& info)
{
    m_gopHistory.append(info);
    if (m_gopHistory.size() > 1000) {
        m_gopHistory.removeFirst();
        m_gopSummaryRequiresFullRebuild = true;
    }
    appendGopSummaryIncremental(info);

    if (m_naluTable) {
        m_naluPendingQueue.append(info);
    }
    if (info.type == NALUType::SPS || info.type == NALUType::VPS || info.type == NALUType::PPS) {
        updateLiveFingerprint(m_lastSdpInfo);
    }
    markAiContextDirty();
}

void RTSPAnalysisPage::finalizeGopSummary(GopSummaryItem& item, qint64 endTimestampMs) const
{
    item.durationMs = qMax<qint64>(0, endTimestampMs - item.startTimestampMs);
    if (item.gopIndex == 0) {
        return;
    }
    if (item.health == PacketSummary::HEALTHY && (item.lossCount > 0 || item.invalidCount > 0)) {
        item.health = (item.idrCount > 0 || item.frameCount > 0)
            ? PacketSummary::CRITICAL
            : PacketSummary::DAMAGED;
    }
}

void RTSPAnalysisPage::appendNaluToGopSummary(GopSummaryItem& item, const NALUInfo& n) const
{
    item.frameCount += 1;
    switch (n.type) {
    case NALUType::IDR: ++item.idrCount; break;
    case NALUType::P_Slice:
    case NALUType::Slice: ++item.pCount; break;
    case NALUType::B_Slice: ++item.bCount; break;
    case NALUType::SPS: ++item.spsCount; break;
    case NALUType::PPS: ++item.ppsCount; break;
    case NALUType::VPS: ++item.vpsCount; break;
    case NALUType::SEI: ++item.seiCount; break;
    default: break;
    }
    if (!n.complianceValid) {
        ++item.invalidCount;
    }
    if (n.videoFrameNo > 0 && m_packetManager) {
        item.lossCount = qMax<int>(item.lossCount, static_cast<int>(m_packetManager->getFrameLossCount(n.videoFrameNo)));
        const auto frameHealth = m_packetManager->getFrameHealthStatus(n.videoFrameNo);
        if (frameHealth == PacketSummary::CRITICAL) {
            item.health = PacketSummary::CRITICAL;
        } else if (frameHealth == PacketSummary::DAMAGED && item.health == PacketSummary::HEALTHY) {
            item.health = PacketSummary::DAMAGED;
        }
    }
}

bool RTSPAnalysisPage::appendGopSummaryIncremental(const NALUInfo& n)
{
    if (m_gopSummaryRequiresFullRebuild || m_gopSummaryHistorySize != m_gopHistory.size() - 1) {
        m_gopSummaryRequiresFullRebuild = true;
        return false;
    }

    if (n.gopIndex == 0) {
        m_gopSummaryHistorySize = m_gopHistory.size();
        m_gopSummaryRequiresFullRebuild = true;
        return false;
    }

    if (m_gopSummaryItems.isEmpty() || m_gopSummaryItems.last().gopIndex != n.gopIndex) {
        if (!m_gopSummaryItems.isEmpty()) {
            finalizeGopSummary(m_gopSummaryItems.last(), n.timestampMs);
        }
        GopSummaryItem item;
        item.gopIndex = n.gopIndex;
        item.startTimestampMs = n.timestampMs;
        item.health = PacketSummary::HEALTHY;
        item.representativeFrameNo = n.videoFrameNo;
        m_gopSummaryItems.append(item);
    }

    GopSummaryItem& current = m_gopSummaryItems.last();
    if (current.representativeFrameNo == 0 || n.type == NALUType::IDR) {
        current.representativeFrameNo = n.videoFrameNo;
    }
    appendNaluToGopSummary(current, n);
    finalizeGopSummary(current, n.timestampMs);
    m_gopSummaryHistorySize = m_gopHistory.size();
    return true;
}

void RTSPAnalysisPage::rebuildGopSummaryCache()
{
    m_gopSummaryItems = buildGopSummaryItems();
    m_gopSummaryHistorySize = m_gopHistory.size();
    m_gopSummaryRequiresFullRebuild = false;
}

QVector<GopSummaryItem> RTSPAnalysisPage::buildGopSummaryItems() const
{
    QVector<GopSummaryItem> items;
    if (m_gopHistory.isEmpty()) {
        return items;
    }

    auto finalize = [&](GopSummaryItem& item, qint64 endTimestampMs) {
        finalizeGopSummary(item, endTimestampMs);
        items.push_back(item);
    };

    auto appendFrame = [&](GopSummaryItem& item, const NALUInfo& n) {
        appendNaluToGopSummary(item, n);
    };

    const bool hasExplicitGopIndex = std::any_of(m_gopHistory.begin(), m_gopHistory.end(), [](const NALUInfo& n) {
        return n.gopIndex > 0;
    });

    if (hasExplicitGopIndex) {
        GopSummaryItem current;
        uint64_t activeIndex = 0;
        bool active = false;
        for (const auto& n : m_gopHistory) {
            const uint64_t gopIndex = n.gopIndex;
            if (gopIndex == 0) {
                continue;
            }
            if (!active || gopIndex != activeIndex) {
                if (active) {
                    finalize(current, n.timestampMs);
                }
                current = GopSummaryItem();
                current.gopIndex = gopIndex;
                current.startTimestampMs = n.timestampMs;
                current.health = PacketSummary::HEALTHY;
                activeIndex = current.gopIndex;
                active = true;
            }
            if (current.representativeFrameNo == 0 || n.type == NALUType::IDR) {
                current.representativeFrameNo = n.videoFrameNo;
            }
            appendFrame(current, n);
        }
        if (active) {
            finalize(current, m_gopHistory.last().timestampMs);
        }
        return items;
    }

    int firstIdr = -1;
    for (int i = 0; i < m_gopHistory.size(); ++i) {
        if (m_gopHistory.at(i).type == NALUType::IDR) {
            firstIdr = i;
            break;
        }
    }

    if (firstIdr < 0) {
        return items;
    }

    uint64_t currentIndex = 1;
    int start = firstIdr;
    while (start < m_gopHistory.size()) {
        int end = start;
        while (end + 1 < m_gopHistory.size() && m_gopHistory.at(end + 1).type != NALUType::IDR) {
            ++end;
        }

        GopSummaryItem item;
        item.gopIndex = currentIndex++;
        item.startTimestampMs = m_gopHistory.at(start).timestampMs;
        for (int i = start; i <= end; ++i) {
            if (item.representativeFrameNo == 0 || m_gopHistory.at(i).type == NALUType::IDR) {
                item.representativeFrameNo = m_gopHistory.at(i).videoFrameNo;
            }
            appendFrame(item, m_gopHistory.at(i));
        }
        if (item.representativeFrameNo == 0) {
            item.representativeFrameNo = m_gopHistory.at(start).videoFrameNo;
        }
        finalize(item, m_gopHistory.at(end).timestampMs);
        start = end + 1;
    }

    return items;
}

void RTSPAnalysisPage::onGopMetricsUpdated(const GOPMetrics& metrics)
{
    if (!m_gopHealthLabel) {
        return;
    }
    const int frameCount = metrics.lastGopFrameCount > 0 ? metrics.lastGopFrameCount : metrics.gopFrameCount;
    const double durationMs = metrics.lastGopDurationMs > 0 ? metrics.lastGopDurationMs : metrics.gopDurationMs;
    m_gopHealthLabel->setText(QString("GOP stability %1 | frames %2 | duration %3 ms")
        .arg(QString::number(metrics.gopStability, 'f', 1))
        .arg(frameCount)
        .arg(QString::number(durationMs, 'f', 0)));
}

void RTSPAnalysisPage::onMetadataReady(int, const StreamMetadata& metadata)
{
    if (m_metadataLabel) {
        m_metadataLabel->setText(QString("%1 | %2x%3 | %4 FPS | %5")
            .arg(metadata.codec)
            .arg(metadata.width)
            .arg(metadata.height)
            .arg(QString::number(metadata.fps, 'f', 1))
            .arg(metadata.pixelFormat));
    }

    if (!metadata.extradata.isEmpty()) {
        bool updated = false;
        for (auto& stream : m_lastSdpInfo.mediaStreams) {
            if (stream.mediaType != "video") {
                continue;
            }
            const QString base64 = metadata.extradata.toBase64();
            if (!stream.spropParameterSets.contains(base64)) {
                if (!stream.spropParameterSets.isEmpty()) {
                    stream.spropParameterSets += ",";
                }
                stream.spropParameterSets += base64;
                updated = true;
            }
        }
        if (updated && m_analyzer) {
            m_analyzer->updateSDPInfo(m_lastSdpInfo);
            updateSDPTranslation(m_lastSdpInfo);
            updateLiveFingerprint(m_lastSdpInfo);
        }
    }
}

void RTSPAnalysisPage::onConnectionStatusChanged(const QString& status)
{
    if (m_statusLabel) {
        m_statusLabel->setText(status);
    }
    const QString lowered = status.trimmed().toLower();
    if (m_probeClient && m_probeClient->isConnected() && m_isAnalyzing
        && m_urlInput && !m_urlInput->text().trimmed().isEmpty()
        && (lowered.contains("playing") || lowered.contains("connected"))) {
        const QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : QString("AUTO");
        m_probeClient->sendSubscribeDiagnosis();
        m_probeClient->sendStartCapture(m_urlInput->text().trimmed(), iface == "AUTO" ? QString() : iface);
        if (m_probeLogView) {
            m_probeLogView->append(QString("[INFO] Probe capture armed from status change: %1").arg(status));
        }
    }
    appendAiContextEvent("connection_status_changed", "session", status, "info");
}

void RTSPAnalysisPage::onErrorOccurred(const QString& error)
{
    if (m_statusLabel) {
        m_statusLabel->setText(QString("Error: %1").arg(error));
    }
    if (m_isShuttingDown || (isBenignShutdownError(error) && !isVisible())) {
        return;
    }
    ModernMessageDialog::showError(this, "Analysis Error", error);
}

void RTSPAnalysisPage::onNaluBatchTimeout()
{
    if (!m_naluTable || m_naluPendingQueue.isEmpty()) {
        return;
    }

    QVector<NALUInfo> batch;
    batch.swap(m_naluPendingQueue);

    for (const auto& info : batch) {
        if (info.type == NALUType::IDR) {
            ++m_gopIdrCount;
            if (m_lastIdrTimeMs > 0) {
                const qint64 interval = info.timestampMs - m_lastIdrTimeMs;
                if (interval > 0) {
                    if (m_minIdrIntervalMs == 0 || interval < m_minIdrIntervalMs) m_minIdrIntervalMs = interval;
                    if (interval > m_maxIdrIntervalMs) m_maxIdrIntervalMs = interval;
                    m_sumIdrIntervalMs += interval;
                    ++m_idrIntervalCount;
                }
            }
            m_lastIdrTimeMs = info.timestampMs;
        } else if (info.type == NALUType::P_Slice || info.type == NALUType::Slice) {
            ++m_gopPCount;
        } else if (info.type == NALUType::B_Slice) {
            ++m_gopBCount;
        } else if (info.type == NALUType::SPS) {
            ++m_gopSpsCount;
        } else if (info.type == NALUType::PPS) {
            ++m_gopPpsCount;
        }
    }

    const int total = m_gopIdrCount + m_gopPCount + m_gopBCount + m_gopSpsCount + m_gopPpsCount;
    if (total > 0) {
        const double idrRatio = m_gopIdrCount * 100.0 / total;
        const double avgInterval = m_idrIntervalCount > 0 ? m_sumIdrIntervalMs / double(m_idrIntervalCount) : 0.0;
        if (m_gopCountLabel) {
            m_gopCountLabel->setText(QString("IDR %1 (%2%%) | P %3 | B %4 | SPS %5 | PPS %6")
                .arg(m_gopIdrCount)
                .arg(QString::number(idrRatio, 'f', 1))
                .arg(m_gopPCount)
                .arg(m_gopBCount)
                .arg(m_gopSpsCount)
                .arg(m_gopPpsCount));
        }
        if (m_gopIntervalLabel) {
            m_gopIntervalLabel->setText(QString("IDR interval avg %1 ms | min %2 | max %3")
                .arg(QString::number(avgInterval, 'f', 0))
                .arg(m_minIdrIntervalMs)
                .arg(m_maxIdrIntervalMs));
        }
    }

    if (m_gopIdrCount > 0 && m_gopPatternLabel) {
        const int avgGopLength = (m_gopPCount + m_gopBCount) / qMax(1, m_gopIdrCount);
        m_gopPatternLabel->setText(QString("Pattern: I + %1 dependent frames").arg(avgGopLength));
    }

    updateGopBar();
    checkNaluAutoScrollState();

    m_naluTable->setUpdatesEnabled(false);
    for (const auto& info : batch) {
        if (info.type != NALUType::IDR
            && info.type != NALUType::SPS
            && info.type != NALUType::PPS
            && info.type != NALUType::VPS
            && info.type != NALUType::SEI) {
            continue;
        }

        int row = m_naluTable->rowCount();
        if (row > 200) {
            m_naluTable->removeRow(0);
            row = m_naluTable->rowCount();
        }
        m_naluTable->insertRow(row);

        auto* ptsItem = new QTableWidgetItem(QString::number(info.timestampMs));
        auto* typeItem = new QTableWidgetItem(info.typeName.isEmpty() ? QString("Type %1").arg(int(info.type)) : info.typeName);
        auto* sizeItem = new QTableWidgetItem(QString::number(info.size));

        ptsItem->setTextAlignment(Qt::AlignCenter);
        typeItem->setTextAlignment(Qt::AlignCenter);
        sizeItem->setTextAlignment(Qt::AlignCenter);

        if (!info.complianceValid) {
            typeItem->setText(typeItem->text() + QString(" [FAIL %1]").arg(info.complianceError));
            for (auto* item : {ptsItem, typeItem, sizeItem}) {
                item->setBackground(QColor("#FDE7E9"));
            }
        }

        m_naluTable->setItem(row, 0, ptsItem);
        m_naluTable->setItem(row, 1, typeItem);
        m_naluTable->setItem(row, 2, sizeItem);
    }
    m_naluTable->setUpdatesEnabled(true);

    if (m_naluAutoScroll) {
        m_naluTable->scrollToBottom();
    }
}

void RTSPAnalysisPage::checkNaluAutoScrollState()
{
    if (!m_naluTable || !m_naluAutoScroll) {
        return;
    }
    if (auto* bar = m_naluTable->verticalScrollBar()) {
        if (bar->value() < bar->maximum() - 10) {
            m_naluAutoScroll = false;
            if (m_naluAutoScrollBtn) {
                m_naluAutoScrollBtn->setText("Auto-scroll: OFF");
            }
        }
    }
}

void RTSPAnalysisPage::updateGopBar()
{
    static quint64 s_gopSummaryUpdateCount = 0;
    ++s_gopSummaryUpdateCount;
    QElapsedTimer timer;
    timer.start();
    const bool fullRebuild = m_gopSummaryRequiresFullRebuild
        || m_gopSummaryHistorySize != m_gopHistory.size();
    if (fullRebuild) {
        rebuildGopSummaryCache();
    }
    if (s_gopSummaryUpdateCount <= 5 || (s_gopSummaryUpdateCount % 100) == 0 || fullRebuild) {
        qDebug() << "[GOP][SummaryCache]"
                 << "update=" << s_gopSummaryUpdateCount
                 << "mode=" << (fullRebuild ? "full" : "incremental")
                 << "history=" << m_gopHistory.size()
                 << "gops=" << m_gopSummaryItems.size()
                 << "elapsedMs=" << timer.elapsed();
    }
    if (m_gopBarWidget) {
        m_gopBarWidget->updateData(m_gopHistory, m_gopSummaryItems);
    }
}

void RTSPAnalysisPage::updateProtocolPie()
{
    if (!m_protocolPieWidget) {
        return;
    }
    m_protocolPieWidget->setData(buildProtocolDistribution(2000));
}

QMap<QString, double> RTSPAnalysisPage::buildProtocolDistribution(int maxWindow,
                                                                  const QString& filterSrc,
                                                                  const QString& filterDst,
                                                                  const QString& filterProto) const
{
    QElapsedTimer timer;
    timer.start();
    QMap<QString, double> stats;
    if (!m_expertModel) {
        return stats;
    }

    const int rowCount = m_expertModel->rowCount();
    if (rowCount <= 0) {
        return stats;
    }

    const int window = qMax(1, maxWindow);
    const int startRow = qMax(0, rowCount - window);
    const QString normalizedFilterSrc = filterSrc.trimmed();
    const QString normalizedFilterDst = filterDst.trimmed();
    const QString normalizedFilterProto = filterProto.trimmed();
    int scannedRows = 0;
    for (int row = startRow; row < rowCount; ++row) {
        ++scannedRows;
        const PacketSummary pkt = m_expertModel->getPacket(row);
        if (!normalizedFilterSrc.isEmpty()
            && pkt.srcIp != normalizedFilterSrc
            && !pkt.srcIp.contains(normalizedFilterSrc, Qt::CaseInsensitive)) {
            continue;
        }
        if (!normalizedFilterDst.isEmpty()
            && pkt.dstIp != normalizedFilterDst
            && !pkt.dstIp.contains(normalizedFilterDst, Qt::CaseInsensitive)) {
            continue;
        }
        if (!normalizedFilterProto.isEmpty()
            && !pkt.protocol.contains(normalizedFilterProto, Qt::CaseInsensitive)) {
            continue;
        }

        const QString bucket = displayProtocolBucket(pkt);
        stats[bucket] = stats.value(bucket, 0.0) + 1.0;
    }

    static quint64 s_protocolPieMetricCount = 0;
    ++s_protocolPieMetricCount;
    if (s_protocolPieMetricCount <= 5 || (s_protocolPieMetricCount % 100) == 0) {
        qDebug() << "[DeepDiagnosis][ProtocolPie]"
                 << "scannedRows=" << scannedRows
                 << "elapsedMs=" << timer.elapsed()
                 << "window=" << window;
    }

    if (stats.isEmpty()) {
        return stats;
    }

    const QStringList knownBuckets = {
        "RTP", "RTSP", "RTCP", "SDP", "HTTP", "TCP", "UDP", "SSDP", "MDNS", "OTHER"
    };
    for (const QString& bucket : knownBuckets) {
        if (!stats.contains(bucket)) {
            stats[bucket] = 0.0;
        }
    }

    return stats;
}

void RTSPAnalysisPage::initializeLogTailer()
{
    QFile initFile("D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/build/Debug/rtsp_analyzer_debug.log");
    if (initFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_logFilePos = initFile.size();
        initFile.close();
    }

    if (m_logFileTailer) {
        connect(m_logFileTailer, &QTimer::timeout, this, &RTSPAnalysisPage::onLogFileTailTimeout);
        m_logFileTailer->start(500);
    }
}

void RTSPAnalysisPage::onLogFileTailTimeout()
{
    QFile file("D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/build/Debug/rtsp_analyzer_debug.log");
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }

    file.seek(m_logFilePos);
    QTextStream in(&file);
    QString newContent;
    while (!in.atEnd()) {
        QString line = in.readLine();
        if (line.contains("[ProbeClient] RECV FrameHeader")) {
            continue;
        }
        line.remove(QRegularExpression(R"(^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d+ - )"));
        newContent += line + '\n';
    }
    m_logFilePos = file.pos();
    file.close();

    if (newContent.isEmpty() || !m_backendLogView) {
        return;
    }

    if (m_backendLogView->document()->blockCount() > 2000) {
        QTextCursor cursor(m_backendLogView->document());
        cursor.movePosition(QTextCursor::Start);
        cursor.movePosition(QTextCursor::Down, QTextCursor::KeepAnchor, 500);
        cursor.removeSelectedText();
    }
    m_backendLogView->append(newContent.trimmed());
}

void RTSPAnalysisPage::onProbeConnectionChanged(bool connected)
{
    if (m_probeConnectionStatus) {
        m_probeConnectionStatus->setText(connected ? "Probe: connected" : "Probe: disconnected");
    }

    if (connected) {
        if (m_probeClient) {
            m_probeClient->sendSubscribeDiagnosis();
            if (m_shouldBeConnected && m_isAnalyzing && m_urlInput && !m_urlInput->text().trimmed().isEmpty()) {
                const QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : QString("AUTO");
                m_probeClient->sendStartCapture(m_urlInput->text().trimmed(), iface == "AUTO" ? QString() : iface);
            }
        }
    } else {
        m_useBackendTruth = false;
    }
}

void RTSPAnalysisPage::updateSDPTranslation(const SDPInfo& sdpInfo)
{
    updateSDPTranslationWidget(m_sdpTranslationText, sdpInfo);
}

void RTSPAnalysisPage::updateQoSDisplay(const RTPStats& stats)
{
    if (m_ppsValLabel) {
        m_ppsValLabel->setText(QString::number(static_cast<double>(stats.totalPackets), 'f', 1));
    }
    if (m_bitrateValLabel) {
        m_bitrateValLabel->setText(QString::number(stats.bitrateKbps, 'f', 1));
    }
    if (!m_useBackendTruth && m_lossValLabel) {
        const double loss = (stats.totalPackets + stats.lostPackets) > 0
            ? stats.lostPackets * 100.0 / (stats.totalPackets + stats.lostPackets)
            : 0.0;
        m_lossValLabel->setText(QString::number(loss, 'f', 2));
    }
    if (m_jitterValLabel) {
        m_jitterValLabel->setText(QString::number(stats.jitterMs, 'f', 1));
    }

    QoSWidgets widgets;
    widgets.lossChart = m_lossChart;
    widgets.lossGraph = m_lossGraph;
    widgets.bitrateChart = m_bitrateChart;
    widgets.bitrateGraph = m_bitrateGraph;
    widgets.jitterChart = m_jitterChart;
    widgets.jitterGraph = m_jitterGraph;
    widgets.jitterWidget = m_jitterWaterLevel;
    widgets.videoWidget = m_videoWidget;
    widgets.statusLabel = m_statusLabel;
    widgets.lossValLabel = m_lossValLabel;
    widgets.useBackendTruth = m_useBackendTruth;
    nccs::updateQoSDisplay(stats, widgets);
}

void RTSPAnalysisPage::updateLossLabels(const RTPStats& stats)
{
    if (!m_lossDetailsLabel) {
        return;
    }

    const double rtpLoss = stats.totalPackets > 0 ? stats.lostPackets * 100.0 / stats.totalPackets : 0.0;
    const double appLoss = stats.appTotalFramesExpected > 0
        ? stats.appLostFrames * 100.0 / stats.appTotalFramesExpected
        : 0.0;

    m_lossDetailsLabel->setText(QString("RTP loss %1%% (%2/%3) | App loss %4%% (%5/%6)")
        .arg(QString::number(rtpLoss, 'f', 2))
        .arg(stats.lostPackets)
        .arg(stats.totalPackets)
        .arg(QString::number(appLoss, 'f', 2))
        .arg(stats.appLostFrames)
        .arg(stats.appTotalFramesExpected));
}

void RTSPAnalysisPage::updateSequenceDiagram()
{
    if (!m_analyzer) {
        return;
    }
    const QVector<SignalingRecord> records = m_analyzer->getSignalingRecords();
    QVector<SignalingRecord> displayRecords;
    displayRecords.reserve(records.size());
    for (const auto& rec : records) {
        if (m_hideKeepAliveCheck && m_hideKeepAliveCheck->isChecked() && isKeepAliveRecord(rec)) {
            continue;
        }
        displayRecords.push_back(rec);
    }
    if (displayRecords.isEmpty()) {
        displayRecords = records;
    }
    if (m_nativeFlowWidget) {
        m_nativeFlowWidget->setRecords(displayRecords);
    }
    if (auto* seq = m_sequenceDiagramWidget ? qobject_cast<SequenceDiagramWidget*>(m_sequenceDiagramWidget) : nullptr) {
        seq->setRecords(displayRecords);
    } else if (m_sequenceDiagramWidget) {
        if (auto* child = m_sequenceDiagramWidget->findChild<SequenceDiagramWidget*>()) {
            child->setRecords(displayRecords);
        }
    }
}

void RTSPAnalysisPage::updateScores()
{
    if (!m_analyzer || !m_complianceScorer || !m_transportScorer || !m_codecScorer) {
        return;
    }

    ScoresContext ctx;
    ctx.analyzer = m_analyzer;
    ctx.complianceScorer = m_complianceScorer;
    ctx.transportScorer = m_transportScorer;
    ctx.codecScorer = m_codecScorer;
    ctx.complianceTable = m_complianceTable;
    ctx.overallScoreLabel = m_overallScoreLabel;
    ctx.scoreCategoryLabel = m_scoreCategoryLabel;
    ctx.transportScoreLabel = m_transportScoreLabel;
    ctx.codecScoreLabel = m_codecScoreLabel;
    ctx.complianceScoreLabel = m_complianceScoreLabel;
    ctx.qosSamples = &m_qosSamples;
    ctx.gopHistory = &m_gopHistory;
    ctx.lastSdpInfo = &m_lastSdpInfo;
    const AssessmentSnapshot snapshot = nccs::buildAssessmentSnapshot(ctx);
    setDeductions(snapshot.compliance.deductionDetails);
    nccs::applyAssessmentSnapshot(ctx, snapshot);
}

void RTSPAnalysisPage::onNaluAutoScrollToggled()
{
    m_naluAutoScroll = !m_naluAutoScroll;
    if (m_naluAutoScrollBtn) {
        m_naluAutoScrollBtn->setText(m_naluAutoScroll ? "Auto-scroll: ON" : "Auto-scroll: OFF");
    }
    if (m_naluAutoScroll && m_naluTable) {
        m_naluTable->scrollToBottom();
    }
}

void RTSPAnalysisPage::onNaluTabChanged(int index)
{
    if (!m_analysisTabs || index < 0 || index >= m_analysisTabs->count()) {
        return;
    }

    QWidget* tabWidget = m_analysisTabs->widget(index);
    if (tabWidget == m_naluTimelineWidget) {
        updateGopBar();
    }
    refreshTabScopedViews(tabWidget);
}

void RTSPAnalysisPage::refreshTabScopedViews(QWidget* tabWidget, bool force)
{
    if (!tabWidget) {
        return;
    }

    if (m_analysisTabs) {
        const int index = m_analysisTabs->indexOf(tabWidget);
        if (index >= 0) {
            m_aiState.contextLastTabName = m_analysisTabs->tabText(index);
        }
    }

    if (tabWidget == m_deepDiagnosisWidget && m_packetTableView && m_expertModel) {
        const bool shouldPrimeDeepDiagnosis = force || !m_deepDiagnosisTabPrimed;
        if (shouldPrimeDeepDiagnosis) {
            m_deepDiagnosisTabPrimed = true;
            ++m_deepDiagnosisTabRefreshCount;
            m_expertModel->forceRefresh();
            if (m_packetTableView->viewport()) {
                m_packetTableView->viewport()->update();
            }
            if (m_deepDiagnosisTabRefreshCount <= 5 || (m_deepDiagnosisTabRefreshCount % 100) == 0) {
                qDebug() << "[DeepDiagnosis][TabRefresh]"
                         << "count=" << m_deepDiagnosisTabRefreshCount
                         << "force=" << force
                         << "rows=" << m_expertModel->rowCount();
            }
        }
    }

    if (tabWidget == m_aiAnalysisWidget) {
        refreshAiContextPreviewForActiveTab(force);
    }

    if (tabWidget == m_sequenceDiagramWidget) {
        updateSequenceDiagram();
    }
}

void RTSPAnalysisPage::addSignalingToTable(const SignalingRecord& record)
{
    if (!m_signalingTable) {
        return;
    }

    const int row = m_signalingTable->rowCount();
    m_signalingTable->insertRow(row);

    auto* timeItem = new QTableWidgetItem(QString::number(record.timestampMs));
    auto* directionItem = new QTableWidgetItem(record.direction);
    auto* methodItem = new QTableWidgetItem(record.method.isEmpty()
        ? QString("%1 %2").arg(record.statusCode).arg(record.statusText)
        : safeMethodLabel(record));
    auto* statusItem = new QTableWidgetItem(record.statusCode == 0 ? "-" : QString::number(record.statusCode));
    auto* latencyItem = new QTableWidgetItem(QString::number(record.latencyMs));

    QString headers;
    for (auto it = record.headers.begin(); it != record.headers.end(); ++it) {
        if (!headers.isEmpty()) {
            headers += " | ";
        }
        headers += QString("%1=%2").arg(it.key(), it.value());
    }
    auto* headersItem = new QTableWidgetItem(headers);
    headersItem->setToolTip(headers);

    for (auto* item : {timeItem, directionItem, methodItem, statusItem, latencyItem}) {
        item->setTextAlignment(Qt::AlignCenter);
    }

    if (record.direction == "C->S") {
        directionItem->setData(Qt::UserRole, QColor("#0F6CBD"));
    } else {
        directionItem->setData(Qt::UserRole, QColor("#107C10"));
    }
    if (record.statusCode >= 200 && record.statusCode < 300) {
        statusItem->setData(Qt::UserRole, QColor("#107C10"));
    } else if (record.statusCode >= 400) {
        statusItem->setData(Qt::UserRole, QColor("#D13438"));
    }

    m_signalingTable->setItem(row, 0, timeItem);
    m_signalingTable->setItem(row, 1, directionItem);
    m_signalingTable->setItem(row, 2, methodItem);
    m_signalingTable->setItem(row, 3, statusItem);
    m_signalingTable->setItem(row, 4, latencyItem);
    m_signalingTable->setItem(row, 5, headersItem);
    m_signalingTable->scrollToBottom();
}

} // namespace nccs
