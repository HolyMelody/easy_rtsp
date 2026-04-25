#pragma once

#include <QObject>
#include <QString>
#include <QVector>
#include <QMap>
#include <QDateTime>
#include "TSharkProcess.h"
#include "engine/RTCPParser.h"
#include "engine/JitterCalculator.h"
#include "engine/NALUParser.h"
#include "common/Types.h"
#include "common/Protocol.h"

namespace probe {

class CaptureContext : public QObject {
    Q_OBJECT
public:
    explicit CaptureContext(const QString& url, QObject* parent = nullptr);
    ~CaptureContext();

    bool start(const QString& interface);
    void stop();
    
    QString url() const { return m_url; }
    nccs::TSharkProcess* tshark() { return m_tshark; }
    
    // Stats & QoS
    protocol::ProbeSummary currentSummary();
    QVector<nccs::TSharkPacket> recentPackets() const { return m_recentPackets; }
    QVector<nccs::ExpertAnomaly> activeAnomalies() const { return m_activeAnomalies; }
    QVector<int> latencyDistribution() const { return m_latencyBuckets; }
    
    // Packet Detail
    QString getPacketDetail(int frameNumber);

private slots:
    void onPacketReceived(const nccs::TSharkPacket& packet);

private:
    void analyzeSpsPps(const QByteArray& sps, const QByteArray& pps);
    void checkMulticastAnomaly(const QString& info);

    QString m_url;
    nccs::TSharkProcess* m_tshark;
    
    // Metrics
    uint64_t m_packetCount = 0;
    uint64_t m_byteCount = 0;
    uint32_t m_globalRtt = 0;
    
    nccs::RTCPParser m_rtcpParser;
    nccs::NALUParser m_naluParser;
    QMap<uint32_t, nccs::JitterCalculator> m_jitterCalculators;
    
    struct SsrcStats {
        uint64_t totalPackets = 0;
        uint64_t lostPackets = 0;
        double currentJitter = 0;
    };
    QMap<uint32_t, SsrcStats> m_ssrcStats;
    
    // Diagnosis State
    qint64 m_lastPlayTime = 0;
    qint64 m_lastRtpTime = 0;
    qint64 m_lastIFrameTime = 0;
    double m_maxGopMs = 0;
    bool m_playReceived = false;
    
    QByteArray m_lastSps;
    QByteArray m_lastPps;
    
    QVector<int> m_latencyBuckets; // [0-10, 10-20, 20-50, 50-100, 100-200, 200+]
    
    QVector<nccs::TSharkPacket> m_recentPackets;
    QVector<nccs::ExpertAnomaly> m_activeAnomalies;
};

} // namespace probe
