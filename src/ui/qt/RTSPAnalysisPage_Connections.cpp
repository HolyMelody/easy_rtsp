#include "RTSPAnalysisPage.h"

#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTextCursor>
#include <QTextStream>

#include "ModernMessageDialog.h"
#include "analysis/TabVisibilityUpdater.h"

namespace nccs {

namespace {

bool shouldSuppressRuntimeDialog(const RTSPAnalysisPage* page, const QString& error)
{
    if (!page) {
        return false;
    }

    const QString lowered = error.toLower();
    if (page->property("closing").toBool()) {
        return true;
    }

    const bool benign = lowered.contains("immediate exit requested")
        || lowered.contains("remote host closed the connection")
        || lowered.contains("probe disconnected")
        || lowered.contains("operation canceled")
        || lowered.contains("operation cancelled");
    return benign && !page->isVisible();
}

} // namespace

void RTSPAnalysisPage::setupConnections()
{
    if (m_freezeBtn) {
        connect(m_freezeBtn, &QPushButton::toggled, this, [this](bool checked) {
            if (m_expertModel) m_expertModel->setFrozen(checked);
            if (!checked) {
                if (m_expertModel) m_expertModel->forceRefresh();
                if (m_packetTableView) QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
            }
        });
    }

    connect(m_analyzer, &RTSPAnalyzerThread::signalingRecordCaptured, this, &RTSPAnalysisPage::onSignalingRecordCaptured);
    connect(m_analyzer, &RTSPAnalyzerThread::sdpParsed, this, &RTSPAnalysisPage::onSdpParsed);
    connect(m_analyzer, &RTSPAnalyzerThread::rtpStatsUpdated, this, &RTSPAnalysisPage::onRtpStatsUpdated);
    connect(m_analyzer, &RTSPAnalyzerThread::naluCaptured, this, &RTSPAnalysisPage::onNaluCaptured);
    connect(m_analyzer, &RTSPAnalyzerThread::gopMetricsUpdated, this, &RTSPAnalysisPage::onGopMetricsUpdated);
    connect(m_analyzer, &RTSPAnalyzerThread::connectionStatusChanged, this, &RTSPAnalysisPage::onConnectionStatusChanged);
    connect(m_analyzer, &RTSPAnalyzerThread::errorOccurred, this, &RTSPAnalysisPage::onErrorOccurred);
    connect(m_analyzer, &RTSPAnalyzerThread::metadataReady, this, &RTSPAnalysisPage::onMetadataReady);
    connect(m_analyzer, &RTSPAnalyzerThread::shadowPacketReceived, this, [this](PacketSummary packet) {
        const bool shouldUseShadow = !m_useBackendTruth
            || !m_probeClient
            || !m_probeClient->isConnected()
            || !m_shouldBeConnected;
        if (!shouldUseShadow || !m_packetManager) {
            return;
        }
        if (packet.truthSource == PacketSummary::NONE) {
            packet.truthSource = PacketSummary::SHADOW;
        }
        m_packetManager->addPacket(packet);
    });
    connect(m_analyzer, &RTSPAnalyzerThread::anomalyDetected, this, [this](const Anomaly& anomaly) {
        const QString icon = anomaly.severity == "error" ? "❌" : "⚠️";
        if (m_statusLabel) {
            m_statusLabel->setText(QString("%1 %2: %3").arg(icon, anomaly.severity, anomaly.description));
        }
    });

    if (m_videoWidget) {
        connect(m_videoWidget, &VideoRenderWidget::frameReceived, this, [this](const QByteArray&, int, int, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize) {
            if (m_analyzer) {
                m_analyzer->recordFrameData(bitstreamSize, pts, isAudio, isKeyFrame, pictType);
            }
        });
        connect(m_videoWidget, &VideoRenderWidget::metadataReceived, this, &RTSPAnalysisPage::onMetadataReady);
        connect(m_videoWidget, &VideoRenderWidget::sdpInfoReceived, this, [this](int, const nccs::SDPInfo& sdpInfo) {
            if (m_analyzer) {
                m_analyzer->updateSDPInfo(sdpInfo);
            }
        });
    }

    connect(m_expertModel, &ExpertTableModel::packetsUpdated, this, [this]() {
        if (!m_packetManager || !m_packetCountLabel) return;

        const int currentVisible = static_cast<int>(m_packetManager->count());
        const uint64_t totalGlobal = m_packetManager->currentSequence();
        m_packetCountLabel->setText(QString("窗口报文: %1").arg(currentVisible));
        if (m_totalGlobalCountLabel) {
            m_totalGlobalCountLabel->setText(QString("累计总数: %1").arg(totalGlobal));
        }

        if (m_freezeBtn && m_freezeBtn->isChecked()) return;

        m_batchElapsedTimer.restart();
        if (m_autoScrollBtn && m_autoScrollBtn->isChecked()) {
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

    connect(m_tshark, &TSharkProcess::errorOccurred, this, [this](const QString& error) {
        if (m_isShuttingDown || shouldSuppressRuntimeDialog(this, error)) {
            return;
        }
        ModernMessageDialog::showError(this, "TShark 错误", error);
    });
    connect(m_probeReconnectTimer, &QTimer::timeout, this, &RTSPAnalysisPage::onAutoReconnectTick);
    connect(m_probeClient, &ProbeClient::connectionStatusChanged, this, &RTSPAnalysisPage::onProbeConnectionChanged);
    connect(m_probeClient, &ProbeClient::summaryReceived, this, &RTSPAnalysisPage::onProbeSummaryReceived);
    connect(m_probeClient, &ProbeClient::logMessage, this, &RTSPAnalysisPage::onProbeLogMessage);

    if (m_packetTableView && m_packetTableView->selectionModel()) {
        connect(m_packetTableView->selectionModel(), &QItemSelectionModel::currentRowChanged, this, &RTSPAnalysisPage::onExpertRowChanged);
    }
}

void RTSPAnalysisPage::onExpertRowChanged(const QModelIndex& current, const QModelIndex&)
{
    if (!current.isValid() || !m_expertModel) {
        return;
    }

    bool ok = false;
    const uint64_t frameId = m_expertModel->data(m_expertModel->index(current.row(), 0)).toULongLong(&ok);
    if (!ok || frameId == 0) {
        return;
    }

    s_lastSelectedFrameForInfo = frameId;
    m_protocolTree->clear();
    m_hexView->clear();

    if (m_tsharkDetailCache.contains(frameId)) {
        m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): 来自本地实时引擎").arg(frameId));
        const QJsonDocument doc(m_tsharkDetailCache.value(frameId));
        renderDetailTree(frameId, doc.toJson(QJsonDocument::Indented));
        return;
    }

    m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): 正在向后端请求详情...").arg(frameId));
    m_hexView->setPlaceholderText("Loading packet data from backend...");
    m_lastRequestedDetailFrame = frameId;

    if (m_probeClient && m_probeClient->isConnected()) {
        if (m_probeLogView) {
            m_probeLogView->append(QString("[DETAIL] Requesting packet detail for frame %1").arg(frameId));
        }
        m_probeClient->requestPacketDetail(frameId);
        QTimer::singleShot(1500, this, [this, frameId]() {
            if (m_lastRequestedDetailFrame == frameId && !m_tsharkDetailCache.contains(frameId)) {
                m_protocolTree->setHeaderLabel(QString(" Protocol Analysis (Frame %1): ⚠️ Probe timeout").arg(frameId));
            }
        });
    } else {
        m_protocolTree->setHeaderLabel(QString(" Protocol Analysis (Frame %1): ❌ Probe disconnected").arg(frameId));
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
        const QString proto = m_expertModel->data(m_expertModel->index(i, 4)).toString();
        if (!proto.isEmpty()) {
            stats[proto] = stats.value(proto, 0.0) + 1.0;
        }
    }
    m_protocolPieWidget->setData(stats);
}

void RTSPAnalysisPage::initializeLogTailer()
{
    QFile initFile("rtsp_analyzer_debug.log");
    if (initFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_logFilePos = initFile.size();
        initFile.close();
    }

    connect(m_logFileTailer, &QTimer::timeout, this, &RTSPAnalysisPage::onLogFileTailTimeout);
    m_logFileTailer->start(500);
}

void RTSPAnalysisPage::onLogFileTailTimeout()
{
    QFile file("rtsp_analyzer_debug.log");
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
        line = line.replace(QRegularExpression(R"(^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d+ - )"), "");
        newContent += line + "\n";
    }
    m_logFilePos = file.pos();
    file.close();

    if (!newContent.isEmpty() && m_backendLogView) {
        if (m_backendLogView->document()->blockCount() > 2000) {
            QTextCursor cursor(m_backendLogView->document());
            cursor.movePosition(QTextCursor::Start);
            cursor.movePosition(QTextCursor::Down, QTextCursor::KeepAnchor, 500);
            cursor.removeSelectedText();
        }
        m_backendLogView->append(newContent.trimmed());
    }
}

void RTSPAnalysisPage::updateTabVisibility()
{
    if (!m_analysisTabs) return;

    QVector<nccs::SimpleTabInfo> infos;
    infos.reserve(m_tabRegistry.size());
    for (const auto& info : m_tabRegistry) {
        nccs::SimpleTabInfo item;
        item.widget = info.widget;
        item.name = info.name;
        item.priority = info.priority;
        item.isStatic = info.isStatic;
        item.controllerChecked = info.controller ? info.controller->isChecked() : false;
        infos.append(item);
    }

    nccs::updateTabVisibility(m_analysisTabs, infos);
}

int RTSPAnalysisPage::getTabIndexByPriority(int priority)
{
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
        m_batchCountdownLabel->setText("批量刷新倒计时 --ms");
        m_batchCountdownLabel->setStyleSheet("color: #666; font-weight: normal;");
        return;
    }

    m_batchCountdownLabel->setText(QString("批量刷新倒计时 %1ms").arg(remaining));
    if (remaining < 50) {
        m_batchCountdownLabel->setStyleSheet("color: #FF3B30; font-weight: bold;");
    } else {
        m_batchCountdownLabel->setStyleSheet("color: #007AFF; font-weight: bold;");
    }
}

} // namespace nccs
