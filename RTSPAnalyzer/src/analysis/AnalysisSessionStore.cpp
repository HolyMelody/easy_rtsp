#include "analysis/AnalysisSessionStore.h"

#include <algorithm>

#include <QDateTime>
#include <QDebug>
#include <QSet>
#include <QStringList>
#include <QtGlobal>

namespace nccs {

namespace {

constexpr int kMaxPacketHistory = 1000000;
constexpr int kMaxNaluHistory = 1000;
constexpr int kMaxQosSamples = 120;
constexpr int kMaxDiagnosticEvents = 200;
constexpr int kMaxAnomalySnapshots = 20;
constexpr int kMaxFrameDiagnostics = 10000;
constexpr int kProtocolBucketSize = 256;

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

bool isRtpPacket(const PacketSummary& packet)
{
    return packet.protocol.contains("RTP", Qt::CaseInsensitive)
        || packet.rtpSeq != 0
        || packet.hasSeqGap;
}

QString endpointLabel(const QString& ip)
{
    return ip.trimmed();
}

QString streamKeyForPacket(const PacketSummary& packet)
{
    const QString src = endpointLabel(packet.srcIp);
    const QString dst = endpointLabel(packet.dstIp);
    if (!src.isEmpty() || !dst.isEmpty()) {
        return QString("flow:%1>%2").arg(src, dst);
    }
    return QString();
}

} // namespace

void AnalysisSessionStore::clear()
{
    m_packets.clear();
    m_protocolBuckets.clear();
    m_naluHistory.clear();
    m_gopSummaryItems.clear();
    m_qosSamples.clear();
    m_diagnosticEvents.clear();
    m_anomalySnapshots.clear();
    m_frameDiagnostics.clear();
    m_sdpInfo = SDPInfo();
    m_rtpStreams.clear();
    m_cachedRtpStreamSummary.clear();
    m_rtpStreamSummaryDirty = true;
    m_firstPacketSequence = 0;
    m_gopSummaryHistorySize = 0;
    m_gopSummaryRequiresFullRebuild = false;
}

void AnalysisSessionStore::addPacket(const PacketSummary& packet)
{
    const qint64 sequence = m_firstPacketSequence + m_packets.size();
    m_packets.append(packet);
    addPacketToProtocolBuckets(packet, sequence);
    if (m_packets.size() > kMaxPacketHistory) {
        const int removeCount = m_packets.size() - kMaxPacketHistory;
        m_packets.remove(0, removeCount);
        m_firstPacketSequence += removeCount;
        pruneProtocolBuckets();
    }
    updateFrameDiagnostics(packet);
    updateRtpStreamInventory(packet);
}

void AnalysisSessionStore::addNalu(const NALUInfo& info)
{
    m_naluHistory.append(info);
    trimNaluHistory();
    appendGopSummaryIncremental(info);
}

void AnalysisSessionStore::addRtpStats(const RTPStats& stats)
{
    m_qosSamples.append(stats);
    if (m_qosSamples.size() > kMaxQosSamples) {
        m_qosSamples.removeFirst();
    }

    for (auto it = m_rtpStreams.begin(); it != m_rtpStreams.end(); ++it) {
        RtpStreamInfo& stream = it.value();
        stream.jitterMs = stats.jitterMs;
        stream.bitrateKbps = stats.bitrateKbps;
        stream.hasJitter = true;
        stream.hasBitrate = true;
        if (stream.lossCount == 0 && stats.lostPackets > 0) {
            stream.lossCount = stats.lostPackets;
        }
        const quint64 denominator = stream.packetCount + stream.lossCount;
        stream.lossRatio = denominator > 0
            ? stream.lossCount * 100.0 / static_cast<double>(denominator)
            : 0.0;
    }
    m_rtpStreamSummaryDirty = true;
}

void AnalysisSessionStore::updateRtpStreamSdpInfo(const SDPInfo& sdpInfo)
{
    m_sdpInfo = sdpInfo;
    refreshRtpStreamSdpMetadata();
    m_rtpStreamSummaryDirty = true;
}

void AnalysisSessionStore::addDiagnosticEvent(const DiagnosticEvent& event)
{
    m_diagnosticEvents.append(event);
    if (m_diagnosticEvents.size() > kMaxDiagnosticEvents) {
        m_diagnosticEvents.remove(0, m_diagnosticEvents.size() - kMaxDiagnosticEvents);
    }

    if (!event.summary.isEmpty()) {
        const QString line = QString("### [%1]\n- Type: %2\n- Detail: %3\n")
            .arg(QDateTime::fromMSecsSinceEpoch(event.timestampMs).toString(Qt::ISODate),
                 event.type,
                 event.summary);
        m_anomalySnapshots.append(line);
        if (m_anomalySnapshots.size() > kMaxAnomalySnapshots) {
            m_anomalySnapshots.removeFirst();
        }
    }
}

int AnalysisSessionStore::packetCount() const
{
    return m_packets.size();
}

QVector<PacketSummary> AnalysisSessionStore::packetWindow(int start, int limit) const
{
    if (limit <= 0 || m_packets.isEmpty()) {
        return {};
    }
    const int boundedStart = qBound(0, start, m_packets.size());
    const int boundedEnd = qMin(m_packets.size(), boundedStart + limit);
    QVector<PacketSummary> result;
    result.reserve(boundedEnd - boundedStart);
    for (int i = boundedStart; i < boundedEnd; ++i) {
        result.append(m_packets.at(i));
    }
    return result;
}

QMap<QString, double> AnalysisSessionStore::protocolDistribution(int windowSize) const
{
    return protocolDistributionFromBuckets(windowSize);
}

QMap<QString, double> AnalysisSessionStore::protocolDistribution(int windowSize,
                                                                 const QString& filterSrc,
                                                                 const QString& filterDst,
                                                                 const QString& filterProto) const
{
    QMap<QString, double> stats;
    if (m_packets.isEmpty()) {
        return protocolDistributionByScan(windowSize, filterSrc, filterDst, filterProto);
    }

    const QString normalizedFilterSrc = filterSrc.trimmed();
    const QString normalizedFilterDst = filterDst.trimmed();
    const QString normalizedFilterProto = filterProto.trimmed();
    if (normalizedFilterSrc.isEmpty() && normalizedFilterDst.isEmpty() && normalizedFilterProto.isEmpty()) {
        return protocolDistributionFromBuckets(windowSize);
    }

    return protocolDistributionByScan(windowSize, normalizedFilterSrc, normalizedFilterDst, normalizedFilterProto);
}

QMap<QString, double> AnalysisSessionStore::protocolDistributionFromBuckets(int windowSize) const
{
    QMap<QString, double> stats;
    if (m_packets.isEmpty()) {
        qDebug() << "[AnalysisSessionStore][ProtocolDistribution]"
                 << "mode=cache"
                 << "window=" << qMax(1, windowSize)
                 << "packets=0"
                 << "buckets=0"
                 << "edgeScan=0";
        return protocolDistributionByScan(windowSize, QString(), QString(), QString());
    }

    const int window = qMax(1, windowSize);
    const qint64 currentEnd = m_firstPacketSequence + m_packets.size();
    const qint64 requestedStart = qMax<qint64>(m_firstPacketSequence, currentEnd - window);
    int edgeScanCount = 0;
    for (const ProtocolBucket& bucket : m_protocolBuckets) {
        const qint64 bucketStart = bucket.startSequence;
        const qint64 bucketEnd = bucket.startSequence + bucket.count;
        if (bucketEnd <= requestedStart || bucketStart >= currentEnd) {
            continue;
        }
        if (bucketStart >= requestedStart && bucketEnd <= currentEnd) {
            for (auto it = bucket.counts.constBegin(); it != bucket.counts.constEnd(); ++it) {
                stats[it.key()] = stats.value(it.key(), 0.0) + it.value();
            }
            continue;
        }
        const qint64 scanStart = qMax(bucketStart, requestedStart);
        const qint64 scanEnd = qMin(bucketEnd, currentEnd);
        for (qint64 sequence = scanStart; sequence < scanEnd; ++sequence) {
            const int index = static_cast<int>(sequence - m_firstPacketSequence);
            if (index < 0 || index >= m_packets.size()) {
                continue;
            }
            const QString bucketName = displayProtocolBucket(m_packets.at(index));
            stats[bucketName] = stats.value(bucketName, 0.0) + 1.0;
            ++edgeScanCount;
        }
    }

    qDebug() << "[AnalysisSessionStore][ProtocolDistribution]"
             << "mode=cache"
             << "window=" << window
             << "packets=" << qMin(window, m_packets.size())
             << "buckets=" << m_protocolBuckets.size()
             << "edgeScan=" << edgeScanCount;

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

QMap<QString, double> AnalysisSessionStore::protocolDistributionByScan(int windowSize,
                                                                       const QString& filterSrc,
                                                                       const QString& filterDst,
                                                                       const QString& filterProto) const
{
    QMap<QString, double> stats;
    const int window = qMax(1, windowSize);
    const int start = qMax(0, m_packets.size() - window);
    const QString normalizedFilterSrc = filterSrc.trimmed();
    const QString normalizedFilterDst = filterDst.trimmed();
    const QString normalizedFilterProto = filterProto.trimmed();
    for (int i = start; i < m_packets.size(); ++i) {
        const PacketSummary& packet = m_packets.at(i);
        if (!normalizedFilterSrc.isEmpty()
            && packet.srcIp != normalizedFilterSrc
            && !packet.srcIp.contains(normalizedFilterSrc, Qt::CaseInsensitive)) {
            continue;
        }
        if (!normalizedFilterDst.isEmpty()
            && packet.dstIp != normalizedFilterDst
            && !packet.dstIp.contains(normalizedFilterDst, Qt::CaseInsensitive)) {
            continue;
        }
        if (!normalizedFilterProto.isEmpty()
            && !packet.protocol.contains(normalizedFilterProto, Qt::CaseInsensitive)) {
            continue;
        }
        const QString bucket = displayProtocolBucket(packet);
        stats[bucket] = stats.value(bucket, 0.0) + 1.0;
    }

    qDebug() << "[AnalysisSessionStore][ProtocolDistribution]"
             << "mode=scan"
             << "window=" << window
             << "scannedRows=" << qMin(window, m_packets.size())
             << "filterSrc=" << normalizedFilterSrc
             << "filterDst=" << normalizedFilterDst
             << "filterProto=" << normalizedFilterProto;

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

void AnalysisSessionStore::addPacketToProtocolBuckets(const PacketSummary& packet, qint64 sequence)
{
    if (m_protocolBuckets.isEmpty()
        || m_protocolBuckets.last().count >= kProtocolBucketSize
        || sequence >= m_protocolBuckets.last().startSequence + kProtocolBucketSize) {
        ProtocolBucket bucket;
        bucket.startSequence = (sequence / kProtocolBucketSize) * kProtocolBucketSize;
        m_protocolBuckets.append(bucket);
    }

    ProtocolBucket& bucket = m_protocolBuckets.last();
    ++bucket.count;
    const QString bucketName = displayProtocolBucket(packet);
    bucket.counts[bucketName] = bucket.counts.value(bucketName, 0.0) + 1.0;
}

void AnalysisSessionStore::pruneProtocolBuckets()
{
    while (!m_protocolBuckets.isEmpty()
           && m_protocolBuckets.first().startSequence + m_protocolBuckets.first().count <= m_firstPacketSequence) {
        m_protocolBuckets.removeFirst();
    }
}

QVector<GopSummaryItem> AnalysisSessionStore::gopSummary() const
{
    if (m_gopSummaryRequiresFullRebuild || m_gopSummaryHistorySize != m_naluHistory.size()) {
        return buildGopSummaryItems();
    }
    return m_gopSummaryItems;
}

NaluSummary AnalysisSessionStore::naluSummary() const
{
    NaluSummary summary;
    summary.totalCount = m_naluHistory.size();
    qint64 lastIdr = 0;
    for (const auto& info : m_naluHistory) {
        switch (info.type) {
        case NALUType::IDR:
            ++summary.idrCount;
            if (lastIdr > 0 && info.timestampMs > lastIdr) {
                const qint64 gap = info.timestampMs - lastIdr;
                summary.maxIdrIntervalMs = qMax(summary.maxIdrIntervalMs, gap);
                summary.sumIdrIntervalMs += gap;
                ++summary.idrIntervalCount;
            }
            lastIdr = info.timestampMs;
            break;
        case NALUType::P_Slice:
        case NALUType::Slice:
            ++summary.pCount;
            break;
        case NALUType::B_Slice:
            ++summary.bCount;
            break;
        case NALUType::SPS:
            ++summary.spsCount;
            break;
        case NALUType::PPS:
            ++summary.ppsCount;
            break;
        case NALUType::VPS:
            ++summary.vpsCount;
            break;
        case NALUType::SEI:
            ++summary.seiCount;
            break;
        default:
            break;
        }
        if (!info.complianceValid) {
            ++summary.invalidCount;
        }
    }
    return summary;
}

QVector<RtpStreamInfo> AnalysisSessionStore::rtpStreamSummary() const
{
    if (!m_rtpStreamSummaryDirty) {
        return m_cachedRtpStreamSummary;
    }

    m_cachedRtpStreamSummary.clear();
    m_cachedRtpStreamSummary.reserve(m_rtpStreams.size());
    for (auto it = m_rtpStreams.constBegin(); it != m_rtpStreams.constEnd(); ++it) {
        m_cachedRtpStreamSummary.append(it.value());
    }
    std::sort(m_cachedRtpStreamSummary.begin(), m_cachedRtpStreamSummary.end(), [](const RtpStreamInfo& lhs, const RtpStreamInfo& rhs) {
        if (lhs.packetCount != rhs.packetCount) {
            return lhs.packetCount > rhs.packetCount;
        }
        return lhs.streamId < rhs.streamId;
    });
    m_rtpStreamSummaryDirty = false;
    return m_cachedRtpStreamSummary;
}

QVector<DiagnosticEvent> AnalysisSessionStore::diagnosticEvents() const
{
    return m_diagnosticEvents;
}

void AnalysisSessionStore::updateRtpStreamInventory(const PacketSummary& packet)
{
    if (!isRtpPacket(packet)) {
        return;
    }

    const QString key = streamKeyForPacket(packet);
    if (key.isEmpty()) {
        return;
    }

    RtpStreamInfo& stream = m_rtpStreams[key];
    if (stream.streamId.isEmpty()) {
        stream.streamId = key;
    }
    if (stream.srcEndpoint.isEmpty()) {
        stream.srcEndpoint = endpointLabel(packet.srcIp);
    }
    if (stream.dstEndpoint.isEmpty()) {
        stream.dstEndpoint = endpointLabel(packet.dstIp);
    }

    ++stream.packetCount;
    if (stream.firstSeq < 0) {
        stream.firstSeq = packet.rtpSeq;
    }
    stream.lastSeq = packet.rtpSeq;

    const qint64 seenMs = static_cast<qint64>(packet.timestamp * 1000.0);
    if (seenMs > 0) {
        if (stream.firstSeenMs == 0) {
            stream.firstSeenMs = seenMs;
        }
        stream.lastSeenMs = seenMs;
    }

    if (packet.hasSeqGap) {
        stream.lossCount += qMax<quint64>(1, packet.lossCount);
    } else if ((packet.status & 0x01) != 0) {
        stream.lossCount += 1;
    }

    const quint64 denominator = stream.packetCount + stream.lossCount;
    stream.lossRatio = denominator > 0
        ? stream.lossCount * 100.0 / static_cast<double>(denominator)
        : 0.0;

    refreshRtpStreamSdpMetadata();
    m_rtpStreamSummaryDirty = true;
}

void AnalysisSessionStore::refreshRtpStreamSdpMetadata()
{
    if (m_sdpInfo.mediaStreams.isEmpty() || m_rtpStreams.isEmpty()) {
        return;
    }

    QSet<int> usedMediaIndexes;
    for (auto it = m_rtpStreams.begin(); it != m_rtpStreams.end(); ++it) {
        RtpStreamInfo& stream = it.value();
        int matchIndex = -1;

        if (stream.payloadType >= 0) {
            for (int i = 0; i < m_sdpInfo.mediaStreams.size(); ++i) {
                if (usedMediaIndexes.contains(i)) {
                    continue;
                }
                if (m_sdpInfo.mediaStreams.at(i).payloadType == stream.payloadType) {
                    matchIndex = i;
                    break;
                }
            }
        }

        if (matchIndex < 0 && m_rtpStreams.size() == m_sdpInfo.mediaStreams.size()) {
            int ordinal = 0;
            for (auto scan = m_rtpStreams.begin(); scan != it; ++scan) {
                ++ordinal;
            }
            if (ordinal >= 0 && ordinal < m_sdpInfo.mediaStreams.size() && !usedMediaIndexes.contains(ordinal)) {
                matchIndex = ordinal;
            }
        }

        if (matchIndex < 0) {
            continue;
        }

        const SDPMediaDesc& media = m_sdpInfo.mediaStreams.at(matchIndex);
        if (stream.payloadType < 0 && media.payloadType > 0) {
            stream.payloadType = media.payloadType;
        }
        if (stream.codec.isEmpty()) {
            stream.codec = media.codec;
        }
        if (stream.clockRate == 0) {
            stream.clockRate = media.clockRate;
        }
        usedMediaIndexes.insert(matchIndex);
    }
}

void AnalysisSessionStore::trimNaluHistory()
{
    if (m_naluHistory.size() <= kMaxNaluHistory) {
        return;
    }
    m_naluHistory.remove(0, m_naluHistory.size() - kMaxNaluHistory);
    m_gopSummaryRequiresFullRebuild = true;
}

void AnalysisSessionStore::updateFrameDiagnostics(const PacketSummary& packet)
{
    if (packet.videoFrameNo == 0) {
        return;
    }
    FrameDiagnostic& diag = m_frameDiagnostics[packet.videoFrameNo];
    diag.lossCount = qMax(diag.lossCount, static_cast<int>(packet.lossCount));
    if (packet.hasSeqGap) {
        diag.lossCount = qMax(diag.lossCount, 1);
    }
    if (packet.healthStatus == PacketSummary::CRITICAL) {
        diag.health = PacketSummary::CRITICAL;
    } else if (packet.healthStatus == PacketSummary::DAMAGED && diag.health == PacketSummary::HEALTHY) {
        diag.health = PacketSummary::DAMAGED;
    }
    // videoFrameNo is monotonically increasing; QMap is sorted by key, so begin() is oldest.
    while (m_frameDiagnostics.size() > kMaxFrameDiagnostics) {
        m_frameDiagnostics.erase(m_frameDiagnostics.begin());
    }
    m_gopSummaryRequiresFullRebuild = true;
}

void AnalysisSessionStore::finalizeGopSummary(GopSummaryItem& item, qint64 endTimestampMs) const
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

void AnalysisSessionStore::appendNaluToGopSummary(GopSummaryItem& item, const NALUInfo& info) const
{
    item.frameCount += 1;
    switch (info.type) {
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
    if (!info.complianceValid) {
        ++item.invalidCount;
    }
    if (info.videoFrameNo > 0) {
        const auto it = m_frameDiagnostics.constFind(info.videoFrameNo);
        if (it != m_frameDiagnostics.constEnd()) {
            item.lossCount = qMax(item.lossCount, it->lossCount);
            if (it->health == PacketSummary::CRITICAL) {
                item.health = PacketSummary::CRITICAL;
            } else if (it->health == PacketSummary::DAMAGED && item.health == PacketSummary::HEALTHY) {
                item.health = PacketSummary::DAMAGED;
            }
        }
    }
}

bool AnalysisSessionStore::appendGopSummaryIncremental(const NALUInfo& info)
{
    if (m_gopSummaryRequiresFullRebuild || m_gopSummaryHistorySize != m_naluHistory.size() - 1) {
        m_gopSummaryRequiresFullRebuild = true;
        return false;
    }

    if (info.gopIndex == 0) {
        m_gopSummaryHistorySize = m_naluHistory.size();
        m_gopSummaryRequiresFullRebuild = true;
        return false;
    }

    if (m_gopSummaryItems.isEmpty() || m_gopSummaryItems.last().gopIndex != info.gopIndex) {
        if (!m_gopSummaryItems.isEmpty()) {
            finalizeGopSummary(m_gopSummaryItems.last(), info.timestampMs);
        }
        GopSummaryItem item;
        item.gopIndex = info.gopIndex;
        item.startTimestampMs = info.timestampMs;
        item.health = PacketSummary::HEALTHY;
        item.representativeFrameNo = info.videoFrameNo;
        m_gopSummaryItems.append(item);
    }

    GopSummaryItem& current = m_gopSummaryItems.last();
    if (current.representativeFrameNo == 0 || info.type == NALUType::IDR) {
        current.representativeFrameNo = info.videoFrameNo;
    }
    appendNaluToGopSummary(current, info);
    finalizeGopSummary(current, info.timestampMs);
    m_gopSummaryHistorySize = m_naluHistory.size();
    return true;
}

void AnalysisSessionStore::rebuildGopSummaryCache()
{
    m_gopSummaryItems = buildGopSummaryItems();
    m_gopSummaryHistorySize = m_naluHistory.size();
    m_gopSummaryRequiresFullRebuild = false;
}

QVector<GopSummaryItem> AnalysisSessionStore::buildGopSummaryItems() const
{
    QVector<GopSummaryItem> items;
    if (m_naluHistory.isEmpty()) {
        return items;
    }

    auto finalize = [&](GopSummaryItem& item, qint64 endTimestampMs) {
        finalizeGopSummary(item, endTimestampMs);
        items.push_back(item);
    };

    const bool hasExplicitGopIndex = std::any_of(m_naluHistory.begin(), m_naluHistory.end(), [](const NALUInfo& info) {
        return info.gopIndex > 0;
    });

    if (hasExplicitGopIndex) {
        GopSummaryItem current;
        uint64_t activeIndex = 0;
        bool active = false;
        for (const auto& info : m_naluHistory) {
            const uint64_t gopIndex = info.gopIndex;
            if (gopIndex == 0) {
                continue;
            }
            if (!active || gopIndex != activeIndex) {
                if (active) {
                    finalize(current, info.timestampMs);
                }
                current = GopSummaryItem();
                current.gopIndex = gopIndex;
                current.startTimestampMs = info.timestampMs;
                current.health = PacketSummary::HEALTHY;
                activeIndex = current.gopIndex;
                active = true;
            }
            if (current.representativeFrameNo == 0 || info.type == NALUType::IDR) {
                current.representativeFrameNo = info.videoFrameNo;
            }
            appendNaluToGopSummary(current, info);
        }
        if (active) {
            finalize(current, m_naluHistory.last().timestampMs);
        }
        return items;
    }

    int firstIdr = -1;
    for (int i = 0; i < m_naluHistory.size(); ++i) {
        if (m_naluHistory.at(i).type == NALUType::IDR) {
            firstIdr = i;
            break;
        }
    }
    if (firstIdr < 0) {
        return items;
    }

    uint64_t currentIndex = 1;
    int start = firstIdr;
    while (start < m_naluHistory.size()) {
        int end = start;
        while (end + 1 < m_naluHistory.size() && m_naluHistory.at(end + 1).type != NALUType::IDR) {
            ++end;
        }

        GopSummaryItem item;
        item.gopIndex = currentIndex++;
        item.startTimestampMs = m_naluHistory.at(start).timestampMs;
        for (int i = start; i <= end; ++i) {
            if (item.representativeFrameNo == 0 || m_naluHistory.at(i).type == NALUType::IDR) {
                item.representativeFrameNo = m_naluHistory.at(i).videoFrameNo;
            }
            appendNaluToGopSummary(item, m_naluHistory.at(i));
        }
        if (item.representativeFrameNo == 0) {
            item.representativeFrameNo = m_naluHistory.at(start).videoFrameNo;
        }
        finalize(item, m_naluHistory.at(end).timestampMs);
        start = end + 1;
    }

    return items;
}

} // namespace nccs
