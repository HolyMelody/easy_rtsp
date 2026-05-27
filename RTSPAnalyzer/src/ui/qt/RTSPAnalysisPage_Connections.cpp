#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QFile>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QPushButton>
#include <QRegularExpression>
#include <QStyle>
#include <QTextCursor>
#include <QTextStream>
#include <QSignalBlocker>
#include <QTimer>

#include "ModernMessageDialog.h"
#include "analysis/TabVisibilityUpdater.h"
#include "application/controllers/RTSPPlayerController.h"
#include "ui/qt/AiChatDelegate.h"
#include "ui/qt/AiToolCardWidget.h"
#include "ui/qt/PacketDetailPresenter.h"
#include "ui/qt/ThemeManager.h"
#include "ui/qt/UiTheme.h"

#include <QAbstractItemView>
#include <QListView>
#include <QListWidget>
#include <QListWidgetItem>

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
    if (m_connectionsInitialized) {
        return;
    }
    m_connectionsInitialized = true;

    // Theme toggle — light/dark live switch confined to the AI Analysis tab.
    if (m_aiThemeToggleBtn) {
        connect(m_aiThemeToggleBtn, &QPushButton::clicked, this, [this]() {
            ThemeManager::instance().toggle();
        });
        connect(&ThemeManager::instance(), &ThemeManager::unsupportedModeRequested, this,
                [this](ThemeManager::Mode requested) {
                    Q_UNUSED(requested);
                    if (m_aiStatusLabel) {
                        m_aiStatusLabel->setText("Theme switch unavailable");
                        m_aiStatusLabel->setProperty("state", "error");
                        m_aiStatusLabel->style()->unpolish(m_aiStatusLabel);
                        m_aiStatusLabel->style()->polish(m_aiStatusLabel);
                    }
                });
        connect(&ThemeManager::instance(), &ThemeManager::modeChanged, this,
                [this](ThemeManager::Mode mode) {
                    if (m_aiThemeToggleBtn) {
                        m_aiThemeToggleBtn->setText(mode == ThemeManager::Mode::Dark
                                                        ? QStringLiteral("☾ Dark")
                                                        : QStringLiteral("☀ Light"));
                    }
                    // Re-apply the AI tab QSS to the page root so token-driven
                    // backgrounds/borders flip with the theme.
                    if (auto* root = findChild<QWidget*>("aiAnalysisRoot")) {
                        root->setStyleSheet(nccs::theme::aiAnalysisPageStyle());
                    }
                    // Only the legacy QTextBrowser path needs a full rebuild here.
                    if (!m_aiChatModel) {
                        renderAiChatHistory();
                    }
                    // The chat delegate bakes role colors into a per-row
                    // QTextDocument CSS; wipe the cache so the next paint picks
                    // up the new palette.
                    if (m_aiChatDelegate) {
                        m_aiChatDelegate->invalidateCache();
                    }
                    if (m_aiChatListView) {
                        m_aiChatListView->viewport()->update();
                    }
                    // Set QTextBrowser document backgrounds for dark mode.
                    // QSS doesn't always cover the text document's default white background.
                    if (m_aiResultView) {
                        QPalette p = m_aiResultView->palette();
                        if (mode == ThemeManager::Mode::Dark) {
                            p.setColor(QPalette::Base, QColor("#252526"));
                            p.setColor(QPalette::Text, QColor("#cccccc"));
                        } else {
                            p.setColor(QPalette::Base, QColor("#FFFFFF"));
                            p.setColor(QPalette::Text, QColor("#0F172A"));
                        }
                        m_aiResultView->setPalette(p);
                    }
                    // Repaint every tool card widget in the side panel.
                    if (m_aiToolCallList) {
                        for (int i = 0; i < m_aiToolCallList->count(); ++i) {
                            auto* item = m_aiToolCallList->item(i);
                            if (!item) continue;
                            if (auto* card = qobject_cast<nccs::AiToolCardWidget*>(
                                    m_aiToolCallList->itemWidget(item))) {
                                card->onThemeChanged();
                            }
                        }
                        m_aiToolCallList->viewport()->update();
                    }
                });
    }

    if (m_videoWidget && m_analyzer) {
        connect(m_videoWidget, &VideoRenderWidget::frameReceived, this,
                [this](const QByteArray&, int, int, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize) {
                    if (m_analyzer) {
                        m_analyzer->recordFrameData(bitstreamSize, pts, isAudio, isKeyFrame, pictType);
                    }
                });
        connect(m_videoWidget, &VideoRenderWidget::audioFrameStatsReceived, this,
                [this](qint64 pts, int bitstreamSize, int, int sampleRate, int) {
                    if (m_analyzer) {
                        m_analyzer->recordFrameData(bitstreamSize, pts, true, false, 0, 0, false, sampleRate);
                    }
                });
        connect(m_videoWidget, &VideoRenderWidget::audioPcmReceived, this,
                [this](int, const QByteArray& pcmData, int sampleRate, int channels) {
                    if (m_audioAnalysisWidget) {
                        m_audioAnalysisWidget->setAudioPcmData(pcmData, sampleRate, channels);
                    }
                });

        connect(m_videoWidget, &VideoRenderWidget::sdpInfoReceived, this,
                [this](int, const nccs::SDPInfo& sdpInfo) {
                    if (m_analyzer) {
                        m_analyzer->updateSDPInfo(sdpInfo);
                    }
                });
        connect(m_videoWidget, &VideoRenderWidget::playbackStatusText,
                this, &RTSPAnalysisPage::handlePlaybackStatusText);
        connect(m_videoWidget, &VideoRenderWidget::playbackErrorText,
                this, &RTSPAnalysisPage::handlePlaybackErrorText);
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
        connect(m_analyzer, &RTSPAnalyzerThread::audioVideoSyncUpdated,
                this, &RTSPAnalysisPage::onAudioVideoSyncUpdated);
        connect(m_analyzer, &RTSPAnalyzerThread::anomalyDetected, this,
                [this](const Anomaly& anomaly) {
                    onAnomalyDetected(anomaly.category, anomaly.description);
                });

        // Handle shadow packets from FFmpeg frame processing with real RTP endpoints
        connect(m_analyzer, &RTSPAnalyzerThread::shadowPacketReceived, this, [this](PacketSummary packet) {
            if (!m_packetManager || m_isShuttingDown) {
                return;
            }

            // Only use shadow packets if we don't have real data from TShark/Probe
            const bool tsharkActive = m_tshark && m_tshark->isRunning();
            const bool probeLinked = m_probeClient && m_probeClient->isConnected()
                && m_probeLinkageToggle && m_probeLinkageToggle->isChecked();
            const bool backendFresh = m_useBackendTruth
                && m_lastBackendDataTime > 0
                && (QDateTime::currentMSecsSinceEpoch() - m_lastBackendDataTime) <= 3000;
            if (tsharkActive || probeLinked || backendFresh) {
                return;  // Real data source available, skip shadow packet
            }

            // Fill in real RTP stream endpoints from sessionStore (NOT 127.0.0.1!)
            const auto& streams = m_sessionStore.rtpStreamSummary();
            if (!streams.isEmpty()) {
                const auto& firstStream = streams.first();
                packet.srcIp = firstStream.srcEndpoint.split(':').first();
                packet.dstIp = firstStream.dstEndpoint.split(':').first();
            } else {
                // If no RTP endpoint info, skip this packet (don't use fake IPs!)
                return;
            }

            packet.frameNumber = m_packetManager->getNextSequence();
            packet.truthSource = PacketSummary::SHADOW;
            m_packetManager->addPacket(packet);
            m_discoveredProtocols.insert(packet.protocol);
        });
    }

    if (m_freezeBtn) {
        connect(m_freezeBtn, &QPushButton::toggled, this, [this](bool checked) {
            if (m_expertModel) {
                m_expertModel->setFrozen(checked);
            }
            if (!checked) {
                if (m_packetTableView) {
                    QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
                }
            }
        });
    }

    if (m_expertModel) {
        connect(m_expertModel, &ExpertTableModel::packetsUpdated, this, [this]() {
            static quint64 s_packetsUpdatedCount = 0;
            static quint64 s_forceRefreshCount = 0;
            static quint64 s_doItemsLayoutCount = 0;
            static quint64 s_viewportUpdateCount = 0;
            ++s_packetsUpdatedCount;
            if (!m_packetManager || !m_packetCountLabel) {
                return;
            }

            const int currentVisible = m_expertModel->rowCount();
            const uint64_t totalGlobal = m_packetManager->currentSequence();
            m_packetCountLabel->setText(QString("Window: %1").arg(currentVisible));
            if (m_totalGlobalCountLabel) {
                m_totalGlobalCountLabel->setText(QString("Total: %1").arg(totalGlobal));
            }

            if (m_freezeBtn && m_freezeBtn->isChecked()) {
                return;
            }

            m_batchElapsedTimer.restart();
            markTabRefreshDirty(m_deepDiagnosisWidget);
            markTabRefreshDirty(m_rtpInventoryWidget);
            markTabRefreshDirty(m_aiAnalysisWidget);

            if (m_autoScrollBtn && m_autoScrollBtn->isChecked() && m_packetTableView) {
                QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
            }

            if (!m_lastStatTimer.isValid()) {
                m_lastStatTimer.start();
            }
            if (m_lastStatTimer.elapsed() >= 1000) {
                m_lastStatTimer.restart();
                markTabRefreshDirty(m_deepDiagnosisWidget);
            }
            if (s_packetsUpdatedCount <= 5 || (s_packetsUpdatedCount % 100) == 0) {
                const QString currentTab = (m_analysisTabs && m_analysisTabs->currentWidget())
                    ? m_analysisTabs->tabText(m_analysisTabs->currentIndex())
                    : QString("<none>");
                qDebug() << "[DeepDiagnosis][Model->View] updates=" << s_packetsUpdatedCount
                         << "forceRefresh=" << s_forceRefreshCount
                         << "doItemsLayout=" << s_doItemsLayoutCount
                         << "viewportUpdate=" << s_viewportUpdateCount
                         << "managerCount=" << (qulonglong)m_packetManager->count()
                         << "rowCount=" << m_expertModel->rowCount()
                         << "hideKeepAlive=" << (m_hideKeepAliveCheck && m_hideKeepAliveCheck->isChecked())
                         << "frozen=" << (m_freezeBtn && m_freezeBtn->isChecked())
                         << "tab=" << currentTab;
            }
        });
    }

    if (m_packetManager) {
        connect(m_packetManager, &PacketIndexManager::packetAdded, this, [this](const PacketSummary& packet) {
            m_sessionStore.addPacket(packet);
        });
    }

    if (m_tshark) {
        auto ingestTsharkPackets = [this](const QVector<TSharkPacket>& packets, bool forceRefreshAfterIngest) {
            if (!m_packetManager) {
                return;
            }
            for (const auto& packet : packets) {
                const uint64_t uiFrameNumber = m_packetManager->getNextSequence();
                PacketSummary summary = makeSummaryFromTSharkPacket(packet, uiFrameNumber);
                if (packet.frameNumber > 0) {
                    if (m_packetDetailPresenter) {
                        m_packetDetailPresenter->rememberUiBackendFrame(
                            uiFrameNumber,
                            static_cast<uint64_t>(packet.frameNumber));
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
                        nalu.videoFrameNo = m_packetManager ? m_packetManager->currentSequence() : 0;
                    }
                    if (nalu.type == NALUType::IDR) {
                        if (m_localGopIndex == 0) {
                            m_localGopIndex = 1;
                        } else {
                            ++m_localGopIndex;
                        }
                    }
                    nalu.gopIndex = m_localGopIndex;
                    onNaluCaptured(nalu);
                }

                if (m_expertModel && !summary.info.isEmpty()) {
                    m_expertModel->setSmartInfo(summary.frameNumber, summary.info);
                }
                m_packetManager->addPacket(summary);
                m_discoveredProtocols.insert(summary.protocol);
                if (summary.truthSource == PacketSummary::TSHARK) {
                    m_lastRealPacketTimestamp = summary.timestamp;
                }
            }
            if (forceRefreshAfterIngest && m_expertModel) {
                m_expertModel->forceRefresh();
            }
        };

        connect(m_tshark, &TSharkProcess::errorOccurred, this, [this](const QString& error) {
            if (shouldSuppressRuntimeDialog(this)) {
                return;
            }
            ModernMessageDialog::showError(this, "TShark Error", error);
        });

        connect(m_tshark, &TSharkProcess::packetsReceivedBatch, this, [ingestTsharkPackets](const QVector<TSharkPacket>& packets) {
            ingestTsharkPackets(packets, false);
        });
        connect(m_tshark, &TSharkProcess::analysisFinished, this, [ingestTsharkPackets](const QVector<TSharkPacket>& packets) {
            ingestTsharkPackets(packets, true);
        });
        connect(m_tshark, &TSharkProcess::packetReceived, this, [this, ingestTsharkPackets](const TSharkPacket& packet) {
            if (m_isShuttingDown) {
                return;
            }
            ingestTsharkPackets(QVector<TSharkPacket>{packet}, false);
        });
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
        connect(m_gopBarWidget, &GopBarWidget::followLiveEdgeChanged, this, [this](bool enabled) {
            if (m_gopFollowToggleBtn && m_gopFollowToggleBtn->isChecked() != enabled) {
                m_gopFollowToggleBtn->blockSignals(true);
                m_gopFollowToggleBtn->setChecked(enabled);
                m_gopFollowToggleBtn->blockSignals(false);
            }
        });
    }
    if (m_gopViewToggleBtn && m_gopBarWidget) {
        connect(m_gopViewToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
            if (m_gopBarWidget) {
                m_gopBarWidget->setGroupViewEnabled(checked);
            }
        });
    }
    if (m_gopFollowToggleBtn && m_gopBarWidget) {
        connect(m_gopFollowToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
            if (m_gopBarWidget) {
                m_gopBarWidget->setFollowLiveEdge(checked);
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

    const uint64_t backendFrameId = m_packetDetailPresenter->backendFrameForUi(frameId);
    m_packetDetailPresenter->showOrRequestDetail(frameId, backendFrameId, &packet);
}

void RTSPAnalysisPage::onGopSelected(const GopSummaryItem& gop)
{
    if (!m_packetManager || !m_packetDetailPresenter || gop.representativeFrameNo == 0) {
        return;
    }

    const QList<uint64_t> packetIds = m_packetManager->getPacketsForFrame(gop.representativeFrameNo);
    uint64_t packetFrameId = packetIds.isEmpty() ? gop.representativeFrameNo : packetIds.first();
    PacketSummary packet = m_packetManager->getById(packetFrameId);
    if (packet.frameNumber == 0) {
        packet.frameNumber = packetFrameId;
        packet.videoFrameNo = gop.representativeFrameNo;
        packet.timestamp = gop.startTimestampMs / 1000.0;
        packet.healthStatus = gop.health;
        packet.info = QString("GOP %1 summary").arg(gop.gopIndex);
    }

    const uint64_t backendFrameId = m_packetDetailPresenter->backendFrameForUi(packet.frameNumber);
    m_packetDetailPresenter->showOrRequestDetail(packet.frameNumber, backendFrameId, &packet);

    if (m_gopSummaryLabel) {
        const QString healthLabel = gop.health == PacketSummary::CRITICAL ? "FAIL"
            : (gop.health == PacketSummary::DAMAGED ? "WARN" : "OK");
        m_gopSummaryLabel->setText(QString("%1  |  GOP %2  |  frame %3  |  %4 ms  |  %5 frames  |  loss %6  |  invalid %7")
            .arg(healthLabel)
            .arg(gop.gopIndex)
            .arg(gop.representativeFrameNo)
            .arg(gop.durationMs)
            .arg(gop.frameCount)
            .arg(gop.lossCount)
            .arg(gop.invalidCount));
    }
}

void RTSPAnalysisPage::onGopViewModeChanged(bool groupView)
{
    if (m_gopViewToggleBtn) {
        m_gopViewToggleBtn->setText(groupView ? "By GOP" : "Expand by Frame");
        if (m_gopViewToggleBtn->isChecked() != groupView) {
            m_gopViewToggleBtn->blockSignals(true);
            m_gopViewToggleBtn->setChecked(groupView);
            m_gopViewToggleBtn->blockSignals(false);
        }
    }
    if (m_gopFollowToggleBtn) {
        m_gopFollowToggleBtn->setEnabled(!groupView);
        if (groupView && !m_gopFollowToggleBtn->isChecked()) {
            m_gopFollowToggleBtn->blockSignals(true);
            m_gopFollowToggleBtn->setChecked(true);
            m_gopFollowToggleBtn->blockSignals(false);
        }
    }
    if (m_gopBarWidget) {
        m_gopBarWidget->setMinimumHeight(180);
        m_gopBarWidget->updateGeometry();
    }
    if (m_gopSummaryLabel) {
        m_gopSummaryLabel->setText(groupView
            ? "Mode: By GOP. Latest GOPs stay visible and slide like a conveyor. Horizontal pan is locked; use wheel to zoom for comparison."
            : "Mode: Expand by Frame. Wheel to zoom, drag to pan frame timeline.");
    }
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
        simple.name = info.title;
        simple.priority = info.priority;
        simple.isStatic = info.visible;
        simple.controllerChecked = info.controller ? info.controller->isChecked() : false;
        infos.append(simple);
    }

    nccs::updateTabVisibility(m_analysisTabs, infos);
    if (QWidget* active = m_analysisTabs->currentWidget()) {
        markTabRefreshDirty(active);
    }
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

    if (m_probeCaptureArmed && !m_probeEmptyWatchdogRaised && m_isAnalyzing && m_probeClient && m_probeClient->isConnected()) {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (m_probeCaptureArmTimeMs > 0
            && nowMs - m_probeCaptureArmTimeMs >= 5000
            && m_lastBackendDataTime < m_probeCaptureArmTimeMs) {
            m_probeEmptyWatchdogRaised = true;
            const QString iface = currentProbeInterfaceSelection();
            const QString summary = QString("Probe capture armed for 5s but no backend packet summaries arrived. url=%1 iface=%2")
                .arg(redactRtspUrl(m_activeSessionUrl.isEmpty() ? (m_urlInput ? m_urlInput->text().trimmed() : QString()) : m_activeSessionUrl),
                     iface.isEmpty() ? QString("AUTO") : iface);
            if (m_probeLogView) {
                m_probeLogView->append(QString("[WARN] %1").arg(summary));
            }
            if (m_statusLabel) {
                m_statusLabel->setText("Probe capture armed but no packets arrived");
            }
            recordDiagnosticEvent("PROBE",
                                  "warning",
                                  "Probe capture produced no packets",
                                  summary,
                                  "probe",
                                  "Watchdog fired after 5000ms without packetSummaryReceived");
        }
    }

    if (!m_batchCountdownLabel) {
        return;
    }

    const qint64 elapsed = m_batchElapsedTimer.elapsed();
    const int remaining = qMax(0, m_targetBatchInterval - static_cast<int>(elapsed));

    if (!m_isAnalyzing) {
        m_batchCountdownLabel->setText("Refresh: -- ms");
        if (m_lastCountdownState != CountdownState::Idle) {
            m_batchCountdownLabel->setStyleSheet(theme::refreshLabelIdleStyle());
            m_lastCountdownState = CountdownState::Idle;
        }
        return;
    }

    m_batchCountdownLabel->setText(QString("Refresh: %1 ms").arg(remaining));
    if (remaining < 50) {
        if (m_lastCountdownState != CountdownState::Warning) {
            m_batchCountdownLabel->setStyleSheet(theme::refreshLabelWarningStyle());
            m_lastCountdownState = CountdownState::Warning;
        }
    } else {
        if (m_lastCountdownState != CountdownState::Active) {
            m_batchCountdownLabel->setStyleSheet(theme::refreshLabelActiveStyle());
            m_lastCountdownState = CountdownState::Active;
        }
    }
}

void RTSPAnalysisPage::onAudioVideoSyncUpdated(const AudioVideoSyncMetrics& metrics)
{
    if (m_audioAnalysisWidget) {
        m_audioAnalysisWidget->setSyncMetrics(metrics);
        if (m_analyzer && m_analyzer->getAudioVideoSyncAnalyzer()) {
            m_audioAnalysisWidget->updateHistoricalSamples(
                m_analyzer->getAudioVideoSyncAnalyzer()->getHistoricalSamples());
        }
    }
}

} // namespace nccs
