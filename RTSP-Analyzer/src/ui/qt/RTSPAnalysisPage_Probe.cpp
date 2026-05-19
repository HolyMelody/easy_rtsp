#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QUrl>

#include "ui/qt/PacketDetailPresenter.h"

namespace nccs {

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

    if (m_ppsValLabel) {
        m_ppsValLabel->setText(QString::number(summary.pps, 'f', 1));
    }
    if (m_bitrateValLabel) {
        m_bitrateValLabel->setText(QString::number(summary.bitrateKbps, 'f', 1));
    }
    if (m_lossValLabel) {
        m_lossValLabel->setText(QString::number(summary.packetLossRate, 'f', 2));
    }
    if (m_jitterValLabel) {
        m_jitterValLabel->setText(QString::number(summary.jitterMs, 'f', 1));
    }
    if (m_probeSummaryLabel) {
        m_probeSummaryLabel->setText(QString("PPS %1 | Bitrate %2 kbps | Loss %3% | Jitter %4 ms")
            .arg(QString::number(summary.pps, 'f', 1))
            .arg(QString::number(summary.bitrateKbps, 'f', 1))
            .arg(QString::number(summary.packetLossRate, 'f', 2))
            .arg(QString::number(summary.jitterMs, 'f', 1)));
    }
}

void RTSPAnalysisPage::onAutoReconnectTick()
{
    if (m_probeClient && !m_probeClient->isConnected()) {
        m_probeClient->connectToProbe("127.0.0.1", 9999);
    }
}

} // namespace nccs
