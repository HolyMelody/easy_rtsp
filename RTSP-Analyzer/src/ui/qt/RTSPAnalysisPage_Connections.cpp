#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QFile>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QRegularExpression>
#include <QTextCursor>
#include <QTextStream>
#include <QTimer>

#include "ModernMessageDialog.h"
#include "analysis/TabVisibilityUpdater.h"
#include "ui/qt/PacketDetailPresenter.h"
#include "ui/qt/UiTheme.h"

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

QString normalizeDisplayProtocol(const QString& protocol)
{
    const QString trimmed = protocol.trimmed();
    return trimmed.isEmpty() ? QString("OTHER") : trimmed.toUpper();
}

QString displayProtocolBucket(const PacketSummary& packet)
{
    const QString proto = normalizeDisplayProtocol(packet.protocol);
    if (proto == "RTSP" || proto == "RTCP" || proto == "SDP" || proto == "RTP"
        || proto == "TCP" || proto == "UDP" || proto == "HTTP"
        || proto == "SSDP" || proto == "MDNS") {
        return proto;
    }
    return proto.isEmpty() ? QString("OTHER") : proto;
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

QString semanticProtocolBucket(const PacketSummary& packet)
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

} // namespace

void RTSPAnalysisPage::setupConnections()
{
    if (m_videoWidget && m_analyzer) {
        connect(m_videoWidget, &VideoRenderWidget::frameReceived, this,
                [this](const QByteArray&, int, int, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize) {
                    if (m_analyzer) {
                        m_analyzer->recordFrameData(bitstreamSize, pts, isAudio, isKeyFrame, pictType);
                    }
                });

        connect(m_videoWidget, &VideoRenderWidget::sdpInfoReceived, this,
                [this](int, const nccs::SDPInfo& sdpInfo) {
                    if (m_analyzer) {
                        m_analyzer->updateSDPInfo(sdpInfo);
                    }
                });
    }

    if (m_analyzer) {
        connect(m_analyzer, &RTSPAnalyzerThread::signalingRecordCaptured,
                this, &RTSPAnalysisPage::onSignalingRecordCaptured);
        connect(m_analyzer, &RTSPAnalyzerThread::sdpParsed,
                this, &RTSPAnalysisPage::onSdpParsed);
        connect(m_analyzer, &RTSPAnalyzerThread::rtpStatsUpdated,
                this, &RTSPAnalysisPage::onRtpStatsUpdated);
        connect(m_analyzer, &RTSPAnalyzerThread::naluCaptured,
                this, &RTSPAnalysisPage::onNaluCaptured);
        connect(m_analyzer, &RTSPAnalyzerThread::gopMetricsUpdated,
                this, &RTSPAnalysisPage::onGopMetricsUpdated);
        connect(m_analyzer, &RTSPAnalyzerThread::connectionStatusChanged,
                this, &RTSPAnalysisPage::onConnectionStatusChanged);
        connect(m_analyzer, &RTSPAnalyzerThread::errorOccurred,
                this, &RTSPAnalysisPage::onErrorOccurred);
        connect(m_analyzer, &RTSPAnalyzerThread::metadataReady,
                this, &RTSPAnalysisPage::onMetadataReady);
        connect(m_analyzer, &RTSPAnalyzerThread::anomalyDetected, this,
                [this](const Anomaly& anomaly) {
                    onAnomalyDetected(anomaly.category, anomaly.description);
                });
    }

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
            static quint64 s_packetsUpdatedCount = 0;
            ++s_packetsUpdatedCount;
            if (!m_packetManager || !m_packetCountLabel) {
                return;
            }

            const int currentVisible = static_cast<int>(m_packetManager->count());
            const uint64_t totalGlobal = m_packetManager->currentSequence();
            m_packetCountLabel->setText(QString("Window: %1").arg(currentVisible));
            if (m_totalGlobalCountLabel) {
                m_totalGlobalCountLabel->setText(QString("Total: %1").arg(totalGlobal));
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

            if (m_analysisTabs && m_packetTableView && m_analysisTabs->currentWidget() == m_deepDiagnosisWidget) {
                m_expertModel->forceRefresh();
                m_packetTableView->doItemsLayout();
                m_packetTableView->viewport()->update();
            }

            if (s_packetsUpdatedCount <= 5 || (s_packetsUpdatedCount % 100) == 0) {
                const QString currentTab = (m_analysisTabs && m_analysisTabs->currentWidget())
                    ? m_analysisTabs->tabText(m_analysisTabs->currentIndex())
                    : QString("<none>");
                qDebug() << "[DeepDiagnosis][Model->View] updates=" << s_packetsUpdatedCount
                         << "managerCount=" << (qulonglong)m_packetManager->count()
                         << "rowCount=" << m_expertModel->rowCount()
                         << "hideKeepAlive=" << (m_hideKeepAliveCheck && m_hideKeepAliveCheck->isChecked())
                         << "frozen=" << (m_freezeBtn && m_freezeBtn->isChecked())
                         << "tab=" << currentTab;
            }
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
            if (!m_packetDetailPresenter) {
                return;
            }
            m_packetDetailPresenter->cacheFromLocalCaptureBackendId(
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
                    m_uiFrameToBackendFrame[uiFrameNumber] = static_cast<uint64_t>(packet.frameNumber);
                    if (m_packetDetailPresenter) {
                        m_packetDetailPresenter->cacheFromLocalCaptureBackendId(
                            static_cast<uint64_t>(packet.frameNumber),
                            packet.rawDetails);
                    }
                }
                if (m_packetDetailPresenter) {
                    m_packetDetailPresenter->cacheFromLocalCapture(uiFrameNumber, packet.rawDetails);
                }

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
                    if (nalu.videoFrameNo == 0) {
                        nalu.videoFrameNo = ++m_gopFrameSequence;
                    }
                    if (nalu.type == NALUType::IDR) {
                        if (m_gopBandSequence == 0) {
                            m_gopBandSequence = 1;
                        } else {
                            ++m_gopBandSequence;
                        }
                    } else if (m_gopBandSequence == 0) {
                        m_gopBandSequence = 1;
                    }
                    nalu.gopIndex = m_gopBandSequence;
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
        connect(m_probeClient, &ProbeClient::logMessage, this, [this](const QString& msg, const QString& type) {
            if ((type == "WARN" || type == "ERROR") && m_statusLabel) {
                m_statusLabel->setText(msg);
            }
        });
    }

    if (m_packetTableView && m_packetTableView->selectionModel()) {
        connect(m_packetTableView->selectionModel(),
                &QItemSelectionModel::currentRowChanged,
                this,
                &RTSPAnalysisPage::onExpertRowChanged);
    }

    if (m_gopBarWidget) {
        connect(m_gopBarWidget, &GopBarWidget::gopSelected,
                this, &RTSPAnalysisPage::onGopSelected);
        connect(m_gopBarWidget, &GopBarWidget::viewModeChanged,
                this, &RTSPAnalysisPage::onGopViewModeChanged);
    }
    if (m_gopViewToggleBtn && m_gopBarWidget) {
        connect(m_gopViewToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
            if (m_gopBarWidget) {
                m_gopBarWidget->setGroupViewEnabled(checked);
            }
        });
    }
}

