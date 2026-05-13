#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QFile>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTextCursor>
#include <QTextStream>
#include <QTimer>

#include "ModernMessageDialog.h"
#include "analysis/TabVisibilityUpdater.h"

namespace nccs {

namespace {

bool shouldSuppressRuntimeDialog(const RTSPAnalysisPage* page)
{
    return !page || page->property("closing").toBool();
}

QString normalizeProtocolName(const QString& rawProtocol)
{
    const QString lowered = rawProtocol.trimmed().toLower();
    if (lowered.contains("rtcp")) {
        return "RTCP";
    }
    if (lowered.contains("rtsp")) {
        return "RTSP";
    }
    if (lowered.contains("sdp")) {
        return "SDP";
    }
    if (lowered.contains("rtp")) {
        return "RTP";
    }
    if (lowered.contains("tcp")) {
        return "TCP";
    }
    if (lowered.contains("udp")) {
        return "UDP";
    }
    return rawProtocol.trimmed().isEmpty() ? QString("OTHER") : rawProtocol.trimmed().toUpper();
}

PacketSummary makeSummaryFromTSharkPacket(const TSharkPacket& packet, uint64_t uiFrameNumber)
{
    PacketSummary summary;
    summary.frameNumber = uiFrameNumber;
    summary.timestamp = packet.relativeTime;
    summary.srcIp = packet.source;
    summary.dstIp = packet.destination;
    summary.protocol = normalizeProtocolName(packet.protocol);
    summary.length = packet.length;
    summary.info = packet.info;
    summary.rtpSeq = static_cast<uint16_t>(packet.rtpSeq & 0xFFFF);
    summary.status = packet.isLoss ? 1 : (packet.isDisorder ? 2 : 0);
    summary.truthSource = PacketSummary::TSHARK;
    summary.healthStatus = packet.isLoss ? PacketSummary::DAMAGED : PacketSummary::HEALTHY;
    if (packet.hasRtp) {
        summary.videoFrameNo = uiFrameNumber;
    }
    return summary;
}

void cacheDetailObject(QMap<uint64_t, QJsonObject>& cache, uint64_t frameNumber, const QJsonObject& detail)
{
    if (cache.size() > 5000) {
        cache.remove(cache.firstKey());
    }
    cache.insert(frameNumber, detail);
}

} // namespace

void RTSPAnalysisPage::setupConnections()
{
    if (m_freezeBtn) {
        connect(m_freezeBtn, &QPushButton::toggled, this, [this](bool checked) {
            if (m_expertModel) {
                m_expertModel->setFrozen(checked);
            }
            if (!checked) {
                if (m_expertModel) {
                    m_expertModel->forceRefresh();
                }
                if (m_packetTableView) {
                    QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
                }
            }
        });
    }

    if (m_expertModel) {
        connect(m_expertModel, &ExpertTableModel::packetsUpdated, this, [this]() {
            if (!m_packetManager || !m_packetCountLabel) {
                return;
            }

            const int currentVisible = static_cast<int>(m_packetManager->count());
            const uint64_t totalGlobal = m_packetManager->currentSequence();
            m_packetCountLabel->setText(QString("Window Packets: %1").arg(currentVisible));
            if (m_totalGlobalCountLabel) {
                m_totalGlobalCountLabel->setText(QString("Total Packets: %1").arg(totalGlobal));
            }

            if (m_freezeBtn && m_freezeBtn->isChecked()) {
                return;
            }

            m_batchElapsedTimer.restart();

            if (m_autoScrollBtn && m_autoScrollBtn->isChecked() && m_packetTableView) {
                QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
            }

            if (!m_lastStatTimer.isValid()) {
                m_lastStatTimer.start();
            }
            if (m_lastStatTimer.elapsed() >= 1000) {
                m_lastStatTimer.restart();
                updateProtocolPie();
            }
        });
    }

    if (m_analyzer) {
        connect(m_analyzer, &RTSPAnalyzerThread::shadowPacketReceived, this, [this](PacketSummary packet) {
            if (!m_packetManager) {
                return;
            }

            packet.frameNumber = m_packetManager->getNextSequence();
            packet.truthSource = PacketSummary::SHADOW;
            m_uiFrameToBackendFrame[packet.frameNumber] = packet.frameNumber;
            m_packetManager->addPacket(packet);
            m_discoveredProtocols.insert(packet.protocol);
        });
    }

    if (m_tshark) {
        connect(m_tshark, &TSharkProcess::errorOccurred, this, [this](const QString& error) {
            if (shouldSuppressRuntimeDialog(this)) {
                return;
            }
            ModernMessageDialog::showError(this, "TShark Error", error);
        });

        connect(m_tshark, &TSharkProcess::packetReceived, this, [this](const TSharkPacket& packet) {
            cacheDetailObject(m_tsharkDetailCache,
                              static_cast<uint64_t>(qMax(0, packet.frameNumber)),
                              packet.rawDetails);
        });

        connect(m_tshark, &TSharkProcess::packetsReceivedBatch, this, [this](const QVector<TSharkPacket>& packets) {
            if (!m_packetManager) {
                return;
            }

            for (const auto& packet : packets) {
                const uint64_t uiFrameNumber = m_packetManager->getNextSequence();
                PacketSummary summary = makeSummaryFromTSharkPacket(packet, uiFrameNumber);
                m_uiFrameToBackendFrame[uiFrameNumber] = uiFrameNumber;
                if (packet.frameNumber > 0) {
                    m_uiFrameToBackendFrame[uiFrameNumber] = uiFrameNumber;
                    cacheDetailObject(m_tsharkDetailCache,
                                      static_cast<uint64_t>(packet.frameNumber),
                                      packet.rawDetails);
                }
                cacheDetailObject(m_tsharkDetailCache, uiFrameNumber, packet.rawDetails);

                if (packet.hasRtp) {
                    NALUInfo nalu;
                    nalu.timestampMs = static_cast<qint64>(packet.relativeTime * 1000.0);
                    nalu.size = static_cast<int>(packet.length);
                    nalu.typeName = packet.protocol;
                    if (packet.info.contains("SPS", Qt::CaseInsensitive)) {
                        nalu.type = NALUType::SPS;
                    } else if (packet.info.contains("PPS", Qt::CaseInsensitive)) {
                        nalu.type = NALUType::PPS;
                    } else if (packet.info.contains("IDR", Qt::CaseInsensitive)) {
                        nalu.type = NALUType::IDR;
                    } else {
                        nalu.type = NALUType::Slice;
                    }
                    onNaluCaptured(nalu);
                }

                m_packetManager->addPacket(summary);
                m_discoveredProtocols.insert(summary.protocol);
                if (summary.truthSource == PacketSummary::TSHARK) {
                    m_lastRealPacketTimestamp = summary.timestamp;
                }
            }
        });
    }

    if (m_probeReconnectTimer) {
        connect(m_probeReconnectTimer, &QTimer::timeout, this, &RTSPAnalysisPage::onAutoReconnectTick);
    }

    if (m_probeClient) {
        connect(m_probeClient, &ProbeClient::connectionStatusChanged, this, &RTSPAnalysisPage::onProbeConnectionChanged);
        connect(m_probeClient, &ProbeClient::summaryReceived, this, &RTSPAnalysisPage::onProbeSummaryReceived);
        connect(m_probeClient, &ProbeClient::logMessage, this, &RTSPAnalysisPage::onProbeLogMessage);
    }

    if (m_packetTableView && m_packetTableView->selectionModel()) {
        connect(m_packetTableView->selectionModel(),
                &QItemSelectionModel::currentRowChanged,
                this,
                &RTSPAnalysisPage::onExpertRowChanged);
    }
}

void RTSPAnalysisPage::onExpertRowChanged(const QModelIndex& current, const QModelIndex&)
{
    if (!current.isValid() || !m_expertModel || !m_protocolTree || !m_hexView) {
        return;
    }

    const PacketSummary packet = m_expertModel->getPacket(current.row());
    const uint64_t frameId = packet.frameNumber;
    if (frameId == 0) {
        return;
    }

    const uint64_t backendFrameId = m_uiFrameToBackendFrame.value(frameId, frameId);
    s_lastSelectedFrameForInfo = frameId;
    m_protocolTree->clear();
    m_hexView->clear();

    if (m_tsharkDetailCache.contains(frameId)) {
        m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): local capture").arg(frameId));
        renderDetailTree(frameId, QJsonDocument(m_tsharkDetailCache.value(frameId)).toJson(QJsonDocument::Indented));
        return;
    }

