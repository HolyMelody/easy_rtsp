#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QTime>
#include <QUrl>

#include "ui/qt/PacketDetailPresenter.h"

namespace nccs {

namespace {

QString backendProbeSummaryText(const ProbeSummary& summary)
{
    return QString("PPS %1 | Bitrate %2 kbps | Loss %3% | Jitter %4 ms")
        .arg(QString::number(summary.pps, 'f', 1))
        .arg(QString::number(summary.bitrateKbps, 'f', 1))
        .arg(QString::number(summary.packetLossRate, 'f', 2))
        .arg(QString::number(summary.jitterMs, 'f', 1));
}

QString formatRuntimeText(qint64 sessionStartTimeMs, bool isAnalyzing)
{
    if (!isAnalyzing || sessionStartTimeMs <= 0) {
        return QStringLiteral("--:--");
    }

    const qint64 elapsedMs = qMax<qint64>(0, QDateTime::currentMSecsSinceEpoch() - sessionStartTimeMs);
    const qint64 totalSeconds = elapsedMs / 1000;
    const qint64 hours = totalSeconds / 3600;
    const qint64 minutes = (totalSeconds % 3600) / 60;
    const qint64 seconds = totalSeconds % 60;
    return hours > 0
        ? QString("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'))
        : QString("%1:%2").arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'));
}

}

void RTSPAnalysisPage::reconnectProbeSignals()
{
    if (!m_probeClient) {
        return;
    }

    disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, this, nullptr);
    connect(m_probeClient, &ProbeClient::packetSummaryReceived, this, [this](PacketSummary packet) {
        m_lastBackendDataTime = QDateTime::currentMSecsSinceEpoch();
        m_useBackendTruth = true;
        static quint64 s_probePacketInCount = 0;
        ++s_probePacketInCount;
        const uint64_t backendFrameId = packet.frameNumber;
        if (m_packetManager) {
            const uint64_t uiFrameId = m_packetManager->getNextSequence();
            packet.frameNumber = uiFrameId;
            m_packetManager->addPacket(packet);
            if (m_packetDetailPresenter) {
                m_packetDetailPresenter->rememberUiBackendFrame(uiFrameId, backendFrameId);
            }
            if (s_probePacketInCount <= 5 || (s_probePacketInCount % 200) == 0) {
                qDebug() << "[DeepDiagnosis][Probe->UI] count=" << s_probePacketInCount
                         << "uiFrame=" << (qulonglong)uiFrameId
                         << "backendFrame=" << (qulonglong)(backendFrameId > 0 ? backendFrameId : uiFrameId)
                         << "proto=" << packet.protocol
                         << "managerCount=" << (qulonglong)m_packetManager->count();
            }
            if (packet.hasSeqGap || packet.healthStatus != PacketSummary::HEALTHY || packet.lossCount > 0) {
                const QString proto = packet.protocol.trimmed().toUpper();
                const QString category = proto.contains("RTSP") ? "RTSP"
                    : (proto.contains("RTP") ? "RTP"
                    : (proto.contains("RTCP") ? "RTP"
                    : (proto.contains("SDP") ? "SDP" : "PROBE")));
                recordDiagnosticEvent(category,
                                      packet.healthStatus == PacketSummary::CRITICAL ? "error" : "warning",
                                      "Probe packet anomaly",
                                      QString("frame=%1 proto=%2 seq_gap=%3 loss=%4 status=%5")
                                          .arg(uiFrameId)
                                          .arg(packet.protocol)
                                          .arg(packet.hasSeqGap ? "yes" : "no")
                                          .arg(packet.lossCount)
                                          .arg(packet.status),
                                      "probe",
                                      QString("src=%1 dst=%2 nalu=%3 keyframe=%4")
                                          .arg(packet.srcIp)
                                          .arg(packet.dstIp)
                                          .arg(packet.naluType)
                                          .arg(packet.isKeyframe ? "yes" : "no"),
                                      packet.protocol,
                                      static_cast<qint64>(uiFrameId),
                                      packet.videoFrameNo > 0 ? static_cast<qint64>(packet.videoFrameNo) : -1,
                                      -1);
            }
        }
    });

    disconnect(m_probeClient, &ProbeClient::packetDetailReceived, this, nullptr);
    connect(m_probeClient, &ProbeClient::packetDetailReceived, this, [this](uint64_t frameNumber, const QString& json) {
        if (m_packetDetailPresenter) {
            m_packetDetailPresenter->handleProbePacketDetail(frameNumber, json);
        }
    });
}

void RTSPAnalysisPage::onProbeSummaryReceived(const ProbeSummary& summary)
{
    m_lastBackendDataTime = QDateTime::currentMSecsSinceEpoch();
    m_useBackendTruth = true;
    m_lastProbeSummary = summary;
    m_hasProbeSummary = true;

    if (summary.hasSignalingError || summary.hasHighLatency || summary.packetLossRate > 5.0 || summary.jitterMs > 120.0) {
        recordDiagnosticEvent("PROBE",
                              summary.hasSignalingError ? "error" : "warning",
                              summary.hasSignalingError ? "Probe signaling anomaly" : "Probe transport anomaly",
                              QString("pps=%1 bitrate=%2 loss=%3 jitter=%4")
                                  .arg(QString::number(summary.pps, 'f', 1))
                                  .arg(QString::number(summary.bitrateKbps, 'f', 1))
                                  .arg(QString::number(summary.packetLossRate, 'f', 1))
                                  .arg(QString::number(summary.jitterMs, 'f', 1)),
                              "probe",
                              QString("buffer_watermark=%1 overflows=%2 underflows=%3")
                                  .arg(QString::number(summary.bufferWatermark, 'f', 2))
                                  .arg(summary.bufferOverflows)
                                  .arg(summary.bufferUnderflows));
    }

    updateStreamHealthSummary();
}

} // namespace nccs
