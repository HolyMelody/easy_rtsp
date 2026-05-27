#include "AiEvidenceProvider.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include <climits>
#include <utility>

#include "analysis/PacketIndexManager.h"
#include "analysis/RTSPAnalyzerThread.h"
#include "analysis/ScoresUpdater.h"

namespace nccs {

namespace {

QString naluTypeLabel(const NALUInfo& info)
{
    if (!info.typeName.isEmpty()) {
        return info.typeName;
    }
    switch (info.type) {
    case NALUType::SPS: return "SPS";
    case NALUType::PPS: return "PPS";
    case NALUType::VPS: return "VPS";
    case NALUType::IDR: return "IDR";
    case NALUType::Slice: return "Slice";
    case NALUType::P_Slice: return "P_Slice";
    case NALUType::B_Slice: return "B_Slice";
    case NALUType::SEI: return "SEI";
    case NALUType::Other: return "Other";
    case NALUType::Unknown:
    default:
        return "Unknown";
    }
}

QString packetHealthLabel(PacketSummary::Health health)
{
    switch (health) {
    case PacketSummary::HEALTHY: return "healthy";
    case PacketSummary::DAMAGED: return "damaged";
    case PacketSummary::CRITICAL: return "critical";
    default: return "unknown";
    }
}

QString truthSourceLabel(PacketSummary::TruthSource source)
{
    switch (source) {
    case PacketSummary::TSHARK: return "tshark";
    case PacketSummary::PROBE: return "probe";
    case PacketSummary::NONE:
    default:
        return "none";
    }
}

QString rtspStateFromRecord(const SignalingRecord& record)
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

bool isKeepAliveRecord(const SignalingRecord& record)
{
    const QString method = record.method.trimmed().toUpper();
    return method == "GET_PARAMETER" || (method == "OPTIONS" && record.statusCode == 0 && record.rawBody.isEmpty());
}

QString describeRtspState(const QString& rawStatus)
{
    QString state = rawStatus.trimmed().toLower();
    if (state.isEmpty() || state == "idle") return "idle";
    if (state.contains("describe")) return "waiting for DESCRIBE";
    if (state.contains("setup")) return "waiting for SETUP";
    if (state.contains("play")) return "waiting for PLAY";
    if (state.contains("first_rtp")) return "waiting for first RTP";
    if (state == "active" || state.contains("playing")) return "active stream";
    if (state == "keepalive") return "keepalive";
    if (state == "error") return "error";
    return state.replace('_', ' ');
}

QString confidenceLevelLabel(ConfidenceLevel level)
{
    switch (level) {
    case ConfidenceLevel::LevelA: return "level_a";
    case ConfidenceLevel::LevelB: return "level_b";
    case ConfidenceLevel::LevelC: return "level_c";
    default:
        return "unknown";
    }
}

QString deductionOwnershipLabel(const QString& key, const QString& detail)
{
    const QString composite = (key + " " + detail).toLower();
    if (composite.contains("transport") || composite.contains("packet") || composite.contains("jitter") || composite.contains("rtt")) {
        return "network_side";
    }
    if (composite.contains("gop") || composite.contains("nalu") || composite.contains("idr") || composite.contains("sps") ||
        composite.contains("pps") || composite.contains("vps") || composite.contains("codec")) {
        return "device_side";
    }
    if (composite.contains("rtsp") || composite.contains("sdp") || composite.contains("cseq") || composite.contains("session") ||
        composite.contains("options") || composite.contains("describe") || composite.contains("setup") ||
        composite.contains("play") || composite.contains("teardown")) {
        return "protocol_side";
    }
    return "mixed_or_unknown";
}

QString parameterSetModeLabel(ParameterSetMode mode)
{
    switch (mode) {
    case ParameterSetMode::InBand: return "in_band";
    case ParameterSetMode::OutOfBand: return "out_of_band";
    case ParameterSetMode::Hybrid: return "hybrid";
    case ParameterSetMode::Unknown:
    default:
        return "unknown";
    }
}

QString syncStatusLabel(SyncStatus status)
{
    switch (status) {
    case SyncStatus::WAITING_FOR_DATA: return "WAITING_FOR_DATA";
    case SyncStatus::SYNCHRONIZED: return "SYNCHRONIZED";
    case SyncStatus::MILD_DESYNC: return "MILD_DESYNC";
    case SyncStatus::SEVERE_DESYNC: return "SEVERE_DESYNC";
    case SyncStatus::AUDIO_ONLY: return "AUDIO_ONLY";
    case SyncStatus::VIDEO_ONLY: return "VIDEO_ONLY";
    default: return "UNKNOWN";
    }
}

QJsonObject audioStreamInfoToJson(const AudioStreamInfo& info)
{
    const bool hasRuntimeStats =
        info.firstRtpTimestampUs >= 0 ||
        info.firstRealTimeUs >= 0 ||
        info.lastSeqNum > 0 ||
        info.packetsReceived > 0 ||
        info.packetsLost > 0 ||
        info.silenceFrames > 0 ||
        info.averageJitterMs > 0.0;

    QJsonObject obj;
    obj["payload_type"] = info.payloadType;
    obj["codec"] = info.codec;
    obj["sample_rate"] = info.sampleRate;
    obj["channels"] = info.channels;
    obj["bitrate_kbps"] = info.bitrate;
    obj["first_rtp_timestamp_us"] = hasRuntimeStats && info.firstRtpTimestampUs >= 0
        ? QJsonValue(info.firstRtpTimestampUs)
        : QJsonValue(QJsonValue::Null);
    obj["first_real_time_us"] = hasRuntimeStats && info.firstRealTimeUs >= 0
        ? QJsonValue(info.firstRealTimeUs)
        : QJsonValue(QJsonValue::Null);
    obj["last_seq_num"] = hasRuntimeStats && info.lastSeqNum > 0
        ? QJsonValue(info.lastSeqNum)
        : QJsonValue(QJsonValue::Null);
    obj["packets_received"] = hasRuntimeStats
        ? QJsonValue(static_cast<qint64>(info.packetsReceived))
        : QJsonValue(QJsonValue::Null);
    obj["packets_lost"] = hasRuntimeStats
        ? QJsonValue(static_cast<qint64>(info.packetsLost))
        : QJsonValue(QJsonValue::Null);
    obj["silence_frames"] = hasRuntimeStats
        ? QJsonValue(info.silenceFrames)
        : QJsonValue(QJsonValue::Null);
    obj["jitter_ms"] = hasRuntimeStats
        ? QJsonValue(info.averageJitterMs)
        : QJsonValue(QJsonValue::Null);
    obj["metadata_source"] = "sdp_and_page_session_state";
    obj["runtime_stats_source"] = hasRuntimeStats ? "audio_runtime_stats" : "unavailable";
    obj["unavailable_fields"] = hasRuntimeStats
        ? QJsonArray()
        : QJsonArray{
            "first_rtp_timestamp_us",
            "first_real_time_us",
            "last_seq_num",
            "packets_received",
            "packets_lost",
            "silence_frames",
            "jitter_ms"
        };
    return obj;
}

QJsonObject audioVideoSyncMetricsToJson(const AudioVideoSyncMetrics& metrics)
{
    QJsonObject obj;
    obj["timestamp_ms"] = metrics.timestampMs;
    obj["status"] = syncStatusLabel(metrics.status);
    obj["delay_ms"] = metrics.videoToAudioDelayMs;
    obj["max_delay_ms"] = metrics.maxDelayMs;
    obj["min_delay_ms"] = metrics.minDelayMs;
    obj["std_dev_ms"] = metrics.delayStdDevMs;
    obj["audio_buffer_fill_pct"] = metrics.audioBufferFillPct;
    obj["video_buffer_fill_pct"] = metrics.videoBufferFillPct;
    obj["primary_issue"] = metrics.primaryIssue;
    obj["secondary_issues"] = QJsonArray::fromStringList(metrics.secondaryIssues);
    return obj;
}

QJsonArray audioVideoSyncHistoryToJson(const QVector<AudioVideoSyncSample>& history, int limit = 0)
{
    QJsonArray samples;
    const int start = (limit > 0) ? qMax(0, history.size() - limit) : 0;
    for (int i = start; i < history.size(); ++i) {
        const auto& sample = history.at(i);
        QJsonObject sampleObj;
        sampleObj["timestamp_ms"] = sample.timestampMs;
        sampleObj["delay_ms"] = sample.delayMs;
        sampleObj["status"] = syncStatusLabel(sample.status);
        sampleObj["video_frame_number"] = sample.videoFrameNumber;
        sampleObj["audio_sample_number"] = sample.audioSampleNumber;
        samples.append(sampleObj);
    }
    return samples;
}

QString summarizeSdpInfo(const SDPInfo& sdpInfo)
{
    QStringList parts;
    if (!sdpInfo.sessionName.isEmpty()) {
        parts << sdpInfo.sessionName;
    }
    const int maxStreams = qMin(3, sdpInfo.mediaStreams.size());
    for (int i = 0; i < maxStreams; ++i) {
        const auto& media = sdpInfo.mediaStreams.at(i);
        QString stream = media.mediaType.isEmpty() ? QString("media%1").arg(i + 1) : media.mediaType;
        if (!media.codec.isEmpty()) {
            stream += QString(" %1").arg(media.codec);
        }
        if (media.payloadType > 0) {
            stream += QString(" pt=%1").arg(media.payloadType);
        }
        if (!media.profileLevelId.isEmpty()) {
            stream += QString(" profile-level=%1").arg(media.profileLevelId);
        }
        parts << stream;
    }
    if (sdpInfo.mediaStreams.size() > maxStreams) {
        parts << QString("+%1 more streams").arg(sdpInfo.mediaStreams.size() - maxStreams);
    }
    if (sdpInfo.hasWarnings) {
        parts << QString("warnings=%1").arg(sdpInfo.warnings.size());
    }
    return parts.isEmpty() ? QString("no SDP yet") : parts.join(" | ");
}

QString liveFingerprintSummary(const QString& summary)
{
    return summary.isEmpty() ? QString("waiting for live SPS fingerprint") : summary;
}

QString diagnosticEventLinkLabel(const DiagnosticEvent& event)
{
    if (!event.title.trimmed().isEmpty()) {
        return event.title.trimmed();
    }
    if (!event.type.trimmed().isEmpty()) {
        return event.type.trimmed();
    }
    return "event";
}

QJsonObject packetSummaryToJson(const PacketSummary& packet, bool includeSensitive)
{
    QJsonObject row;
    row["frame_number"] = QString::number(packet.frameNumber);
    row["timestamp_sec"] = packet.timestamp;
    row["protocol"] = packet.protocol;
    row["length"] = static_cast<int>(packet.length);
    row["rtp_seq"] = packet.rtpSeq;
    row["video_frame_no"] = QString::number(packet.videoFrameNo);
    row["nalu_type"] = packet.naluType;
    row["keyframe"] = packet.isKeyframe;
    row["fu_start"] = packet.fuStart;
    row["fu_end"] = packet.fuEnd;
    row["complete"] = packet.isComplete;
    row["health"] = packetHealthLabel(packet.healthStatus);
    row["truth_source"] = truthSourceLabel(packet.truthSource);
    row["has_seq_gap"] = packet.hasSeqGap;
    row["loss_count"] = packet.lossCount;
    row["info"] = packet.info.left(500);
    if (includeSensitive) {
        row["src"] = packet.srcIp;
        row["dst"] = packet.dstIp;
    }
    return row;
}

QJsonObject naluSummaryToJson(const NALUInfo& info, bool includeSensitive)
{
    QJsonObject row;
    row["pts_ms"] = QString::number(info.timestampMs);
    row["type"] = naluTypeLabel(info);
    row["size_bytes"] = info.size;
    row["video_frame_no"] = QString::number(info.videoFrameNo);
    row["gop_index"] = QString::number(info.gopIndex);
    row["keyframe"] = info.isKeyFrame;
    row["compliance_valid"] = info.complianceValid;
    row["change_type"] = info.changeType;
    row["matched_sdp_id"] = info.matchedSdpId;
    row["fingerprint"] = info.getFingerprint();
    if (!info.complianceValid) {
        row["compliance_error"] = info.complianceError.left(300);
    }
    if (includeSensitive && !info.payload.isEmpty()) {
        row["payload_excerpt_hex"] = QString(info.payload.left(48).toHex());
    }
    return row;
}

QJsonObject diagnosticEventToRawJson(const DiagnosticEvent& event, bool includeSensitive)
{
    QJsonObject row;
    row["timestamp_ms"] = event.timestampMs;
    row["type"] = event.type;
    row["title"] = diagnosticEventLinkLabel(event);
    row["severity"] = event.severity;
    row["source"] = event.source;
    row["summary"] = event.summary.left(1000);
    row["category"] = event.category;
    row["evidence"] = event.evidence.left(1000);
    row["recommendation"] = event.recommendation.left(500);
    row["protocol"] = event.protocol;
    row["frame_number"] = event.frameNumber >= 0 ? QString::number(event.frameNumber) : QString();
    row["video_frame_no"] = event.videoFrameNo >= 0 ? QString::number(event.videoFrameNo) : QString();
    row["gop_index"] = event.gopIndex >= 0 ? QString::number(event.gopIndex) : QString();
    if (includeSensitive && !event.rawFields.isEmpty()) {
        QJsonObject rawFields;
        for (auto it = event.rawFields.constBegin(); it != event.rawFields.constEnd(); ++it) {
            rawFields[it.key()] = it.value().left(300);
        }
        row["raw_fields"] = rawFields;
    }
    return row;
}

QJsonObject buildEvidenceLinkBundle(const AiEvidenceProvider::SessionSnapshot& snapshot,
                                   const QString& reason,
                                   int packetLimit,
                                   int naluLimit,
                                   int eventLimit,
                                   bool includeSensitive)
{
    QJsonObject bundle;
    bundle["tool_name"] = "raw_evidence_bundle";
    bundle["reason"] = reason.left(300);
    bundle["bounded"] = true;

    const size_t packetCount = snapshot.packetManager ? snapshot.packetManager->count() : 0;
    const int boundedPacketLimit = qBound(1, packetLimit, 120);
    const int boundedNaluLimit = qBound(1, naluLimit, 120);
    const int boundedEventLimit = qBound(1, eventLimit, 120);

    QJsonObject packetWindow;
    packetWindow["available"] = static_cast<qint64>(packetCount);
    if (!snapshot.packetManager || packetCount == 0) {
        packetWindow["missing_reason"] = snapshot.packetManager
            ? "packet manager is empty"
            : "packet manager is unavailable";
    } else {
        const size_t start = packetCount > static_cast<size_t>(boundedPacketLimit)
            ? packetCount - static_cast<size_t>(boundedPacketLimit)
            : 0;
        QJsonArray rows;
        QMap<quint64, int> naluMatchesByFrame;
        for (const auto& info : snapshot.gopHistory) {
            if (info.videoFrameNo > 0) {
                naluMatchesByFrame[info.videoFrameNo] += 1;
            }
        }
        QMap<quint64, int> eventMatchesByFrameNo;
        QMap<quint64, int> eventMatchesByVideoFrameNo;
        QMap<quint64, int> eventMatchesByGopIndex;
        for (const DiagnosticEvent& event : snapshot.diagnosticEvents) {
            if (event.frameNumber >= 0) {
                eventMatchesByFrameNo[static_cast<quint64>(event.frameNumber)] += 1;
            }
            if (event.videoFrameNo >= 0) {
                eventMatchesByVideoFrameNo[static_cast<quint64>(event.videoFrameNo)] += 1;
            }
            if (event.gopIndex >= 0) {
                eventMatchesByGopIndex[static_cast<quint64>(event.gopIndex)] += 1;
            }
        }
        QJsonArray associations;
        for (size_t i = start; i < packetCount; ++i) {
            const PacketSummary packet = snapshot.packetManager->getAt(i);
            rows.append(packetSummaryToJson(packet, includeSensitive));
            if (packet.videoFrameNo > 0) {
                QJsonObject assoc;
                assoc["frame_number"] = QString::number(packet.frameNumber);
                assoc["video_frame_no"] = QString::number(packet.videoFrameNo);
                assoc["packet_protocol"] = packet.protocol;
                assoc["nalu_matches"] = naluMatchesByFrame.value(packet.videoFrameNo, 0);
                assoc["event_matches_by_frame"] = eventMatchesByFrameNo.value(packet.frameNumber, 0);
                assoc["event_matches_by_video_frame"] = eventMatchesByVideoFrameNo.value(packet.videoFrameNo, 0);
                const int gopIndex = naluMatchesByFrame.value(packet.videoFrameNo, 0) > 0
                    ? static_cast<int>(packet.videoFrameNo)
                    : 0;
                assoc["gop_hint"] = gopIndex > 0 ? QString::number(gopIndex) : QString();
                associations.append(assoc);
            }
        }
        packetWindow["window_start"] = static_cast<qint64>(start);
        packetWindow["window_end"] = static_cast<qint64>(packetCount);
        packetWindow["rows"] = rows;
        if (!associations.isEmpty()) {
            packetWindow["associations"] = associations;
        }
    }
    bundle["packet_window"] = packetWindow;

    QJsonObject naluWindow;
    naluWindow["available"] = snapshot.gopHistory.size();
    if (snapshot.gopHistory.isEmpty()) {
        naluWindow["missing_reason"] = "NALU history is empty";
    } else {
        const int start = qMax(0, snapshot.gopHistory.size() - boundedNaluLimit);
        QJsonArray rows;
        for (int i = start; i < snapshot.gopHistory.size(); ++i) {
            rows.append(naluSummaryToJson(snapshot.gopHistory.at(i), includeSensitive));
        }
        naluWindow["window_start"] = start;
        naluWindow["window_end"] = snapshot.gopHistory.size();
        naluWindow["rows"] = rows;
    }
    bundle["gop_nalu_window"] = naluWindow;

    QJsonObject eventWindow;
    eventWindow["available"] = snapshot.diagnosticEvents.size();
    if (snapshot.diagnosticEvents.isEmpty()) {
        eventWindow["missing_reason"] = "diagnostic events are empty";
    } else {
        const int start = qMax(0, snapshot.diagnosticEvents.size() - boundedEventLimit);
        QJsonArray rows;
        for (int i = start; i < snapshot.diagnosticEvents.size(); ++i) {
            rows.append(diagnosticEventToRawJson(snapshot.diagnosticEvents.at(i), includeSensitive));
        }
        eventWindow["window_start"] = start;
        eventWindow["window_end"] = snapshot.diagnosticEvents.size();
        eventWindow["rows"] = rows;
    }
    bundle["diagnostic_event_window"] = eventWindow;

    QJsonObject signalingWindow;
    const QVector<SignalingRecord> signalingRecords = snapshot.analyzer ? snapshot.analyzer->getSignalingRecords() : QVector<SignalingRecord>();
    signalingWindow["available"] = signalingRecords.size();
    if (signalingRecords.isEmpty()) {
        signalingWindow["missing_reason"] = "signaling records are empty";
    } else {
        const int start = qMax(0, signalingRecords.size() - boundedEventLimit);
        QJsonArray rows;
        for (int i = start; i < signalingRecords.size(); ++i) {
            const auto& rec = signalingRecords.at(i);
            QJsonObject row;
            row["timestamp_ms"] = rec.timestampMs;
            row["direction"] = rec.direction;
            row["method"] = rec.method;
            row["status_code"] = rec.statusCode;
            row["status_text"] = rec.statusText;
            row["latency_ms"] = rec.latencyMs;
            row["state"] = rtspStateFromRecord(rec);
            row["is_keepalive"] = isKeepAliveRecord(rec);
            if (includeSensitive) {
                QJsonObject headers;
                for (auto it = rec.headers.constBegin(); it != rec.headers.constEnd(); ++it) {
                    headers[it.key()] = it.value();
                }
                row["headers"] = headers;
                row["raw_body_excerpt"] = QString::fromUtf8(rec.rawBody.left(1000));
            }
            rows.append(row);
        }
        signalingWindow["window_start"] = start;
        signalingWindow["window_end"] = signalingRecords.size();
        signalingWindow["rows"] = rows;
    }
    bundle["signaling_window"] = signalingWindow;

    QJsonObject sdpWindow;
    sdpWindow["available"] = snapshot.lastSdpInfo.mediaStreams.size();
    if (snapshot.lastSdpInfo.mediaStreams.isEmpty() && snapshot.lastSdpInfo.rawLines.isEmpty()) {
        sdpWindow["missing_reason"] = "SDP information is unavailable";
    } else {
        QJsonArray mediaStreams;
        for (const auto& media : snapshot.lastSdpInfo.mediaStreams) {
            QJsonObject mediaObj;
            mediaObj["media_type"] = media.mediaType;
            mediaObj["transport"] = media.transport;
            mediaObj["payload_type"] = media.payloadType;
            mediaObj["codec"] = media.codec;
            mediaObj["clock_rate"] = media.clockRate;
            mediaObj["profile_level_id"] = media.profileLevelId;
            mediaObj["control_url"] = media.controlUrl;
            mediaStreams.append(mediaObj);
        }
        sdpWindow["media_streams"] = mediaStreams;
        sdpWindow["raw_sdp_excerpt"] = includeSensitive
            ? snapshot.lastSdpInfo.rawLines.join("\n").left(4000)
            : QString();
        sdpWindow["missing_reason"] = snapshot.lastSdpInfo.rawLines.isEmpty()
            ? "raw SDP lines are unavailable"
            : QString();
    }
    bundle["sdp_window"] = sdpWindow;

    bundle["cross_links"] = QJsonObject{
        {"packet_to_nalu_hint", "Use packet frame_number/video_frame_no to join against NALU rows and diagnostic event frame anchors."},
        {"nalu_to_sdp_hint", "Use matched_sdp_id and fingerprint to compare live NALU evidence against SDP declarations."},
        {"event_to_packet_hint", "Use frame_number/video_frame_no/gop_index fields when present to jump from events into packet or NALU evidence."},
        {"signaling_to_stream_hint", "Use signaling ordering plus SDP media streams to understand the current session stream map."}
    };
    bundle["window_policy"] = QJsonObject{
        {"reason_required", true},
        {"bounded", true},
        {"include_sensitive_controls_raw", true},
        {"raw_excerpt_policy", "raw excerpts are truncated and only returned when include_sensitive is enabled"}
    };
    return bundle;
}

int boundedInt(const QJsonObject& object, const QString& key, int defaultValue, int minValue, int maxValue)
{
    const QJsonValue value = object.value(key);
    if (!value.isDouble()) {
        return defaultValue;
    }
    return qBound(minValue, value.toInt(defaultValue), maxValue);
}

bool boundedBool(const QJsonObject& object, const QString& key, bool defaultValue)
{
    const QJsonValue value = object.value(key);
    return value.isBool() ? value.toBool(defaultValue) : defaultValue;
}

QString boundedString(const QJsonObject& object, const QString& key, const QString& defaultValue = QString())
{
    const QJsonValue value = object.value(key);
    return value.isString() ? value.toString().trimmed() : defaultValue;
}

QJsonObject deductionToJson(const QString& key, const QString& detail, const ComplianceScore& compliance)
{
    const int separator = key.indexOf(": ");
    const QString category = separator > 0 ? key.left(separator) : key;
    const QString reason = separator > 0 ? key.mid(separator + 2) : key;
    QJsonObject obj;
    obj["key"] = key;
    obj["category"] = category;
    obj["reason"] = reason;
    obj["detail"] = detail;
    obj["confidence"] = confidenceLevelLabel(compliance.confidenceLevels.value(key, ConfidenceLevel::LevelC));
    obj["ownership"] = deductionOwnershipLabel(category, reason);
    obj["source_path"] = QString("assessment.compliance.deductionDetails.%1").arg(key);
    obj["source_hint"] = "ComplianceScorer::addDeduction";
    return obj;
}

QJsonObject qosSampleToJson(const RTPStats& stats)
{
    const double rtpLossRate = stats.totalPackets > 0
        ? stats.lostPackets * 100.0 / double(stats.totalPackets)
        : 0.0;
    const double appLossRate = stats.appTotalFramesExpected > 0
        ? stats.appLostFrames * 100.0 / double(stats.appTotalFramesExpected)
        : 0.0;

    QJsonObject obj;
    obj["total_packets"] = QString::number(stats.totalPackets);
    obj["lost_packets"] = QString::number(stats.lostPackets);
    obj["rtp_loss_rate_pct"] = rtpLossRate;
    obj["app_lost_frames"] = QString::number(stats.appLostFrames);
    obj["app_expected_frames"] = QString::number(stats.appTotalFramesExpected);
    obj["app_loss_rate_pct"] = appLossRate;
    obj["jitter_ms"] = stats.jitterMs;
    obj["bitrate_kbps"] = stats.bitrateKbps;
    obj["rtt_ms"] = stats.rttMs;
    obj["demuxed_packets"] = QString::number(stats.demuxedPackets);
    obj["decoded_frames"] = QString::number(stats.decodedFrames);
    obj["demux_lost_packets"] = QString::number(stats.demuxLostPackets);
    obj["corrupt_packets"] = QString::number(stats.corruptPackets);
    obj["last_rtp_timestamp"] = QString::number(stats.lastRTPTimestamp);
    obj["last_video_pts"] = QString::number(stats.lastVideoPTS);
    obj["last_audio_pts"] = QString::number(stats.lastAudioPTS);
    obj["av_sync_offset_ms"] = stats.avSyncOffsetMs;
    return obj;
}

ScoresContext buildScoresContext(const AiEvidenceProvider::SessionSnapshot& snapshot)
{
    ScoresContext scoresCtx;
    scoresCtx.analyzer = snapshot.analyzer;
    scoresCtx.complianceScorer = snapshot.complianceScorer;
    scoresCtx.transportScorer = snapshot.transportScorer;
    scoresCtx.codecScorer = snapshot.codecScorer;
    scoresCtx.qosSamples = &snapshot.qosSamples;
    scoresCtx.gopHistory = &snapshot.gopHistory;
    scoresCtx.lastSdpInfo = &snapshot.lastSdpInfo;
    return scoresCtx;
}

QJsonObject buildEventTimeline(const QVariantList& events, int limit)
{
    QJsonArray recentEvents;
    QJsonArray recentWarnings;
    QJsonObject eventCounts;
    const int eventStart = qMax(0, events.size() - qBound(1, limit, 100));
    for (int i = 0; i < events.size(); ++i) {
        const QVariantMap event = events.at(i).toMap();
        const QString type = event.value("event_type").toString();
        eventCounts[type] = eventCounts.value(type).toInt() + 1;
        if (i >= eventStart) {
            recentEvents.append(QJsonObject::fromVariantMap(event));
        }
        const QString severity = event.value("severity").toString();
        if ((severity == "warning" || severity == "error") && recentWarnings.size() < 10) {
            recentWarnings.prepend(QJsonObject::fromVariantMap(event));
        }
    }
    return QJsonObject{
        {"total_events", events.size()},
        {"recent_events", recentEvents},
        {"recent_warnings", recentWarnings},
        {"event_counts", eventCounts}
    };
}

QString normalizedDiagnosticCategory(const QString& category)
{
    const QString normalized = category.trimmed().toLower();
    static const QStringList knownCategories{
        "rtp", "rtsp", "sdp", "gop", "nalu", "decoder", "probe"
    };
    if (knownCategories.contains(normalized)) {
        return normalized;
    }
    return normalized.isEmpty() ? QString("probe") : normalized;
}

QString normalizedDiagnosticSeverity(const QString& severity)
{
    const QString normalized = severity.trimmed().toLower();
    if (normalized == "critical" || normalized == "error" || normalized == "warning" || normalized == "info") {
        return normalized;
    }
    return "info";
}

bool diagnosticEventMatches(const DiagnosticEvent& event,
                            const QString& categoryFilter,
                            const QString& severityFilter,
                            qint64 startMs,
                            qint64 endMs,
                            bool useTimeFilter)
{
    const QString category = normalizedDiagnosticCategory(event.type);
    const QString severity = normalizedDiagnosticSeverity(event.severity);
    if (categoryFilter != "all" && category != categoryFilter) {
        return false;
    }
    if (severityFilter != "all" && severity != severityFilter) {
        return false;
    }
    if (useTimeFilter && (event.timestampMs < startMs || event.timestampMs > endMs)) {
        return false;
    }
    return true;
}

QJsonObject diagnosticEventRawExcerpt(const DiagnosticEvent& event)
{
    QJsonObject raw;
    raw["timestamp_ms"] = event.timestampMs;
    raw["type"] = event.type.left(120);
    raw["source"] = event.source.left(200);
    raw["summary"] = event.summary.left(1000);
    raw["severity"] = event.severity.left(40);
    raw["truncated"] = event.type.size() > 120 || event.source.size() > 200 || event.summary.size() > 1000;
    return raw;
}

QJsonObject diagnosticEventToJson(const DiagnosticEvent& event, bool includeRaw)
{
    QJsonObject row;
    row["timestamp_ms"] = event.timestampMs;
    row["category"] = normalizedDiagnosticCategory(event.type);
    row["severity"] = normalizedDiagnosticSeverity(event.severity);
    row["title"] = event.type.left(160);
    row["summary"] = event.summary.left(700);
    row["evidence"] = event.summary.left(700);
    row["source"] = event.source.left(200);
    row["frame_number"] = QString();
    row["video_frame_no"] = QString();
    row["gop_index"] = QString();
    row["protocol"] = row.value("category").toString();
    row["recommendation"] = QString();
    if (includeRaw) {
        row["raw"] = diagnosticEventRawExcerpt(event);
    }
    return row;
}

QJsonObject buildDiagnosticEventTimeline(const QVector<DiagnosticEvent>& events, int limit)
{
    QJsonObject topCategories;
    QJsonArray recentEvents;
    int criticalCount = 0;
    int warningCount = 0;
    qint64 minTimestamp = 0;
    qint64 maxTimestamp = 0;

    for (const DiagnosticEvent& event : events) {
        const QString category = normalizedDiagnosticCategory(event.type);
        const QString severity = normalizedDiagnosticSeverity(event.severity);
        topCategories[category] = topCategories.value(category).toInt() + 1;
        if (severity == "critical" || severity == "error") {
            ++criticalCount;
        } else if (severity == "warning") {
            ++warningCount;
        }
        if (minTimestamp == 0 || event.timestampMs < minTimestamp) {
            minTimestamp = event.timestampMs;
        }
        if (event.timestampMs > maxTimestamp) {
            maxTimestamp = event.timestampMs;
        }
    }

    const int recentStart = qMax(0, events.size() - qBound(1, limit, 40));
    for (int i = recentStart; i < events.size(); ++i) {
        recentEvents.append(diagnosticEventToJson(events.at(i), false));
    }

    QJsonObject timeline;
    timeline["total_events"] = events.size();
    timeline["critical_count"] = criticalCount;
    timeline["warning_count"] = warningCount;
    timeline["top_categories"] = topCategories;
    timeline["recent_events"] = recentEvents;
    timeline["time_range_ms"] = maxTimestamp > minTimestamp ? maxTimestamp - minTimestamp : 0;
    timeline["tool"] = "diagnostic_event_window";
    timeline["bounded"] = true;
    timeline["recent_event_limit"] = qBound(1, limit, 40);
    return timeline;
}

} // namespace

AiEvidenceProvider::AiEvidenceProvider(SessionSnapshot snapshot)
    : m_snapshot(std::move(snapshot))
{
}

QJsonObject AiEvidenceProvider::executeToolCall(const QString& toolName,
                                                const QJsonObject& arguments,
                                                bool includeSensitive,
                                                QString* error) const
{
    auto fail = [error](const QString& message) {
        if (error) {
            *error = message;
        }
        return QJsonObject();
    };

    const QString reason = boundedString(arguments, "reason");
    if (reason.isEmpty()) {
        return fail("tool call rejected: reason is required");
    }

    const bool requestSensitive = boundedBool(arguments, "include_sensitive", false) && includeSensitive;

    if (toolName == "deep_analysis_protocol_tree") {
        const int maxLines = boundedInt(arguments, "max_lines", 80, 1, 200);
        QStringList protocols;
        for (auto it = m_snapshot.protocolDistribution.constBegin(); it != m_snapshot.protocolDistribution.constEnd(); ++it) {
            if (it.value() > 0.0) {
                protocols << it.key();
            }
        }
        protocols.sort();
        const int lineCount = qMin(maxLines, protocols.size());
        QStringList lines;
        for (int i = 0; i < lineCount; ++i) {
            lines << protocols.at(i);
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["source_id"] = "shared.deep_analysis_summary";
        result["bounded"] = true;
        result["max_lines"] = maxLines;
        result["discovered_protocols"] = QJsonArray::fromStringList(protocols);
        result["protocol_tree_excerpt"] = lines.join("\n");
        result["sensitive_fields"] = requestSensitive ? "included" : "redacted";
        return result;
    }

    if (toolName == "raw_evidence_bundle") {
        const int packetLimit = boundedInt(arguments, "packet_limit", 24, 1, 120);
        const int naluLimit = boundedInt(arguments, "nalu_limit", 24, 1, 120);
        const int eventLimit = boundedInt(arguments, "event_limit", 24, 1, 120);
        QJsonObject bundle = buildEvidenceLinkBundle(m_snapshot, reason, packetLimit, naluLimit, eventLimit, requestSensitive);
        bundle["include_sensitive"] = requestSensitive;
        bundle["packet_limit"] = packetLimit;
        bundle["nalu_limit"] = naluLimit;
        bundle["event_limit"] = eventLimit;
        return bundle;
    }

    if (toolName == "signaling_window") {
        const int limit = boundedInt(arguments, "limit", 40, 1, 200);
        const int startOffset = boundedInt(arguments, "start_offset", -40, -2000, 0);
        const QString methodFilter = boundedString(arguments, "method").toUpper();
        const int statusMin = boundedInt(arguments, "status_min", 0, 0, 999);
        const int statusMax = boundedInt(arguments, "status_max", 999, 0, 999);
        const QVector<SignalingRecord> records = m_snapshot.analyzer ? m_snapshot.analyzer->getSignalingRecords() : QVector<SignalingRecord>();
        const int start = qBound(0, records.size() + startOffset, records.size());
        const int end = qMin(records.size(), start + limit);
        QJsonArray rows;
        for (int i = start; i < end; ++i) {
            const auto& rec = records.at(i);
            if (!methodFilter.isEmpty() && rec.method.trimmed().toUpper() != methodFilter) {
                continue;
            }
            if (rec.statusCode < statusMin || rec.statusCode > statusMax) {
                continue;
            }
            QJsonObject row;
            row["timestamp_ms"] = rec.timestampMs;
            row["direction"] = rec.direction;
            row["method"] = rec.method;
            row["status_code"] = rec.statusCode;
            row["status_text"] = rec.statusText;
            row["latency_ms"] = rec.latencyMs;
            row["state"] = rtspStateFromRecord(rec);
            row["is_keepalive"] = isKeepAliveRecord(rec);
            if (requestSensitive) {
                QJsonObject headers;
                for (auto it = rec.headers.constBegin(); it != rec.headers.constEnd(); ++it) {
                    headers[it.key()] = it.value();
                }
                row["headers"] = headers;
                row["raw_body_excerpt"] = QString::fromUtf8(rec.rawBody.left(1000));
            }
            rows.append(row);
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["window_start"] = start;
        result["window_end"] = end;
        result["record_count"] = records.size();
        result["rows"] = rows;
        return result;
    }

    if (toolName == "packet_window") {
        const int limit = boundedInt(arguments, "limit", 30, 1, 120);
        const int startOffset = boundedInt(arguments, "start_offset", -30, -5000, 0);
        const QString protocolFilter = boundedString(arguments, "protocol").toUpper();
        const bool healthOnly = boundedBool(arguments, "health_only", false);
        const size_t totalPackets = m_snapshot.packetManager ? m_snapshot.packetManager->count() : 0;
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["packet_count"] = static_cast<int>(totalPackets);
        result["window_size"] = limit;
        result["start_offset"] = startOffset;
        if (!m_snapshot.packetManager || totalPackets == 0) {
            result["missing_reason"] = m_snapshot.packetManager
                ? "packet manager is empty"
                : "packet manager is unavailable";
            result["rows"] = QJsonArray();
            return result;
        }
        const size_t start = totalPackets > static_cast<size_t>(qAbs(startOffset))
            ? totalPackets - static_cast<size_t>(qAbs(startOffset))
            : 0;
        const size_t begin = qMin(start, totalPackets);
        const size_t end = qMin(totalPackets, begin + static_cast<size_t>(limit));
        QJsonArray rows;
        for (size_t i = begin; i < end; ++i) {
            const PacketSummary packet = m_snapshot.packetManager->getAt(i);
            const QString protocol = packet.protocol.isEmpty() ? "Unknown" : packet.protocol;
            if (!protocolFilter.isEmpty() && protocol.toUpper() != protocolFilter) {
                continue;
            }
            if (healthOnly && packet.healthStatus == PacketSummary::HEALTHY && !packet.hasSeqGap) {
                continue;
            }
            rows.append(packetSummaryToJson(packet, requestSensitive));
        }
        result["window_start"] = static_cast<int>(begin);
        result["window_end"] = static_cast<int>(end);
        result["rows"] = rows;
        return result;
    }

    if (toolName == "gop_nalu_window") {
        const int limit = boundedInt(arguments, "limit", 40, 1, 120);
        const int startOffset = boundedInt(arguments, "start_offset", -40, -5000, 0);
        const bool includePayload = boundedBool(arguments, "include_payload_excerpt", false) && includeSensitive;
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["nalu_count"] = m_snapshot.gopHistory.size();
        result["window_size"] = limit;
        result["start_offset"] = startOffset;
        if (m_snapshot.gopHistory.isEmpty()) {
            result["missing_reason"] = "NALU history is empty";
            result["rows"] = QJsonArray();
            return result;
        }
        const int start = qBound(0, m_snapshot.gopHistory.size() + startOffset, m_snapshot.gopHistory.size());
        const int end = qMin(m_snapshot.gopHistory.size(), start + limit);
        QJsonArray rows;
        for (int i = start; i < end; ++i) {
            rows.append(naluSummaryToJson(m_snapshot.gopHistory.at(i), includePayload));
        }
        result["window_start"] = start;
        result["window_end"] = end;
        result["rows"] = rows;
        return result;
    }

    if (toolName == "assessment_details") {
        const int maxDeductions = boundedInt(arguments, "max_deductions", 24, 1, 64);
        const int maxMatrixRows = boundedInt(arguments, "max_matrix_rows", 12, 1, 32);
        const AssessmentSnapshot snapshot = buildAssessmentSnapshot(buildScoresContext(m_snapshot));
        QJsonArray deductions;
        int deductionCount = 0;
        for (auto it = snapshot.compliance.deductionDetails.begin();
             it != snapshot.compliance.deductionDetails.end() && deductionCount < maxDeductions; ++it, ++deductionCount) {
            deductions.append(deductionToJson(it.key(), it.value(), snapshot.compliance));
        }
        QJsonArray matrixRows;
        for (const auto& row : snapshot.matrixRows.mid(0, maxMatrixRows)) {
            QJsonObject rowObj;
            rowObj["failed"] = row.failed;
            rowObj["dimension"] = row.dimension;
            rowObj["checkpoint"] = row.checkpoint;
            rowObj["standard"] = row.standard;
            rowObj["evidence"] = row.evidence;
            rowObj["score"] = row.score;
            matrixRows.append(rowObj);
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["overall_score"] = snapshot.overallScore;
        result["category"] = snapshot.category;
        result["category_color"] = snapshot.categoryColor;
        result["audio_score"] = snapshot.audio.hasAudioTrack ? QJsonValue(snapshot.audio.overallScore) : QJsonValue(QJsonValue::Null);
        result["audio_has_track"] = snapshot.audio.hasAudioTrack;
        result["audio_stream_integrity"] = snapshot.audio.streamIntegrity;
        result["audio_sync_alignment"] = snapshot.audio.syncAlignment;
        result["audio_continuity"] = snapshot.audio.continuity;
        result["deductions"] = deductions;
        result["matrix_rows"] = matrixRows;
        return result;
    }

    if (toolName == "sdp_semantic_diff") {
        const int maxLines = boundedInt(arguments, "max_lines", 80, 1, 160);
        QJsonArray mediaStreams;
        for (const auto& media : m_snapshot.lastSdpInfo.mediaStreams) {
            QJsonObject mediaObj;
            mediaObj["media_type"] = media.mediaType;
            mediaObj["transport"] = media.transport;
            mediaObj["payload_type"] = media.payloadType;
            mediaObj["codec"] = media.codec;
            mediaObj["clock_rate"] = media.clockRate;
            mediaObj["profile_level_id"] = media.profileLevelId;
            mediaObj["control_url"] = media.controlUrl;
            mediaObj["has_sprop_parameter_sets"] = !media.spropParameterSets.isEmpty();
            QJsonObject attrs;
            int attrCount = 0;
            for (auto it = media.attributes.constBegin(); it != media.attributes.constEnd() && attrCount < 16; ++it, ++attrCount) {
                attrs[it.key()] = it.value().left(600);
            }
            mediaObj["attributes"] = attrs;
            mediaStreams.append(mediaObj);
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["version"] = m_snapshot.lastSdpInfo.version;
        result["session_name"] = m_snapshot.lastSdpInfo.sessionName;
        result["connection_addr"] = m_snapshot.lastSdpInfo.connectionAddr;
        result["warnings"] = QJsonArray::fromStringList(m_snapshot.lastSdpInfo.warnings.mid(0, maxLines));
        result["media_streams"] = mediaStreams;
        result["raw_sdp_excerpt"] = m_snapshot.lastSdpInfo.rawLines.join("\n").left(4000);
        return result;
    }

    if (toolName == "event_timeline") {
        const int maxEvents = boundedInt(arguments, "max_events", 20, 1, 100);
        QJsonObject result = buildEventTimeline(m_snapshot.contextEvents, maxEvents);
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        return result;
    }

    if (toolName == "diagnostic_event_window") {
        const QString categoryFilter = boundedString(arguments, "category", "all").toLower();
        const QString severityFilter = boundedString(arguments, "severity", "all").toLower();
        const QString safeCategory = categoryFilter.isEmpty() ? QString("all") : categoryFilter;
        const QString safeSeverity = severityFilter.isEmpty() ? QString("all") : severityFilter;
        const qint64 startMs = static_cast<qint64>(boundedInt(arguments, "start_ms", 0, 0, INT_MAX));
        const qint64 endMs = static_cast<qint64>(boundedInt(arguments, "end_ms", 0, 0, INT_MAX));
        const bool useTimeFilter = endMs > startMs;
        const int limit = boundedInt(arguments, "limit", 80, 1, 120);
        const bool includeRaw = boundedBool(arguments, "include_raw", false) && requestSensitive;

        int totalAvailable = 0;
        QJsonArray rows;
        for (const DiagnosticEvent& event : m_snapshot.diagnosticEvents) {
            if (!diagnosticEventMatches(event, safeCategory, safeSeverity, startMs, endMs, useTimeFilter)) {
                continue;
            }
            ++totalAvailable;
            if (rows.size() < limit) {
                rows.append(diagnosticEventToRawJson(event, includeRaw));
            }
        }

        QJsonObject filters;
        filters["category"] = safeCategory;
        filters["severity"] = safeSeverity;
        filters["start_ms"] = startMs;
        filters["end_ms"] = endMs;
        filters["time_filter_active"] = useTimeFilter;
        filters["include_raw"] = includeRaw;
        filters["include_sensitive"] = requestSensitive;

        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["limit"] = limit;
        result["total_available"] = totalAvailable;
        result["returned"] = rows.size();
        result["filters"] = filters;
        result["rows"] = rows;
        result["raw_policy"] = requestSensitive
            ? "raw excerpts are capped when include_raw is true"
            : "raw omitted because include_sensitive is disabled or not requested";
        return result;
    }

    if (toolName == "audio_video_sync_status") {
        const int sampleLimit = boundedInt(arguments, "sample_limit", 100, 10, 500);
        const bool includeWaveformStats = boundedBool(arguments, "include_waveform_stats", true);

        QJsonObject audioStream = audioStreamInfoToJson(m_snapshot.audioStreamInfo);
        QJsonObject currentSync = audioVideoSyncMetricsToJson(m_snapshot.audioVideoSyncMetrics);

        // Generate primary issue and secondary issues
        QString primaryIssue = m_snapshot.audioVideoSyncMetrics.primaryIssue;
        QJsonArray secondaryIssues;
        for (const QString& issue : m_snapshot.audioVideoSyncMetrics.secondaryIssues) {
            secondaryIssues.append(issue);
        }

        // If no primary issue, generate based on status
        if (primaryIssue.isEmpty()) {
            switch (m_snapshot.audioVideoSyncMetrics.status) {
            case SyncStatus::SYNCHRONIZED:
                primaryIssue = "No sync issues detected";
                break;
            case SyncStatus::MILD_DESYNC: {
                const double delay = m_snapshot.audioVideoSyncMetrics.videoToAudioDelayMs;
                primaryIssue = QString("Audio is %1ms %2, consider adjusting buffer sizes")
                    .arg(qAbs(delay), 0, 'f', 1)
                    .arg(delay > 0 ? "delayed" : "advanced");
                break;
            }
            case SyncStatus::SEVERE_DESYNC:
                primaryIssue = "Critical sync issue detected, investigate audio/video sources";
                break;
            case SyncStatus::AUDIO_ONLY:
                primaryIssue = "Audio stream present but no video detected";
                break;
            case SyncStatus::VIDEO_ONLY:
                primaryIssue = "Video stream present but no audio detected";
                break;
            case SyncStatus::WAITING_FOR_DATA:
                primaryIssue = "Waiting for sufficient data to establish sync";
                break;
            default:
                primaryIssue = "Sync status unknown";
                break;
            }
        }

        currentSync["primary_issue"] = primaryIssue;
        currentSync["secondary_issues"] = secondaryIssues;

        // Historical samples
        QJsonArray historicalSamples = audioVideoSyncHistoryToJson(m_snapshot.audioVideoSyncHistory, sampleLimit);

        // Generate recommendations
        QJsonArray recommendations;
        if (m_snapshot.audioVideoSyncMetrics.status == SyncStatus::SYNCHRONIZED) {
            recommendations.append("Current sync quality is good");
            recommendations.append("Audio and video are well aligned");
        } else if (m_snapshot.audioVideoSyncMetrics.status == SyncStatus::MILD_DESYNC) {
            const double delay = m_snapshot.audioVideoSyncMetrics.videoToAudioDelayMs;
            recommendations.append(QString("Current A/V delay is %1ms").arg(delay, 0, 'f', 1));
            if (m_snapshot.audioVideoSyncMetrics.maxDelayMs > 150.0) {
                recommendations.append("Consider increasing audio buffer size");
            }
            if (m_snapshot.audioVideoSyncMetrics.maxDelayMs > 200.0) {
                recommendations.append("Monitor network jitter and packet loss");
            }
        } else if (m_snapshot.audioVideoSyncMetrics.status == SyncStatus::SEVERE_DESYNC) {
            recommendations.append("Severe desynchronization detected");
            recommendations.append("Check audio and video source timing");
            recommendations.append("Verify network stability and buffer configurations");
        } else if (m_snapshot.audioVideoSyncMetrics.status == SyncStatus::AUDIO_ONLY) {
            recommendations.append("Audio stream is present");
            recommendations.append("Verify video source is configured and transmitting");
        } else if (m_snapshot.audioVideoSyncMetrics.status == SyncStatus::VIDEO_ONLY) {
            recommendations.append("Video stream is present");
            recommendations.append("Verify audio source is configured and transmitting");
        } else {
            recommendations.append("Insufficient data to analyze sync status");
            recommendations.append("Wait for stream to stabilize");
        }

        // Summary
        QString summary;
        if (m_snapshot.audioVideoSyncMetrics.status == SyncStatus::SYNCHRONIZED) {
            summary = "Audio and video streams are synchronized within acceptable limits";
        } else if (m_snapshot.audioVideoSyncMetrics.status == SyncStatus::MILD_DESYNC) {
            summary = QString("Mild desynchronization detected with %1ms delay")
                .arg(qAbs(m_snapshot.audioVideoSyncMetrics.videoToAudioDelayMs), 0, 'f', 1);
        } else if (m_snapshot.audioVideoSyncMetrics.status == SyncStatus::SEVERE_DESYNC) {
            summary = "Severe desynchronization requires investigation";
        } else if (m_snapshot.audioVideoSyncMetrics.status == SyncStatus::AUDIO_ONLY) {
            summary = "Only audio stream detected";
        } else if (m_snapshot.audioVideoSyncMetrics.status == SyncStatus::VIDEO_ONLY) {
            summary = "Only video stream detected";
        } else {
            summary = "Sync status not yet available";
        }

        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["audio_stream"] = audioStream;
        result["current_sync"] = currentSync;
        result["historical_samples"] = historicalSamples;
        result["recommendations"] = recommendations;
        result["summary"] = summary;
        result["sample_limit"] = sampleLimit;
        result["include_waveform_stats"] = includeWaveformStats;
        return result;
    }

    return fail(QString("unknown local AI tool: %1").arg(toolName));
}

QJsonObject AiEvidenceProvider::buildContextSnapshot(bool includeSensitive) const
{
    // Widened windows so reasoning models receive enough evidence to derive their own conclusions
    // rather than starving on the most recent dozen samples. Pruning to the byte budget happens
    // downstream in AiAnalysisOrchestrator::pruneContextToBudget if the resulting JSON is still
    // too large for the chosen model.
    constexpr int kMaxRecentQosSamples = 32;
    constexpr int kQosWindow = 80;
    constexpr int kMaxRecentNalus = 200;
    constexpr int kMaxRecentPackets = 120;
    constexpr int kPacketScanWindow = 800;
    constexpr int kMaxPacketIssues = 48;

    QJsonObject root;
    root["schema_version"] = "ai_context.v3";
    root["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    root["limitations"] = QJsonArray{
        "audio metadata only; no audio decode/playback pipeline",
        "online model invocation disabled by default",
        "bounded summary only; raw packet payloads, full captures, and full video frames are not included",
        "raw evidence is available only through bounded tools such as raw_evidence_bundle, packet_window, gop_nalu_window, signaling_window, and diagnostic_event_window",
        "packet and NALU evidence is capped to recent windows to protect UI responsiveness and model context size",
        "diagnostic events are summarized in context; use diagnostic_event_window with category/severity/time filters for bounded forensics",
        "raw diagnostic event excerpts require include_raw=true and include_sensitive=true, and remain truncated"
    };

    QJsonObject summary;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 elapsedMs = (m_snapshot.sessionStartTimeMs > 0 && m_snapshot.isAnalyzing)
        ? qMax<qint64>(0, nowMs - m_snapshot.sessionStartTimeMs)
        : 0;
    summary["target_url"] = includeSensitive ? m_snapshot.targetUrl : m_snapshot.redactedTargetUrl;
    summary["active_url"] = includeSensitive ? m_snapshot.activeUrl : m_snapshot.redactedActiveUrl;
    summary["is_running"] = m_snapshot.isAnalyzing;
    summary["started_at"] = m_snapshot.sessionStartTimeMs > 0
        ? QDateTime::fromMSecsSinceEpoch(m_snapshot.sessionStartTimeMs).toString(Qt::ISODate)
        : QString();
    summary["elapsed_ms"] = QString::number(elapsedMs);
    summary["elapsed_seconds"] = elapsedMs / 1000.0;
    summary["status"] = m_snapshot.statusText.isEmpty() ? QString("unknown") : m_snapshot.statusText;
    summary["qos_sample_count"] = m_snapshot.qosSamples.size();
    summary["gop_sample_count"] = m_snapshot.gopHistory.size();
    summary["packet_window_count"] = m_snapshot.packetManager ? static_cast<int>(qMin<size_t>(m_snapshot.packetManager->count(), kPacketScanWindow)) : 0;

    const AssessmentSnapshot assessmentSnapshot = buildAssessmentSnapshot(buildScoresContext(m_snapshot));

    QJsonObject signalingSummary;
    const QVector<SignalingRecord> signalingRecords = m_snapshot.analyzer ? m_snapshot.analyzer->getSignalingRecords() : QVector<SignalingRecord>();
    int keepaliveCount = 0;
    int errorCount = 0;
    int responseCount = 0;
    QString latestState = m_snapshot.isAnalyzing ? "waiting" : "idle";
    QString latestMethod;
    int latestStatusCode = 0;
    qint64 latestLatencyMs = 0;
    const int start = qMax(0, signalingRecords.size() - 120);
    for (int i = start; i < signalingRecords.size(); ++i) {
        const auto& rec = signalingRecords.at(i);
        if (isKeepAliveRecord(rec)) ++keepaliveCount;
        if (rec.statusCode >= 400) ++errorCount;
        if (rec.statusCode > 0) ++responseCount;
        latestState = rtspStateFromRecord(rec);
        latestMethod = rec.method;
        latestStatusCode = rec.statusCode;
        latestLatencyMs = rec.latencyMs;
    }
    signalingSummary["record_count"] = signalingRecords.size();
    signalingSummary["keepalive_count"] = keepaliveCount;
    signalingSummary["error_count"] = errorCount;
    signalingSummary["response_count"] = responseCount;
    signalingSummary["latest_state"] = latestState;
    signalingSummary["latest_state_label"] = describeRtspState(latestState);
    signalingSummary["latest_method"] = latestMethod;
    signalingSummary["latest_status_code"] = latestStatusCode;
    signalingSummary["latest_latency_ms"] = latestLatencyMs;
    root["signaling_summary"] = signalingSummary;
    summary["rtsp_state"] = signalingSummary.value("latest_state_label").toString("waiting");
    summary["rtsp_state_raw"] = signalingSummary.value("latest_state").toString("waiting");
    root["session_summary"] = summary;

    QJsonObject sdpSummary;
    sdpSummary["version"] = m_snapshot.lastSdpInfo.version;
    sdpSummary["session_name"] = m_snapshot.lastSdpInfo.sessionName;
    sdpSummary["connection_addr"] = m_snapshot.lastSdpInfo.connectionAddr;
    sdpSummary["has_warnings"] = m_snapshot.lastSdpInfo.hasWarnings;
    sdpSummary["warnings"] = QJsonArray::fromStringList(m_snapshot.lastSdpInfo.warnings.mid(0, 12));
    const QString sdpSummaryText = summarizeSdpInfo(m_snapshot.lastSdpInfo);
    sdpSummary["summary"] = sdpSummaryText;
    QJsonArray mediaStreams;
    for (const auto& media : m_snapshot.lastSdpInfo.mediaStreams) {
        QJsonObject mediaObj;
        mediaObj["media_type"] = media.mediaType;
        mediaObj["transport"] = media.transport;
        mediaObj["payload_type"] = media.payloadType;
        mediaObj["codec"] = media.codec;
        mediaObj["clock_rate"] = media.clockRate;
        mediaObj["profile_level_id"] = media.profileLevelId;
        mediaObj["control_url"] = media.controlUrl;
        mediaObj["has_sprop_parameter_sets"] = !media.spropParameterSets.isEmpty();
        QJsonObject attrs;
        int attrCount = 0;
        for (auto it = media.attributes.constBegin(); it != media.attributes.constEnd() && attrCount < 16; ++it, ++attrCount) {
            attrs[it.key()] = it.value().left(600);
        }
        mediaObj["attributes"] = attrs;
        mediaStreams.append(mediaObj);
    }
    sdpSummary["media_streams"] = mediaStreams;
    sdpSummary["raw_sdp_excerpt"] = m_snapshot.lastSdpInfo.rawLines.join("\n").left(4000);
    root["sdp_summary"] = sdpSummary;

    QJsonObject scoreSummary;
    scoreSummary["overall"] = assessmentSnapshot.overallScore;
    scoreSummary["category"] = assessmentSnapshot.category;
    scoreSummary["compliance"] = assessmentSnapshot.compliance.overallScore;
    scoreSummary["transport"] = assessmentSnapshot.transport.overallScore;
    scoreSummary["transport_confidence"] = confidenceLevelLabel(assessmentSnapshot.transport.confidence);
    scoreSummary["codec"] = assessmentSnapshot.codec.overallScore;
    root["score_summary"] = scoreSummary;

    QJsonObject qosSummary;
    QJsonArray qosSamples;
    if (!m_snapshot.qosSamples.isEmpty()) {
        const int recentStart = qMax(0, m_snapshot.qosSamples.size() - kMaxRecentQosSamples);
        double sumLossRate = 0.0;
        double sumJitter = 0.0;
        double sumBitrate = 0.0;
        double maxLossRate = 0.0;
        double maxJitter = 0.0;
        double minBitrate = std::numeric_limits<double>::max();
        for (int i = recentStart; i < m_snapshot.qosSamples.size(); ++i) {
            const RTPStats& sample = m_snapshot.qosSamples.at(i);
            const double lossRate = sample.totalPackets > 0
                ? (static_cast<double>(sample.lostPackets) * 100.0 / static_cast<double>(sample.totalPackets))
                : 0.0;
            maxLossRate = qMax(maxLossRate, lossRate);
            maxJitter = qMax(maxJitter, sample.jitterMs);
            minBitrate = qMin(minBitrate, sample.bitrateKbps);
            sumLossRate += lossRate;
            sumJitter += sample.jitterMs;
            sumBitrate += sample.bitrateKbps;

            QJsonObject sampleObj;
            sampleObj["pps"] = static_cast<qint64>(sample.totalPackets);
            sampleObj["bitrate_kbps"] = sample.bitrateKbps;
            sampleObj["rtp_loss_rate_pct"] = lossRate;
            sampleObj["jitter_ms"] = sample.jitterMs;
            sampleObj["buffer_watermark_ms"] = 0.0;
            qosSamples.append(sampleObj);
        }
        const int windowSize = qosSamples.size();
        qosSummary["window_size"] = windowSize;
        qosSummary["avg_loss_rate_pct"] = windowSize > 0 ? sumLossRate / windowSize : 0.0;
        qosSummary["max_loss_rate_pct"] = maxLossRate;
        qosSummary["avg_jitter_ms"] = windowSize > 0 ? sumJitter / windowSize : 0.0;
        qosSummary["max_jitter_ms"] = maxJitter;
        qosSummary["avg_bitrate_kbps"] = windowSize > 0 ? sumBitrate / windowSize : 0.0;
        qosSummary["min_bitrate_kbps"] = windowSize > 0 && minBitrate != std::numeric_limits<double>::max()
            ? minBitrate
            : 0.0;
        qosSummary["latest"] = qosSamples.isEmpty() ? QJsonObject() : qosSamples.last().toObject();
        qosSummary["samples"] = qosSamples;
    } else {
        qosSummary["window_size"] = 0;
        qosSummary["avg_loss_rate_pct"] = 0.0;
        qosSummary["max_loss_rate_pct"] = 0.0;
        qosSummary["avg_jitter_ms"] = 0.0;
        qosSummary["max_jitter_ms"] = 0.0;
        qosSummary["avg_bitrate_kbps"] = 0.0;
        qosSummary["min_bitrate_kbps"] = 0.0;
        qosSummary["latest"] = QJsonObject();
        qosSummary["samples"] = QJsonArray();
    }
    root["qos_summary"] = qosSummary;
    root["qos_network_summary"] = qosSummary;

    QJsonObject streamHealthSummary;
    streamHealthSummary["source_type"] = "stream_health_summary";
    streamHealthSummary["source_id"] = "shared.stream_health_summary";
    streamHealthSummary["source_scope"] = "shared_diagnostics";
    streamHealthSummary["rtsp_url"] = includeSensitive ? m_snapshot.activeUrl : m_snapshot.redactedActiveUrl;
    streamHealthSummary["runtime_seconds"] = summary.value("elapsed_seconds").toDouble();
    streamHealthSummary["runtime_ms"] = summary.value("elapsed_ms").toString();
    streamHealthSummary["status"] = summary.value("status").toString("unknown");
    streamHealthSummary["rtsp_state"] = summary.value("rtsp_state").toString("waiting");
    streamHealthSummary["transport"] = QJsonObject{
        {"pps", qosSummary.value("latest").toObject().value("pps").toDouble()},
        {"bitrate_kbps", qosSummary.value("latest").toObject().value("bitrate_kbps").toDouble()},
        {"packet_loss_rate_pct", qosSummary.value("latest").toObject().value("rtp_loss_rate_pct").toDouble()},
        {"jitter_ms", qosSummary.value("latest").toObject().value("jitter_ms").toDouble()},
        {"buffer_watermark_ms", qosSummary.value("latest").toObject().value("buffer_watermark_ms").toDouble()}
    };
    streamHealthSummary["transport_latest"] = qosSummary.value("latest");
    streamHealthSummary["transport_window"] = QJsonObject{
        {"window_size", qosSummary.value("window_size").toInt()},
        {"avg_loss_rate_pct", qosSummary.value("avg_loss_rate_pct").toDouble()},
        {"max_loss_rate_pct", qosSummary.value("max_loss_rate_pct").toDouble()},
        {"avg_jitter_ms", qosSummary.value("avg_jitter_ms").toDouble()},
        {"max_jitter_ms", qosSummary.value("max_jitter_ms").toDouble()},
        {"avg_bitrate_kbps", qosSummary.value("avg_bitrate_kbps").toDouble()},
        {"min_bitrate_kbps", qosSummary.value("min_bitrate_kbps").toDouble()}
    };
    streamHealthSummary["sdp_summary"] = sdpSummary.value("summary").toString();
    streamHealthSummary["sdp_media_stream_count"] = sdpSummary.value("media_streams").toArray().size();
    streamHealthSummary["packet_window_count"] = summary.value("packet_window_count").toInt();
    streamHealthSummary["assessment_category"] = scoreSummary.value("category").toString("unknown");
    streamHealthSummary["assessment_overall_score"] = scoreSummary.value("overall").toDouble();
    root["stream_health_summary"] = streamHealthSummary;

    QJsonObject assessmentSummary;
    assessmentSummary["overall_score"] = assessmentSnapshot.overallScore;
    assessmentSummary["category"] = assessmentSnapshot.category;
    assessmentSummary["category_color"] = assessmentSnapshot.categoryColor;
    assessmentSummary["compliance_score"] = assessmentSnapshot.compliance.overallScore;
    assessmentSummary["transport_score"] = assessmentSnapshot.transport.overallScore;
    assessmentSummary["codec_score"] = assessmentSnapshot.codec.overallScore;
    assessmentSummary["audio_score"] = assessmentSnapshot.audio.hasAudioTrack
        ? assessmentSnapshot.audio.overallScore
        : QJsonValue(QJsonValue::Null);
    assessmentSummary["audio_has_track"] = assessmentSnapshot.audio.hasAudioTrack;
    assessmentSummary["audio_stream_integrity"] = assessmentSnapshot.audio.streamIntegrity;
    assessmentSummary["audio_sync_alignment"] = assessmentSnapshot.audio.syncAlignment;
    assessmentSummary["audio_continuity"] = assessmentSnapshot.audio.continuity;
    assessmentSummary["audio_packet_loss_rate"] = assessmentSnapshot.audio.packetLossRate;
    assessmentSummary["audio_jitter_ms"] = assessmentSnapshot.audio.jitterMs;
    assessmentSummary["audio_delay_ms"] = assessmentSnapshot.audio.delayMs;
    assessmentSummary["compliance_confidence"] = assessmentSnapshot.compliance.confidenceLevels.isEmpty()
        ? QString("level_c")
        : QString("mixed");
    assessmentSummary["transport_confidence"] = confidenceLevelLabel(assessmentSnapshot.transport.confidence);
    assessmentSummary["codec_has_sdp_parameters"] = assessmentSnapshot.codec.hasSdpParameters;
    assessmentSummary["codec_transmission_mode"] = parameterSetModeLabel(assessmentSnapshot.codec.transmissionMode);

    QJsonArray activeDeductions;
    for (auto it = assessmentSnapshot.compliance.deductionDetails.begin(); it != assessmentSnapshot.compliance.deductionDetails.end(); ++it) {
        activeDeductions.append(deductionToJson(it.key(), it.value(), assessmentSnapshot.compliance));
    }
    assessmentSummary["active_deductions"] = activeDeductions;

    QJsonArray matrixRows;
    for (const auto& row : assessmentSnapshot.matrixRows) {
        QJsonObject rowObj;
        rowObj["failed"] = row.failed;
        rowObj["dimension"] = row.dimension;
        rowObj["checkpoint"] = row.checkpoint;
        rowObj["standard"] = row.standard;
        rowObj["evidence"] = row.evidence;
        rowObj["score"] = row.score;
        matrixRows.append(rowObj);
    }
    assessmentSummary["matrix_rows"] = matrixRows;
    root["assessment_summary"] = assessmentSummary;

    QJsonObject audioSummary;
    audioSummary["audio_stream"] = audioStreamInfoToJson(m_snapshot.audioStreamInfo);
    audioSummary["current_sync"] = audioVideoSyncMetricsToJson(m_snapshot.audioVideoSyncMetrics);
    audioSummary["historical_samples"] = audioVideoSyncHistoryToJson(m_snapshot.audioVideoSyncHistory, 120);
    audioSummary["historical_sample_count"] = m_snapshot.audioVideoSyncHistory.size();
    root["audio_video_sync_summary"] = audioSummary;

    int idrCount = 0;
    int pCount = 0;
    int bCount = 0;
    int spsCount = 0;
    int ppsCount = 0;
    int vpsCount = 0;
    int seiCount = 0;
    int invalidCount = 0;
    qint64 lastIdr = 0;
    qint64 maxIdrGap = 0;
    qint64 sumIdrGap = 0;
    int idrGapCount = 0;
    QJsonArray recentNalus;
    const int naluStart = qMax(0, m_snapshot.gopHistory.size() - kMaxRecentNalus);
    for (int i = 0; i < m_snapshot.gopHistory.size(); ++i) {
        const auto& info = m_snapshot.gopHistory.at(i);
        switch (info.type) {
        case NALUType::IDR:
            ++idrCount;
            if (lastIdr > 0 && info.timestampMs > lastIdr) {
                const qint64 gap = info.timestampMs - lastIdr;
                maxIdrGap = qMax(maxIdrGap, gap);
                sumIdrGap += gap;
                ++idrGapCount;
            }
            lastIdr = info.timestampMs;
            break;
        case NALUType::P_Slice:
        case NALUType::Slice:
            ++pCount;
            break;
        case NALUType::B_Slice:
            ++bCount;
            break;
        case NALUType::SPS:
            ++spsCount;
            break;
        case NALUType::PPS:
            ++ppsCount;
            break;
        case NALUType::VPS:
            ++vpsCount;
            break;
        case NALUType::SEI:
            ++seiCount;
            break;
        default:
            break;
        }
        if (!info.complianceValid) {
            ++invalidCount;
        }
        if (i >= naluStart) {
            QJsonObject nalu;
            nalu["pts_ms"] = QString::number(info.timestampMs);
            nalu["type"] = naluTypeLabel(info);
            nalu["size_bytes"] = info.size;
            nalu["video_frame_no"] = QString::number(info.videoFrameNo);
            nalu["gop_index"] = QString::number(info.gopIndex);
            nalu["keyframe"] = info.isKeyFrame;
            nalu["compliance_valid"] = info.complianceValid;
            if (!info.complianceValid) {
                nalu["compliance_error"] = info.complianceError.left(300);
            }
            recentNalus.append(nalu);
        }
    }

    QJsonObject gopSummary;
    gopSummary["source_type"] = "gop_video_diagnostics";
    gopSummary["source_id"] = "shared.gop_video_diagnostics";
    gopSummary["source_scope"] = "shared_diagnostics";
    gopSummary["source_partition"] = QJsonArray{
        "frame_sequence",
        "gop_span",
        "decoder_flags",
        "packet_health"
    };
    gopSummary["total_cached_nalus"] = m_snapshot.gopHistory.size();
    gopSummary["idr_count"] = idrCount;
    gopSummary["p_slice_count"] = pCount;
    gopSummary["b_slice_count"] = bCount;
    gopSummary["sps_count"] = spsCount;
    gopSummary["pps_count"] = ppsCount;
    gopSummary["vps_count"] = vpsCount;
    gopSummary["sei_count"] = seiCount;
    gopSummary["invalid_nalu_count"] = invalidCount;
    gopSummary["avg_idr_interval_ms"] = idrGapCount > 0 ? sumIdrGap / double(idrGapCount) : 0.0;
    gopSummary["max_idr_interval_ms"] = QString::number(maxIdrGap);
    gopSummary["recent_nalu_sequence"] = recentNalus;
    QJsonArray gopEvidence;
    if (idrCount == 0 && !m_snapshot.gopHistory.isEmpty()) {
        gopEvidence.append("No IDR NALU observed in the bounded GOP/NALU cache.");
    }
    if (maxIdrGap > 5000) {
        gopEvidence.append(QString("Max observed IDR interval exceeds 5000 ms: %1 ms.").arg(maxIdrGap));
    }
    if (invalidCount > 0) {
        gopEvidence.append(QString("NALU compliance failures observed: %1.").arg(invalidCount));
    }
    gopSummary["diagnostic_evidence"] = gopEvidence;
    root["gop_video_diagnostics"] = gopSummary;

    QJsonObject packetLayer;
    if (m_snapshot.packetManager) {
        const size_t totalPackets = m_snapshot.packetManager->count();
        const size_t scanCount = qMin<size_t>(totalPackets, kPacketScanWindow);
        const size_t scanStart = totalPackets > scanCount ? totalPackets - scanCount : 0;
        QMap<QString, int> protocolCounts;
        QMap<QString, int> truthCounts;
        int seqGapPackets = 0;
        int damagedPackets = 0;
        int criticalPackets = 0;
        QJsonArray packetIssues;
        QJsonArray recentPackets;

        for (size_t i = scanStart; i < totalPackets; ++i) {
            const PacketSummary packet = m_snapshot.packetManager->getAt(i);
            const QString protocol = packet.protocol.isEmpty() ? "Unknown" : packet.protocol;
            protocolCounts[protocol] += 1;
            truthCounts[truthSourceLabel(packet.truthSource)] += 1;
            if (packet.hasSeqGap) {
                ++seqGapPackets;
            }
            if (packet.healthStatus == PacketSummary::DAMAGED) {
                ++damagedPackets;
            } else if (packet.healthStatus == PacketSummary::CRITICAL) {
                ++criticalPackets;
            }
            if ((packet.hasSeqGap || packet.healthStatus != PacketSummary::HEALTHY) && packetIssues.size() < kMaxPacketIssues) {
                QJsonObject issue;
                issue["frame_number"] = QString::number(packet.frameNumber);
                issue["timestamp_sec"] = packet.timestamp;
                issue["protocol"] = protocol;
                issue["rtp_seq"] = packet.rtpSeq;
                issue["loss_count"] = packet.lossCount;
                issue["health"] = packetHealthLabel(packet.healthStatus);
                issue["truth_source"] = truthSourceLabel(packet.truthSource);
                issue["info"] = packet.info.left(500);
                packetIssues.append(issue);
            }
            if (totalPackets - i <= kMaxRecentPackets) {
                QJsonObject recent;
                recent["frame_number"] = QString::number(packet.frameNumber);
                recent["timestamp_sec"] = packet.timestamp;
                recent["src"] = includeSensitive ? packet.srcIp : QString("[redacted]");
                recent["dst"] = includeSensitive ? packet.dstIp : QString("[redacted]");
                recent["protocol"] = protocol;
                recent["length"] = static_cast<int>(packet.length);
                recent["rtp_seq"] = packet.rtpSeq;
                recent["video_frame_no"] = QString::number(packet.videoFrameNo);
                recent["nalu_type"] = packet.naluType;
                recent["keyframe"] = packet.isKeyframe;
                recent["fu_start"] = packet.fuStart;
                recent["fu_end"] = packet.fuEnd;
                recent["complete"] = packet.isComplete;
                recent["health"] = packetHealthLabel(packet.healthStatus);
                recent["info"] = packet.info.left(500);
                recentPackets.append(recent);
            }
        }

        QJsonObject protocolDistribution;
        for (auto it = protocolCounts.constBegin(); it != protocolCounts.constEnd(); ++it) {
            protocolDistribution[it.key()] = it.value();
        }
        QJsonObject truthDistribution;
        for (auto it = truthCounts.constBegin(); it != truthCounts.constEnd(); ++it) {
            truthDistribution[it.key()] = it.value();
        }
        packetLayer["total_cached_packets"] = static_cast<int>(qMin<size_t>(totalPackets, INT_MAX));
        packetLayer["scan_window"] = static_cast<int>(scanCount);
        packetLayer["protocol_distribution"] = protocolDistribution;
        packetLayer["truth_source_distribution"] = truthDistribution;
        packetLayer["seq_gap_packets"] = seqGapPackets;
        packetLayer["damaged_packets"] = damagedPackets;
        packetLayer["critical_packets"] = criticalPackets;
        packetLayer["key_issues"] = packetIssues;
        packetLayer["recent_packets"] = recentPackets;
    }
    root["packet_protocol_layer_summary"] = packetLayer;

    QJsonObject rawEvidenceIndex;
    rawEvidenceIndex["packet_windows_available"] = m_snapshot.packetManager ? static_cast<qint64>(m_snapshot.packetManager->count()) : 0;
    rawEvidenceIndex["nalu_windows_available"] = m_snapshot.gopHistory.size();
    rawEvidenceIndex["diagnostic_event_windows_available"] = m_snapshot.diagnosticEvents.size();
    rawEvidenceIndex["signaling_windows_available"] = m_snapshot.analyzer ? m_snapshot.analyzer->getSignalingRecords().size() : 0;
    rawEvidenceIndex["sdp_streams_available"] = m_snapshot.lastSdpInfo.mediaStreams.size();
    rawEvidenceIndex["raw_bundle_tool"] = "raw_evidence_bundle";
    rawEvidenceIndex["missing_packet_source"] = m_snapshot.packetManager ? QString() : "packet manager unavailable";
    rawEvidenceIndex["missing_nalu_source"] = m_snapshot.gopHistory.isEmpty() ? "NALU history empty" : QString();
    rawEvidenceIndex["missing_event_source"] = m_snapshot.diagnosticEvents.isEmpty() ? "diagnostic events empty" : QString();
    root["raw_evidence_index"] = rawEvidenceIndex;

    QJsonObject deepSummary;
    deepSummary["source_type"] = "deep_analysis_summary";
    deepSummary["source_id"] = "shared.deep_analysis_summary";
    deepSummary["source_scope"] = "shared_diagnostics";
    deepSummary["source_partition"] = QJsonArray{
        "recent_nalus",
        "discovered_protocols"
    };
    QStringList discoveredProtocols;
    for (auto it = m_snapshot.protocolDistribution.constBegin(); it != m_snapshot.protocolDistribution.constEnd(); ++it) {
        if (it.value() > 0.0) {
            discoveredProtocols << it.key();
        }
    }
    discoveredProtocols.sort();
    deepSummary["discovered_protocols"] = QJsonArray::fromStringList(discoveredProtocols);
    root["deep_analysis_summary"] = deepSummary;

    QJsonArray anomalies;
    const int maxAnomalies = qMin(20, m_snapshot.anomalySnapshots.size());
    for (int i = qMax(0, m_snapshot.anomalySnapshots.size() - maxAnomalies); i < m_snapshot.anomalySnapshots.size(); ++i) {
        anomalies.append(m_snapshot.anomalySnapshots.at(i));
    }
    QJsonObject signalingEvidence;
    signalingEvidence["source_type"] = "signaling_shadow_log";
    signalingEvidence["source_id"] = "signaling.shadow.latest";
    signalingEvidence["record_count"] = m_snapshot.signalingShadowLog.isEmpty() ? 0 : m_snapshot.signalingShadowLog.count('\n') + 1;
    signalingEvidence["excerpt_char_limit"] = 4000;
    signalingEvidence["excerpt"] = m_snapshot.signalingShadowLog.left(4000);

    QJsonObject evidenceSchema;
    evidenceSchema["schema_version"] = "evidence_schema.v2";
    evidenceSchema["bounded"] = true;
    evidenceSchema["field_naming"] = "snake_case";
    evidenceSchema["time_unit"] = "milliseconds unless key suffix is _sec or _seconds";
    evidenceSchema["rate_unit"] = "percent for keys ending with _pct; kilobits per second for bitrate_kbps";
    evidenceSchema["sensitive_fields"] = includeSensitive ? "included" : "redacted";
    evidenceSchema["primary_sections"] = QJsonArray{
        "session_summary",
        "score_summary",
        "assessment_summary",
        "qos_network_summary",
        "audio_video_sync_summary",
        "sdp_summary",
        "gop_video_diagnostics",
        "packet_protocol_layer_summary",
        "deep_analysis_summary",
        "diagnostic_event_timeline",
        "event_timeline"
    };
    evidenceSchema["local_tools"] = QJsonArray{
        "raw_evidence_bundle",
        "audio_video_sync_status",
        "diagnostic_event_window",
        "packet_window",
        "gop_nalu_window",
        "signaling_window",
        "assessment_details",
        "sdp_semantic_diff",
        "event_timeline"
    };
    evidenceSchema["reserved_interfaces"] = QJsonArray();

    QJsonArray evidenceSummary;
    auto appendEvidenceSummary = [&evidenceSummary](const QString& sourceType,
                                                    const QString& sourceId,
                                                    const QString& title,
                                                    int count,
                                                    const QString& unit,
                                                    const QString& confidence,
                                                    const QString& notes) {
        QJsonObject item;
        item["source_type"] = sourceType;
        item["source_id"] = sourceId;
        item["title"] = title;
        item["count"] = count;
        item["unit"] = unit;
        item["confidence"] = confidence;
        item["notes"] = notes;
        evidenceSummary.append(item);
    };
    appendEvidenceSummary("qos", "qos_network_summary.recent_samples",
                          "Recent QoS samples", qosSamples.size(), "samples",
                          qosSamples.isEmpty() ? "low" : "medium",
                          QString("Latest %1 samples plus aggregate window fields.").arg(kMaxRecentQosSamples));
    appendEvidenceSummary("stream_health", "stream_health_summary",
                          "Stream health summary", 1, "summary",
                          "high",
                          "Single authoritative stream health contract for runtime, transport, SDP, and assessment context.");
    appendEvidenceSummary("audio_sync", "audio_video_sync_summary.historical_samples",
                          "Audio/video sync samples", qMin(120, m_snapshot.audioVideoSyncHistory.size()), "samples",
                          m_snapshot.audioVideoSyncHistory.isEmpty() ? "low" : "medium",
                          "Real audio stream metadata plus current sync metrics and bounded history.");
    appendEvidenceSummary("sdp", "sdp_summary.media_streams",
                          "SDP media streams", mediaStreams.size(), "streams",
                          mediaStreams.isEmpty() ? "low" : "high",
                          "Parsed SDP media descriptions and bounded attributes.");
    appendEvidenceSummary("gop", "gop_video_diagnostics.recent_nalu_sequence",
                          "Recent NALU sequence", recentNalus.size(), "nalus",
                          recentNalus.isEmpty() ? "low" : "medium",
                          QString("Latest %1 cached NALU records.").arg(kMaxRecentNalus));
    appendEvidenceSummary("packet", "packet_protocol_layer_summary.recent_packets",
                          "Recent packet summaries", packetLayer.value("recent_packets").toArray().size(), "packets",
                          packetLayer.isEmpty() ? "low" : "medium",
                          QString("Packet scan window capped at %1 records.").arg(kPacketScanWindow));
    appendEvidenceSummary("raw_evidence", "raw_evidence_index",
                          "Raw evidence bundle index", rawEvidenceIndex.value("packet_windows_available").toInt(), "windows",
                          rawEvidenceIndex.value("packet_windows_available").toInt() > 0 ? "medium" : "low",
                          "Cross-linked packet, NALU, signaling, and diagnostic event windows are available through raw_evidence_bundle.");
    appendEvidenceSummary("anomaly", "evidence.anomalies",
                          "Recent anomaly snapshots", anomalies.size(), "items",
                          anomalies.isEmpty() ? "low" : "medium",
                          "Latest bounded anomaly snapshots from the analyzer.");
    appendEvidenceSummary("signaling", "evidence.signaling_shadow",
                          "Signaling shadow excerpt", signalingEvidence.value("record_count").toInt(), "lines",
                          m_snapshot.signalingShadowLog.isEmpty() ? "low" : "medium",
                          "Excerpt is capped and may omit older signaling lines.");
    appendEvidenceSummary("assessment", "assessment_summary.active_deductions",
                          "Assessment deductions", activeDeductions.size(), "items",
                          activeDeductions.isEmpty() ? "low" : "high",
                          "Deterministic deduction details with ownership and source references.");
    appendEvidenceSummary("diagnostic_event", "diagnostic_event_timeline.recent_events",
                          "Diagnostic event timeline", qMin(20, m_snapshot.diagnosticEvents.size()), "events",
                          m_snapshot.diagnosticEvents.isEmpty() ? "low" : "medium",
                          "Context includes a bounded summary; use diagnostic_event_window for filtered event windows.");

    root["evidence_schema"] = evidenceSchema;
    root["evidence_summary"] = evidenceSummary;
    root["evidence"] = QJsonObject{
        {"anomalies", anomalies},
        {"signaling_shadow", signalingEvidence},
        {"signaling_shadow_excerpt", signalingEvidence.value("excerpt").toString()}
    };

    QJsonObject sharedContext;
    sharedContext["session_summary"] = summary;
    sharedContext["signaling_summary"] = signalingSummary;
    sharedContext["stream_health_summary"] = streamHealthSummary;
    sharedContext["score_summary"] = scoreSummary;
    sharedContext["assessment_summary"] = assessmentSummary;
    sharedContext["qos_network_summary"] = qosSummary;
    sharedContext["audio_video_sync_summary"] = audioSummary;
    sharedContext["sdp_summary"] = sdpSummary;
    sharedContext["gop_video_diagnostics"] = gopSummary;
    sharedContext["packet_protocol_layer_summary"] = packetLayer;
    sharedContext["diagnostic_event_timeline"] = buildDiagnosticEventTimeline(m_snapshot.diagnosticEvents, 20);
    sharedContext["evidence_summary"] = evidenceSummary;
    sharedContext["evidence"] = root.value("evidence").toObject();

    QJsonObject aiViewOverlay;
    aiViewOverlay["source_type"] = "ai_view_overlay";
    aiViewOverlay["source_id"] = "ai.analysis.sidebar";
    aiViewOverlay["source_scope"] = "tab_local_view_state";
    aiViewOverlay["source_freshness"] = "derived_on_demand";
    aiViewOverlay["preview_refresh_ms"] = m_snapshot.lastContextPreviewRefreshMs;
    aiViewOverlay["context_dirty"] = m_snapshot.contextDirty;
    aiViewOverlay["active_provider_index"] = m_snapshot.activeProviderIndex;
    aiViewOverlay["chat_message_count"] = m_snapshot.chatMessageCount;
    aiViewOverlay["last_tab_name"] = m_snapshot.lastTabName;

    root["context_layers"] = QJsonObject{
        {"shared", sharedContext},
        {"views", QJsonObject{
            {"ai_analysis", aiViewOverlay}
        }}
    };

    root["diagnostic_event_timeline"] = buildDiagnosticEventTimeline(m_snapshot.diagnosticEvents, 20);
    root["event_timeline"] = buildEventTimeline(m_snapshot.contextEvents, 20);

    // Tool usage hints — make it obvious to the model when to switch from summary fields to a
    // bounded fetch tool. Reduces the chance the model spends its token budget reasoning about
    // missing detail instead of asking for it.
    QJsonArray hints;
    auto addHint = [&hints](const QString& trigger, const QString& tool, const QString& example) {
        QJsonObject h;
        h["when"] = trigger;
        h["call"] = tool;
        h["example_arguments"] = example;
        hints.append(h);
    };
    addHint("need raw signaling exchange for a specific RTSP method or status code",
            "signaling_window",
            "{\"method\":\"DESCRIBE\"} or {\"status_code\":401}");
    addHint("need current audio stream metadata and A/V sync trend",
            "audio_video_sync_status",
            "{\"sample_limit\":120,\"include_waveform_stats\":true}");
    addHint("need full RTP/RTCP packet bytes for jitter/loss anomaly window",
            "packet_window",
            "{\"start_ms\":<t0>,\"end_ms\":<t1>,\"protocol\":\"RTP\"}");
    addHint("need detailed NALU sequence around a stall or freeze",
            "gop_nalu_window",
            "{\"start_index\":<i>,\"count\":120}");
    addHint("need diagnostic event excerpts beyond the summary (e.g. ERROR category)",
            "diagnostic_event_window",
            "{\"category\":\"transport\",\"severity\":\"error\"}");
    addHint("need the full evidence dump for a specific time slice",
            "raw_evidence_bundle",
            "{\"start_ms\":<t0>,\"end_ms\":<t1>}");
    root["available_tools_hint"] = hints;
    return root;
}

} // namespace nccs