void RTSPAnalysisPage::onExpertRowChanged(const QModelIndex& current, const QModelIndex&)
{
    if (!current.isValid() || !m_expertModel || !m_packetDetailPresenter) {
        return;
    }

    const PacketSummary packet = m_expertModel->getPacket(current.row());
    const uint64_t frameId = packet.frameNumber;
    if (frameId == 0) {
        return;
    }

    const uint64_t backendFrameId = m_uiFrameToBackendFrame.value(frameId, frameId);
    s_lastSelectedFrameForInfo = frameId;
    m_packetDetailPresenter->showOrRequestDetail(frameId, backendFrameId, &packet);
}

void RTSPAnalysisPage::onGopSelected(uint64_t representativeFrameNo,
                                     qint64 startTimestampMs,
                                     qint64 durationMs,
                                     int frameCount,
                                     int invalidCount,
                                     int lossCount,
                                     int health)
{
    if (!m_packetManager || !m_packetDetailPresenter || representativeFrameNo == 0) {
        return;
    }

    const QList<uint64_t> packetIds = m_packetManager->getPacketsForFrame(representativeFrameNo);
    uint64_t packetFrameId = packetIds.isEmpty() ? representativeFrameNo : packetIds.first();
    PacketSummary packet = m_packetManager->getById(packetFrameId);
    if (packet.frameNumber == 0) {
        packet.frameNumber = packetFrameId;
        packet.videoFrameNo = representativeFrameNo;
        packet.timestamp = startTimestampMs / 1000.0;
        packet.healthStatus = static_cast<PacketSummary::Health>(health);
        packet.info = QString("GOP %1 summary").arg(representativeFrameNo);
    }

    s_lastSelectedFrameForInfo = packet.frameNumber;
    const uint64_t backendFrameId = m_uiFrameToBackendFrame.value(packet.frameNumber, packet.frameNumber);
    m_packetDetailPresenter->showOrRequestDetail(packet.frameNumber, backendFrameId, &packet);

    if (m_gopSummaryLabel) {
        const QString healthLabel = health == PacketSummary::CRITICAL ? "FAIL"
            : (health == PacketSummary::DAMAGED ? "WARN" : "OK");
        m_gopSummaryLabel->setText(QString("%1  |  frame %2  |  %3 ms  |  %4 ms  |  %5 frames  |  loss %6  |  invalid %7")
            .arg(healthLabel)
            .arg(representativeFrameNo)
            .arg(startTimestampMs)
            .arg(durationMs)
            .arg(frameCount)
            .arg(lossCount)
            .arg(invalidCount));
    }
}

