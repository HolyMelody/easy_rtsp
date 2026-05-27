#pragma once

#include <QMap>
#include <QString>
#include <QVector>

#include "analysis/RTSPDataModels.h"
#include "common/Types.h"

namespace nccs {

class AnalysisSessionStore
{
public:
    void clear();

    void addPacket(const PacketSummary& packet);
    void addNalu(const NALUInfo& info);
    void addRtpStats(const RTPStats& stats);
    void updateRtpStreamSdpInfo(const SDPInfo& sdpInfo);
    void addDiagnosticEvent(const DiagnosticEvent& event);

    int packetCount() const;
    QVector<PacketSummary> packetWindow(int start, int limit) const;
    QMap<QString, double> protocolDistribution(int windowSize) const;
    QMap<QString, double> protocolDistribution(int windowSize,
                                               const QString& filterSrc,
                                               const QString& filterDst,
                                               const QString& filterProto) const;
    QVector<GopSummaryItem> gopSummary() const;
    NaluSummary naluSummary() const;
    QVector<RtpStreamInfo> rtpStreamSummary() const;
    const QVector<DiagnosticEvent>& diagnosticEvents() const { return m_diagnosticEvents; }

    const QVector<NALUInfo>& naluHistory() const { return m_naluHistory; }
    const QVector<RTPStats>& qosSamples() const { return m_qosSamples; }
    const QVector<QString>& anomalySnapshots() const { return m_anomalySnapshots; }

private:
    void trimNaluHistory();
    void updateFrameDiagnostics(const PacketSummary& packet);
    void appendNaluToGopSummary(GopSummaryItem& item, const NALUInfo& info) const;
    void finalizeGopSummary(GopSummaryItem& item, qint64 endTimestampMs) const;
    bool appendGopSummaryIncremental(const NALUInfo& info);
    void rebuildGopSummaryCache();
    QVector<GopSummaryItem> buildGopSummaryItems() const;
    void updateRtpStreamInventory(const PacketSummary& packet);
    void refreshRtpStreamSdpMetadata();

    struct FrameDiagnostic {
        PacketSummary::Health health = PacketSummary::HEALTHY;
        int lossCount = 0;
    };

    struct ProtocolBucket {
        qint64 startSequence = 0;
        int count = 0;
        QMap<QString, double> counts;
    };

    void addPacketToProtocolBuckets(const PacketSummary& packet, qint64 sequence);
    QMap<QString, double> protocolDistributionFromBuckets(int windowSize) const;
    QMap<QString, double> protocolDistributionByScan(int windowSize,
                                                     const QString& filterSrc,
                                                     const QString& filterDst,
                                                     const QString& filterProto) const;
    void pruneProtocolBuckets();

    QVector<PacketSummary> m_packets;
    QVector<ProtocolBucket> m_protocolBuckets;
    QVector<NALUInfo> m_naluHistory;
    QVector<GopSummaryItem> m_gopSummaryItems;
    QVector<RTPStats> m_qosSamples;
    QVector<DiagnosticEvent> m_diagnosticEvents;
    QVector<QString> m_anomalySnapshots;
    QMap<uint64_t, FrameDiagnostic> m_frameDiagnostics;
    SDPInfo m_sdpInfo;
    QMap<QString, RtpStreamInfo> m_rtpStreams;
    mutable QVector<RtpStreamInfo> m_cachedRtpStreamSummary;
    mutable bool m_rtpStreamSummaryDirty = true;
    qint64 m_firstPacketSequence = 0;
    int m_gopSummaryHistorySize = 0;
    bool m_gopSummaryRequiresFullRebuild = false;
};

} // namespace nccs