    if (backendFrameId != frameId && m_tsharkDetailCache.contains(backendFrameId)) {
        m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): backend cache").arg(frameId));
        renderDetailTree(frameId, QJsonDocument(m_tsharkDetailCache.value(backendFrameId)).toJson(QJsonDocument::Indented));
        return;
    }

    m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): requesting detail...").arg(frameId));
    m_hexView->setPlaceholderText("Loading packet data from backend...");
    m_lastRequestedDetailFrame = backendFrameId;

    if (m_probeClient && m_probeClient->isConnected()) {
        m_probeClient->requestPacketDetail(backendFrameId);
        QTimer::singleShot(1500, this, [this, frameId, backendFrameId]() {
            if (!m_protocolTree) {
                return;
            }
            if (m_lastRequestedDetailFrame != backendFrameId) {
                return;
            }
            if (m_tsharkDetailCache.contains(frameId) || m_tsharkDetailCache.contains(backendFrameId)) {
                return;
            }
            m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): probe timeout").arg(frameId));
        });
    } else {
        m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): probe disconnected").arg(frameId));
    }
}

void RTSPAnalysisPage::updateProtocolPie()
{
    if (!m_expertModel || !m_protocolPieWidget) {
        return;
    }

    QMap<QString, double> stats;
    const int rowCount = m_expertModel->rowCount();
    const int startRow = qMax(0, rowCount - 2000);
    for (int i = startRow; i < rowCount; ++i) {
        const QString protocol = m_expertModel->data(m_expertModel->index(i, 4)).toString();
        if (!protocol.isEmpty()) {
            stats[protocol] = stats.value(protocol, 0.0) + 1.0;
        }
    }
    m_protocolPieWidget->setData(stats);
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

void RTSPAnalysisPage::updateTabVisibility()
{
    if (!m_analysisTabs) {
        return;
    }

    QVector<SimpleTabInfo> infos;
    infos.reserve(m_tabRegistry.size());
    for (const auto& info : m_tabRegistry) {
        SimpleTabInfo simple;
        simple.widget = info.widget;
        simple.name = info.name;
        simple.priority = info.priority;
        simple.isStatic = info.isStatic;
        simple.controllerChecked = info.controller ? info.controller->isChecked() : false;
        infos.append(simple);
    }

    nccs::updateTabVisibility(m_analysisTabs, infos);
}

int RTSPAnalysisPage::getTabIndexByPriority(int priority)
{
    if (!m_analysisTabs) {
        return -1;
    }

    int index = 0;
    for (int i = 0; i < m_analysisTabs->count(); ++i) {
        const QWidget* widget = m_analysisTabs->widget(i);
        int currentPriority = 999;
        for (const auto& info : m_tabRegistry) {
            if (info.widget == widget) {
                currentPriority = info.priority;
                break;
            }
        }
        if (priority < currentPriority) {
            return index;
        }
        ++index;
    }
    return index;
}

void RTSPAnalysisPage::updateRefreshCountdown()
{
    if (!m_batchCountdownLabel) {
        return;
    }

    const qint64 elapsed = m_batchElapsedTimer.elapsed();
    const int remaining = qMax(0, m_targetBatchInterval - static_cast<int>(elapsed));

    if (!m_isAnalyzing) {
        m_batchCountdownLabel->setText("Refresh: -- ms");
        m_batchCountdownLabel->setStyleSheet("color: #666; font-weight: normal;");
        return;
    }

    m_batchCountdownLabel->setText(QString("Refresh: %1 ms").arg(remaining));
    if (remaining < 50) {
        m_batchCountdownLabel->setStyleSheet("color: #FF3B30; font-weight: bold;");
    } else {
        m_batchCountdownLabel->setStyleSheet("color: #007AFF; font-weight: bold;");
    }
}

} // namespace nccs