void RTSPAnalysisPage::onGopViewModeChanged(bool groupView)
{
    if (m_gopViewToggleBtn) {
        m_gopViewToggleBtn->setText(groupView ? "按 GOP" : "按帧展开");
        if (m_gopViewToggleBtn->isChecked() != groupView) {
            m_gopViewToggleBtn->blockSignals(true);
            m_gopViewToggleBtn->setChecked(groupView);
            m_gopViewToggleBtn->blockSignals(false);
        }
    }
    if (m_gopBarWidget) {
        m_gopBarWidget->setMinimumHeight(groupView ? 180 : 120);
        m_gopBarWidget->updateGeometry();
    }
    if (m_gopSummaryLabel) {
        m_gopSummaryLabel->setText(groupView
            ? "Mode: 按 GOP. Click a GOP band for detail. Drag horizontally to browse older/newer GOPs."
            : "Mode: 按帧展开. Wheel to zoom, drag to pan frame timeline.");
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
    for (int row = startRow; row < rowCount; ++row) {
        const PacketSummary pkt = m_expertModel->getPacket(row);
        if (!filterSrc.trimmed().isEmpty()
            && pkt.srcIp != filterSrc.trimmed()
            && !pkt.srcIp.contains(filterSrc.trimmed(), Qt::CaseInsensitive)) {
            continue;
        }
        if (!filterDst.trimmed().isEmpty()
            && pkt.dstIp != filterDst.trimmed()
            && !pkt.dstIp.contains(filterDst.trimmed(), Qt::CaseInsensitive)) {
            continue;
        }
        if (!filterProto.trimmed().isEmpty()
            && !pkt.protocol.contains(filterProto.trimmed(), Qt::CaseInsensitive)) {
            continue;
        }

        const QString bucket = displayProtocolBucket(pkt);
        stats[bucket] = stats.value(bucket, 0.0) + 1.0;
    }

    if (stats.isEmpty()) {
        return stats;
    }

    // Keep the pie stable and readable even when a bucket is currently absent.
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
    if (m_sessionRuntimeLabel) {
        if (m_isAnalyzing && m_sessionStartTimeMs > 0) {
            const qint64 elapsedMs = qMax<qint64>(0, QDateTime::currentMSecsSinceEpoch() - m_sessionStartTimeMs);
            const qint64 totalSeconds = elapsedMs / 1000;
            const qint64 hours = totalSeconds / 3600;
            const qint64 minutes = (totalSeconds % 3600) / 60;
            const qint64 seconds = totalSeconds % 60;
            const QString text = hours > 0
                ? QString("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'))
                : QString("%1:%2").arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'));
            m_sessionRuntimeLabel->setText(text);
            m_sessionRuntimeLabel->setToolTip(QString("Running: %1\nStarted: %2")
                .arg(redactRtspUrl(m_activeSessionUrl),
                     QDateTime::fromMSecsSinceEpoch(m_sessionStartTimeMs).toString(Qt::ISODate)));
        } else if (m_sessionStartTimeMs <= 0) {
            m_sessionRuntimeLabel->setText("--:--");
            m_sessionRuntimeLabel->setToolTip("No active RTSP session.");
        }
    }

    if (m_analysisTabs && m_analysisTabs->currentWidget() == m_aiAnalysisWidget) {
        refreshAiContextPreview(false);
    }

    if (!m_batchCountdownLabel) {
        return;
    }

    const qint64 elapsed = m_batchElapsedTimer.elapsed();
    const int remaining = qMax(0, m_targetBatchInterval - static_cast<int>(elapsed));

    if (!m_isAnalyzing) {
        m_batchCountdownLabel->setText("Refresh: -- ms");
        m_batchCountdownLabel->setStyleSheet(theme::refreshLabelIdleStyle());
        return;
    }

    m_batchCountdownLabel->setText(QString("Refresh: %1 ms").arg(remaining));
    if (remaining < 50) {
        m_batchCountdownLabel->setStyleSheet(theme::refreshLabelWarningStyle());
    } else {
        m_batchCountdownLabel->setStyleSheet(theme::refreshLabelActiveStyle());
    }
}

} // namespace nccs
