#include "RTSPAnalysisPage.h"
#include "ui/qt/VideoRenderWidget.h"
#include "ui/qt/SequenceDiagramWidget.h"
#include "ModernMessageDialog.h"
#include "analysis/RTSPDataModels.h"
#include "analysis/SDPParser.h"
#include "analysis/SDPTranslator.h"
#include "analysis/ReportExporterMd.h"
#include "analysis/ReportExporterJson.h"
#include "analysis/RTSPAnalyzerThread.h"
#include "analysis/ComplianceScorer.h"
#include "analysis/TransportHealthScorer.h"
#include "analysis/CodecScorer.h"
#include "application/controllers/RTSPPlayerController.h"
#include "infrastructure/network/TSharkProcess.h"
#include <QPainter>
#include <QScrollBar>
#include "infrastructure/EnvironmentChecker.h"
#include "qcustomplot.h"
#include <QFileDialog>
#include <QHeaderView>
#include <QApplication>
#include <QDateTime>
#include <QMessageBox>
#include <QTimer>
#include <QScrollArea>
#include <QGuiApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QMenu>
#include <QAction>
#include <QShortcut>
#include <QRegularExpression>
#include "ui/qt/NativeFlowWidget.h"
#include "infrastructure/network/ProbeClient.h"
#include "ui/qt/ExpertTableModel.h"
#include "analysis/PacketIndexManager.h"
#include "ui/qt/ProtocolPieWidget.h"
#include <QTreeView>
#include <QStandardItemModel>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "ui/qt/ColorHintDelegate.h"
#include <QMap>
#include <QElapsedTimer>
#include <memory>

namespace nccs {

static uint64_t s_lastSelectedFrameForInfo = 0;

static QString extractSummaryFromJson(const QJsonObject& layers) {
    auto getFirst = [](const QJsonValue& val) -> QString {
        if (val.isArray()) return val.toArray().first().toString();
        return val.toString();
    };

    // 1. 涓氬姟灞傜粨璁轰紭鍏?(RTSP/SDP)
    if (layers.contains("rtsp")) {
        QJsonObject o = layers.value("rtsp").toObject();
        QString m = getFirst(o.value("rtsp_rtsp_method"));
        QString c = getFirst(o.value("rtsp_rtsp_status_code"));
        if (!m.isEmpty()) return m;
        if (!c.isEmpty()) return "Reply: " + c;
    }
    if (layers.contains("sdp")) return "SDP Description";

    // 2. 濯掍綋娴佺粨璁?(RTP/RTCP)
    if (layers.contains("rtp")) {
        QJsonObject o = layers.value("rtp").toObject();
        return "RTP Seq=" + getFirst(o.value("rtp_rtp_seq"));
    }
    if (layers.contains("rtcp")) return "RTCP Report";

    // 3. 寮傚父鐩戞帶 (鍝ㄥ叺妯″紡)
    if (layers.contains("tcp")) {
        QJsonObject o = layers.value("tcp").toObject();
        QString flags = getFirst(o.value("tcp_tcp_flags_str"));
        if (flags.contains("RST", Qt::CaseInsensitive)) return "鈿狅笍 TCP [RST]";
        if (flags.contains("FIN", Qt::CaseInsensitive)) return "TCP [FIN]";
    }

    // 4. 鐗规畩璁惧鍙戠幇
    if (layers.contains("eth")) {
        QString srcResolved = getFirst(layers.value("eth").toObject().value("eth_eth_src_oui_resolved"));
        if (srcResolved.contains("Tp-Link", Qt::CaseInsensitive)) return "[Tp-Link Device]";
        if (srcResolved.contains("Tenda", Qt::CaseInsensitive)) return "[Tenda Device]";
    }

    // 5. 鍙戠幇鏈嶅姟
    if (layers.contains("data")) {
        QString rawData = getFirst(layers.value("data").toObject().value("data_data_data"));
        if (rawData.contains("http", Qt::CaseInsensitive)) return "Discovery (HTTP)";
    }

    // 鍏滃簳缁撹
    if (layers.contains("tcp")) return "TCP Data";
    if (layers.contains("udp")) return "UDP Payload";
    return "Data Payload";
}

// 缂撳瓨鏈€杩?2000 涓寘鐨勬櫤鑳芥憳瑕侊紝渚涘垪琛ㄦā鍨嬭法鏂囦欢浣跨敤
QMap<uint64_t, QString> s_smartInfoCache;

void RTSPAnalysisPage::startWithUrl(const QString& url)
{
    if (m_urlInput) {
        m_urlInput->setText(url);
    }
    QMetaObject::invokeMethod(this, [this]() {
        onPlayClicked();
    }, Qt::QueuedConnection);
}

RTSPAnalysisPage::RTSPAnalysisPage(QWidget* parent)
    : QWidget(parent)
    , m_controlPanel(nullptr)
    , m_mainSplitter(nullptr)
    , m_analysisSplitter(nullptr)
    , m_videoWidget(nullptr)
    , m_videoContainer(nullptr)
    , m_analysisTabs(nullptr)
    , m_sequenceDiagramWidget(nullptr)
    , m_nativeFlowWidget(nullptr)
    , m_signalingViewWidget(nullptr)
    , m_sdpTranslationWidget(nullptr)
    , m_qosChartsWidget(nullptr)
    , m_scoreDashboardWidget(nullptr)
    , m_signalingTable(nullptr)
    , m_sdpTranslationText(nullptr)
    , m_lossChart(nullptr)
    , m_bitrateChart(nullptr)
    , m_jitterChart(nullptr)
    , m_lossGraph(nullptr)
    , m_bitrateGraph(nullptr)
    , m_jitterGraph(nullptr)
    , m_urlInput(nullptr)
    , m_playButton(nullptr)
    , m_pauseButton(nullptr)
    , m_exportJsonButton(nullptr)
    , m_exportMarkdownButton(nullptr)
    , m_statusLabel(nullptr)
    , m_overallScoreLabel(nullptr)
    , m_scoreCategoryLabel(nullptr)
    , m_complianceScoreLabel(nullptr)
    , m_complianceDeductionLabel(nullptr)
    , m_transportScoreLabel(nullptr)
    , m_transportConfidenceLabel(nullptr)
    , m_codecScoreLabel(nullptr)
    , m_codecDetailsLabel(nullptr)
    , m_analyzer(nullptr)
    , m_complianceScorer(nullptr)
    , m_transportScorer(nullptr)
    , m_codecScorer(nullptr)
    , m_isAnalyzing(false)
{
    setupUi();
    applyModernStyle();

    qDebug() << "[RTSPAnalysisPage] Creating analyzer thread";
    m_analyzer = new RTSPAnalyzerThread(this);
    qDebug() << "[RTSPAnalysisPage] Analyzer created:" << m_analyzer;

    m_complianceScorer = new ComplianceScorer();
    m_transportScorer = new TransportHealthScorer();
    m_codecScorer = new CodecScorer();

    m_packetManager = new PacketIndexManager(1000000, this);
    m_expertModel = new ExpertTableModel(this);
    m_expertModel->setManager(m_packetManager);

    // 鍏抽敭淇锛歴etupUi() 闃舵 setupDeepDiagnosisArea() 鍙兘宸插垱寤?m_packetTableView锛?    // 浣嗗綋鏃?m_expertModel 灏氭湭 new锛屽鑷?View 缁戝畾浜嗙┖ model銆傝繖閲屽繀椤婚噸缁戜竴娆°€?    if (m_packetTableView) {
        m_packetTableView->setModel(m_expertModel);

        // Selection -> request detail (寮哄埗鍚屾锛氭棤璁烘槸鍚﹀喕缁擄紝鎵嬪姩閫夋嫨蹇呴』瑙﹀彂璇︽儏鏇存柊)
        if (m_packetTableView->selectionModel()) {
            connect(m_packetTableView->selectionModel(), &QItemSelectionModel::currentRowChanged,
                    this, [this](const QModelIndex& current, const QModelIndex&) {
                if (current.isValid() && m_expertModel) {
                    auto pkt = m_expertModel->getPacket(current.row());
                    s_lastSelectedFrameForInfo = pkt.frameNumber;
                    
                    // 1. 鍚屾娓呯悊鏃ц鍥撅紝閬垮厤娈嬬暀
                    m_protocolTree->clear();
                    m_hexView->clear();
                    m_protocolTree->setHeaderLabel(QString(" 鍗忚灞傜骇瑙ｆ瀽 (Frame %1): 姝ｅ湪璇锋眰璇︽儏...").arg(pkt.frameNumber));
                    
                    if (m_infoDetailView) {
                        m_infoDetailView->setPlainText(pkt.info);
                    }

                    // 2. 鍙戣捣寮傛璇锋眰
                    if (m_probeClient) {
                        m_probeClient->requestPacketDetail(pkt.frameNumber);
                    }
                }
            });
        }

        // packetsUpdated -> 鍐荤粨/婊氬姩/楗煎浘/鎶栧姩
        connect(m_expertModel, &ExpertTableModel::packetsUpdated, this, [this]() {
            if (!m_packetManager || !m_packetCountLabel) return;
            int total = m_packetManager->count();
            m_packetCountLabel->setText(QString("鎶ユ枃鎬绘暟: %1").arg(total));

            // 鍐荤粨锛氬仠姝竴鍒?UI 鍒锋柊锛堜笉鍙楅檷棰戝奖鍝嶏紝绔嬪嵆鐢熸晥锛?            if (m_freezeBtn && m_freezeBtn->isChecked()) return;

            // 鑷姩婊氬姩锛堟瘡娆￠兘鎵ц锛屼笉鍙楅檷棰戝奖鍝嶏級
            if (m_autoScrollBtn && m_autoScrollBtn->isChecked()) {
                QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
            }

            // 闄嶉 500ms锛堝彧褰卞搷缁熻璁＄畻锛屼笉褰卞搷婊氬姩鍜屽喕缁擄級
            if (!m_lastStatTimer.isValid()) m_lastStatTimer.start();
            if (m_lastStatTimer.elapsed() < 500) return;
            m_lastStatTimer.restart();

            // 鍓嶇鍗忚缁熻
            QMap<QString, double> stats;
            int startIdx = qMax(0, total - 1000);
            for (int i = startIdx; i < total; ++i) {
                auto pkt = m_packetManager->getAt(i);
                stats[pkt.protocol] = stats.value(pkt.protocol, 0.0) + 1.0;
            }
            
            // 琛ラ綈宸茬粡鍙戠幇浣嗗綋鍓?1000 涓寘涓病鏈夊嚭鐜扮殑鍗忚锛岃涓?0%
            for (const QString& proto : m_discoveredProtocols) {
                if (!stats.contains(proto)) {
                    stats[proto] = 0.0;
                }
            }

            if (m_protocolPieWidget) m_protocolPieWidget->setData(stats);
        });

        // 鍐荤粨鎸夐挳 -> 鎺у埗 Model 鐨?frozen 鐘舵€?        if (m_freezeBtn) {
            connect(m_freezeBtn, &QPushButton::toggled, this, [this](bool checked) {
                if (m_expertModel) {
                    m_expertModel->setFrozen(checked);
                }
                if (!checked) {
                    // 瑙ｅ喕锛氬己鍒跺埛鏂板埌鏈€鏂版暟鎹?+ 婊氬姩鍒板簳閮?                    if (m_expertModel) {
                        m_expertModel->forceRefresh();
                    }
                    if (m_packetTableView) {
                        QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
                    }
                    // 鍚屾椂鍒锋柊楗煎浘缁熻
                    if (m_packetManager && m_protocolPieWidget) {
                        int total = m_packetManager->count();
                        QMap<QString, double> stats;
                        int start = qMax(0, total - 1000);
                        for (int i = start; i < total; ++i) {
                            auto pkt = m_packetManager->getAt(i);
                            stats[pkt.protocol] = stats.value(pkt.protocol, 0.0) + 1.0;
                        }
                        m_protocolPieWidget->setData(stats);
                    }
                }
            });
        }
    }

    m_tshark = new TSharkProcess(this);
    connect(m_tshark, &TSharkProcess::errorOccurred, this, [this](const QString& error) {
        ModernMessageDialog::showError(this, "TShark 鍒嗘瀽閿欒", error);
    });

    // Probe/Linkage client (蹇呴』鍦?connect 涔嬪墠鍒涘缓锛?
    m_probeClient = new ProbeClient(this);
    m_probeReconnectTimer = new QTimer(this);
    m_probeReconnectTimer->setInterval(3000);
    connect(m_probeReconnectTimer, &QTimer::timeout, this, &RTSPAnalysisPage::onAutoReconnectTick);

    connect(m_probeClient, &ProbeClient::connectionStatusChanged, this, &RTSPAnalysisPage::onProbeConnectionChanged);
    connect(m_probeClient, &ProbeClient::summaryReceived, this, &RTSPAnalysisPage::onProbeSummaryReceived);
    connect(m_probeClient, &ProbeClient::logMessage, this, &RTSPAnalysisPage::onProbeLogMessage);

    // 缁熶竴淇″彿缁戝畾锛氶€氳繃 reconnectProbeSignals() 闆嗕腑绠＄悊鏁版嵁淇″彿
    // (鍖呭惈 V3.0 鍏ㄨ鐩?Payload 鎻愬彇寮曟搸 + 8 灞?JSON 闃插尽)
    reconnectProbeSignals();

    qDebug() << "[RTSPAnalysisPage] Connecting analyzer signals";
    connect(m_analyzer, &RTSPAnalyzerThread::signalingRecordCaptured, this, &RTSPAnalysisPage::onSignalingRecordCaptured);
    connect(m_analyzer, &RTSPAnalyzerThread::sdpParsed, this, &RTSPAnalysisPage::onSdpParsed);
    connect(m_analyzer, &RTSPAnalyzerThread::rtpStatsUpdated, this, &RTSPAnalysisPage::onRtpStatsUpdated);
    connect(m_analyzer, &RTSPAnalyzerThread::naluCaptured, this, &RTSPAnalysisPage::onNaluCaptured);
    connect(m_analyzer, &RTSPAnalyzerThread::gopMetricsUpdated, this, &RTSPAnalysisPage::onGopMetricsUpdated);
    connect(m_analyzer, &RTSPAnalyzerThread::connectionStatusChanged, this, &RTSPAnalysisPage::onConnectionStatusChanged);
    connect(m_analyzer, &RTSPAnalyzerThread::errorOccurred, this, &RTSPAnalysisPage::onErrorOccurred);
    connect(m_analyzer, &RTSPAnalyzerThread::anomalyDetected, this, [this](const Anomaly& anomaly) {
        qDebug() << "[RTSPAnalysisPage] Anomaly detected:" << anomaly.id << anomaly.severity << anomaly.description;
        // Show anomaly in status bar
        QString icon = (anomaly.severity == "error") ? "鉂? : "鈿狅笍";
        m_statusLabel->setText(QString("%1 %2: %3").arg(icon, anomaly.severity, anomaly.description));
    });
    qDebug() << "[RTSPAnalysisPage] All analyzer signals connected";

    connect(m_analyzer, &RTSPAnalyzerThread::metadataReady, this, &RTSPAnalysisPage::onMetadataReady);
    
    // Connect video frame signal to analyzer for QoS estimation
    // (frameReceived emits QByteArray,int,int; we only need the size)
    if (m_videoWidget) {
        connect(m_videoWidget, &VideoRenderWidget::frameReceived, this, [this](const QByteArray& frameData, int width, int height, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize) {
            if (m_analyzer) {
                m_analyzer->recordFrameData(bitstreamSize, pts, isAudio, isKeyFrame, pictType);
            }
        });
        qDebug() << "[RTSPAnalysisPage] Video frame signal connected to analyzer";

        connect(m_videoWidget, &VideoRenderWidget::metadataReceived, this, &RTSPAnalysisPage::onMetadataReady);

        connect(m_videoWidget, &VideoRenderWidget::sdpInfoReceived, this, [this](int channelId, const nccs::SDPInfo& sdpInfo) {
            Q_UNUSED(channelId);
            if (m_analyzer) {
                m_analyzer->updateSDPInfo(sdpInfo); // This emits sdpParsed 鈫?onSdpParsed 鈫?updateSDPTranslation + updateScores
            }
        });
    }
}

RTSPAnalysisPage::~RTSPAnalysisPage() = default;

void GopBarWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);

    if (m_history.isEmpty()) {
        painter.fillRect(rect(), QColor("#1a1a2e"));
        return;
    }

    // 1. Calculate total bytes in current history window
    qint64 totalBytes = 0;
    for (const auto& nalu : m_history) {
        totalBytes += nalu.size;
    }
    if (totalBytes == 0) return;

    // 2. Zoom and Pan model
    const double widgetWidth = width();
    const double widgetHeight = height();
    const double effectiveWidth = widgetWidth * m_zoomFactor;
    
    // currentX starts from the left. 
    // If zoom=1, currentX=0.
    // If zoom>1, we anchor to the right minus our pan offset.
    double currentX = (widgetWidth - effectiveWidth) + m_panOffsetPx;

    for (const auto& nalu : m_history) {
        double ratio = (double)nalu.size / totalBytes;
        double blockWidth = ratio * effectiveWidth;

        QColor color;
        switch (nalu.type) {
            case NALUType::IDR:     color = QColor("#FF3B30"); break; // Vibrant Apple Red
            case NALUType::P_Slice: color = QColor("#007AFF"); break; // Vibrant Apple Blue
            case NALUType::B_Slice: color = QColor("#5AC8FA"); break; // Vibrant Apple Cyan
            case NALUType::Slice:   color = QColor("#007AFF"); break;
            case NALUType::SPS:
            case NALUType::PPS:
            case NALUType::VPS:     color = QColor("#34C759"); break; // Vibrant Apple Green
            case NALUType::SEI:     color = QColor("#FFCC00"); break; // Vibrant Apple Yellow
            default:                color = QColor("#8E8E93"); break;
        }

        // Draw the block with pure solid color (no noise/lines)
        QRectF blockRect(currentX, 0, blockWidth + 0.5, widgetHeight); // +0.5 to avoid subpixel gaps
        painter.fillRect(blockRect, color);

        currentX += blockWidth;
    }
}

void GopBarWidget::wheelEvent(QWheelEvent* event)
{
    double delta = event->angleDelta().y() / 120.0;
    double oldZoom = m_zoomFactor;
    
    if (delta > 0) {
        m_zoomFactor *= 1.25; // Faster zoom in
    } else {
        m_zoomFactor /= 1.25; // Faster zoom out
    }
    
    m_zoomFactor = qBound(1.0, m_zoomFactor, 100.0);
    
    if (m_zoomFactor == 1.0) {
        m_panOffsetPx = 0; // Reset pan when zoomed out
    }
    
    if (oldZoom != m_zoomFactor) {
        update();
    }
    event->accept();
}

void GopBarWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_lastMousePos = event->pos();
        setCursor(Qt::SizeAllCursor);
        event->accept();
    }
}

void GopBarWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging) {
        int dx = event->pos().x() - m_lastMousePos.x();
        m_panOffsetPx += dx;
        
        // Bounds check for pan: don't pan too far right or left
        double widgetWidth = width();
        double effectiveWidth = widgetWidth * m_zoomFactor;
        // maxPan: when scrolled all the way to the oldest data
        double maxPan = effectiveWidth - widgetWidth; 
        
        m_panOffsetPx = qBound(0.0, m_panOffsetPx, maxPan);
        
        m_lastMousePos = event->pos();
        update();
        event->accept();
    }
}

void GopBarWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = false;
        setCursor(Qt::ArrowCursor);
        event->accept();
    }
}

void RTSPAnalysisPage::onPlayClicked()
{
    qDebug() << "[RTSPAnalysisPage] ===== 寮€濮嬪垎鏋愭寜閽鐐瑰嚮 =====";

    // Check critical objects
    if (!m_urlInput) {
        qDebug() << "[RTSPAnalysisPage] ERROR: m_urlInput is null!";
        return;
    }
    if (!m_analyzer) {
        qDebug() << "[RTSPAnalysisPage] ERROR: m_analyzer is null!";
        return;
    }
    if (!m_videoWidget) {
        qDebug() << "[RTSPAnalysisPage] ERROR: m_videoWidget is null!";
        return;
    }
    if (!m_signalingTable) {
        qDebug() << "[RTSPAnalysisPage] ERROR: m_signalingTable is null!";
        return;
    }
    if (!m_sdpTranslationText) {
        qDebug() << "[RTSPAnalysisPage] ERROR: m_sdpTranslationText is null!";
        return;
    }

    qDebug() << "[RTSPAnalysisPage] All critical objects are valid";

    QString url = m_urlInput->text().trimmed();
    qDebug() << "[RTSPAnalysisPage] 杈撳叆鐨凴TSP URL:" << url;

    if (url.isEmpty()) {
        qDebug() << "[RTSPAnalysisPage] URL涓虹┖锛屾樉绀鸿鍛婂璇濇";
        ModernMessageDialog::showWarning(this, "鎻愮ず", "璇疯緭鍏TSP娴佸湴鍧€");
        return;
    }

    if (m_isAnalyzing || m_playButton->isEnabled() == false) {
        qDebug() << "[RTSPAnalysisPage] 姝ｅ湪鍒嗘瀽鎴栭噸缃腑锛屾墽琛屽己鍔涚墿鐞嗘竻鐞?;
        
        // 1. 绂佺敤鎸夐挳锛岄槻姝㈣繛鐐瑰鑷翠俊鍙烽噸鍏?        m_playButton->setEnabled(false);
        m_playButton->setText("姝ｅ湪閲嶇疆...");

        // 2. 鏍稿績鍔犲浐锛氱珛鍗虫柇寮€鎵€鏈夊彲鑳藉紩璧?UI 妯″瀷宕╂簝鐨勫紓姝ユ暟鎹俊鍙?        disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, nullptr, nullptr);
        disconnect(m_probeClient, &ProbeClient::packetDetailReceived, nullptr, nullptr);
        disconnect(m_probeClient, &ProbeClient::summaryReceived, nullptr, nullptr);

        // 3. 鍋滄鏈湴鍒嗘瀽鍜岃棰戠粍浠?        m_analyzer->stopAnalysis();
        m_videoWidget->stop();

        // 4. 鍙戦€佸己鍒堕噸缃寚浠?        if (m_probeClient && m_probeClient->isConnected()) {
            m_probeClient->sendResetCapture();
        }

        // 5. 寤惰繜 500ms 绛夊緟鍚庣娓呯悊瀹屾垚骞舵竻绌烘湰鍦版ā鍨嬶紝鍐嶆仮澶嶄俊鍙疯繛鎺?        QTimer::singleShot(500, this, [this, url]() {
            // 褰诲簳娓呯┖鏃фā鍨嬫暟鎹紝闃叉绱㈠紩閿欎綅
            if (m_packetManager) m_packetManager->clear();
            if (m_expertModel) {
                m_expertModel->setFilter("", "", ""); 
                // 鍐呴儴宸插惈娓呯┖閫昏緫
            }
            
            // 閲嶆柊缁戝畾淇″彿锛堟鏃剁幆澧冨凡娲佸噣锛?            reconnectProbeSignals();
            
            // 缁х画鎵ц姝ｅ父鐨勬挱鏀炬祦绋?            proceedWithPlay(url);
        });
        return;
    }

    proceedWithPlay(url);
}

void RTSPAnalysisPage::reconnectProbeSignals()
{
    // 瀹夊叏鏂紑锛氶槻姝㈤噸澶嶈繛鎺ュ鑷村悓涓€淇″彿瑙﹀彂澶氭
    disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, this, nullptr);
    disconnect(m_probeClient, &ProbeClient::packetDetailReceived, this, nullptr);
    disconnect(m_probeClient, &ProbeClient::summaryReceived, this, nullptr);

    // 閲嶆柊杩炴帴琚柇寮€鐨勪俊鍙?    connect(m_probeClient, &ProbeClient::packetSummaryReceived, this, [this](const nccs::PacketSummary& pkt) {
        if (m_packetManager) {
            m_packetManager->addPacket(pkt);
            m_discoveredProtocols.insert(pkt.protocol);
        }
    });

    connect(m_probeClient, &ProbeClient::packetDetailReceived, this, [this](uint64_t frameId, const QString& json) {
        if (!m_protocolTree || !m_hexView) return;

        // ===== 缁堟瀬 JSON 闃插尽寮曟搸 (V3.2 纰庣焊鏈烘仮澶嶇増) =====
        QString cleanJson = json;
        cleanJson.remove(QChar('\0'));
        cleanJson = cleanJson.trimmed();
        if (cleanJson.isEmpty()) return;

        // 澶勭悊瀹屽叏娌℃湁 JSON 缁撴瀯鐨勫師濮嬫暟鎹?(Case 2)
        if (!cleanJson.contains('{') && !cleanJson.contains('}')) {
            m_protocolTree->setHeaderLabel(QString(" 鍗忚灞傜骇瑙ｆ瀽 (Frame %1): 鈿狅笍 鏈瘑鍒暟鎹?).arg(frameId));
            m_hexView->setPlainText(QString("[闈炴爣鍑嗗崗璁暟鎹祦]\nRaw: %1").arg(cleanJson));
            return;
        }

        // 鏍稿績杈呭姪鍑芥暟锛氫竾鑳芥埅鏂慨澶嶅櫒 (V3.2 娣卞害纰庤淇)
        auto repairMangledJson = [](QString input) -> QString {
            // A. 鍓嶅悜淇锛氬鏋滃紑澶存畫缂?(Case 3, 4, 5)
            if (!input.startsWith('{')) {
                int firstBrace = input.indexOf('{');
                if (firstBrace > 0) {
                    input = input.mid(firstBrace);
                } else if (input.contains(":")) {
                    // 濡傛灉瀹屽叏娌℃湁澶ф嫭鍙蜂絾鏈夊啋鍙凤紝灏濊瘯琛ラ綈浼牴閮?                    input = "{\"mangled_data\":{" + input;
                }
            }

            // B. 纰庡睉娓呯悊锛氬垏鎺夋渶鍚庝竴涓€楀彿鍚庣殑涓嶅畬鏁撮儴鍒?            // 渚嬪: "key":"val", "truncated_k... -> 鍒囧埌鏈€鍚庝竴涓€楀彿
            int lastComma = -1;
            bool inStr = false; bool esc = false;
            for (int i = 0; i < input.length(); ++i) {
                QChar c = input[i];
                if (esc) { esc = false; continue; }
                if (c == '\\') { esc = true; continue; }
                if (c == '"') { inStr = !inStr; continue; }
                if (!inStr && c == ',') lastComma = i;
            }
            // 濡傛灉鏈€鍚庝竴閮ㄥ垎鏄庢樉娌″啓瀹?(娌℃湁鍐掑彿鎴栨病鏈夐棴鍚堝紩鍙?
            if (lastComma > 0 && input.length() - lastComma < 50) {
                 QString tail = input.mid(lastComma + 1);
                 if (!tail.contains(':') || (tail.count('"') % 2 != 0)) {
                     input = input.left(lastComma);
                 }
            }

            // C. 寮鸿闂悎
            bool inString = false;
            int objDepth = 0; int arrDepth = 0;
            bool hasColon = false; bool lastTokenKey = false;
            for (int i = 0; i < input.length(); ++i) {
                QChar c = input[i];
                if (c == '"' && (i == 0 || input[i-1] != '\\')) {
                    inString = !inString;
                    if (!inString) {
                        hasColon = false;
                        for (int j = i + 1; j < input.length(); ++j) {
                            if (input[j].isSpace()) continue;
                            if (input[j] == ':') { hasColon = true; lastTokenKey = true; }
                            else { lastTokenKey = false; }
                            break;
                        }
                    }
                }
                if (!inString) {
                    if (c == '{') objDepth++;
                    if (c == '}') objDepth--;
                    if (c == '[') arrDepth++;
                    if (c == ']') arrDepth--;
                    if (c == ':') hasColon = true;
                    if (c == ',') { lastTokenKey = false; hasColon = false; }
                }
            }
            if (inString) {
                input += "\"";
                if (!hasColon) input += ":null";
            }
            if (lastTokenKey && hasColon && !inString) input += "null";
            while (arrDepth-- > 0) input += "]";
            while (objDepth-- > 0) input += "}";
            return input;
        };

        bool wasTruncated = false;
        QJsonDocument doc;
        QJsonParseError parseError;

        // 灞傜骇 1: 鍘熷灏濊瘯
        doc = QJsonDocument::fromJson(cleanJson.toUtf8(), &parseError);

        // 灞傜骇 2: 娣卞害纰庤淇
        if (doc.isNull()) {
            wasTruncated = true;
            QString repaired = repairMangledJson(cleanJson);
            doc = QJsonDocument::fromJson(repaired.toUtf8());
            
            // 灞傜骇 3: 鏆村姏瑁佸壀灏濊瘯
            if (doc.isNull()) {
                int lastBrace = cleanJson.lastIndexOf('}');
                if (lastBrace > 10) {
                    doc = QJsonDocument::fromJson(cleanJson.left(lastBrace + 1).toUtf8());
                }
            }
            
            // 灞傜骇 4: 澶撮儴娈嬬己 + 灏鹃儴瑁佸壀缁勫悎
            if (doc.isNull()) {
                int firstBrace = cleanJson.indexOf('{');
                if (firstBrace >= 0) {
                    QString sub = cleanJson.mid(firstBrace);
                    QString subRepaired = repairMangledJson(sub);
                    doc = QJsonDocument::fromJson(subRepaired.toUtf8());
                }
            }
        }

        if (doc.isNull()) {
            m_protocolTree->setHeaderLabel(QString(" 鍗忚灞傜骇瑙ｆ瀽 (Frame %1): 鈿狅笍 鏁版嵁鎹熸瘉").arg(frameId));
            m_hexView->setPlainText(QString("[閿欒] JSON 缁撴瀯鏋佸害鎹熸瘉锛屾棤娉曡嚜鍔ㄤ慨澶峔n鍘熷鏁版嵁棰勮:\n%1").arg(cleanJson.left(1000)));
            return;
        }

        QJsonObject root = doc.object();
        QJsonObject layers = root;
        if (root.contains("layers")) layers = root.value("layers").toObject();

        // 缁熶竴鍒锋柊鏍囬锛氬鏋滃彂鐢熸埅鏂紝绾㈣壊楂樹寒璀﹀憡
        QString summary = extractSummaryFromJson(layers);
        if (wasTruncated) {
            m_protocolTree->setHeaderLabel(QString(" 鍗忚灞傜骇瑙ｆ瀽 (Frame %1): 鈿狅笍 [鏁版嵁涓嶅畬鏁碷 %2").arg(frameId).arg(summary));
            s_smartInfoCache[frameId] = "鈿狅笍 [鎴柇] " + summary;
        } else {
            m_protocolTree->setHeaderLabel(QString(" 鍗忚灞傜骇瑙ｆ瀽 (Frame %1): %2").arg(frameId).arg(summary));
            s_smartInfoCache[frameId] = summary;
        }
        if (s_smartInfoCache.size() > 2000) s_smartInfoCache.erase(s_smartInfoCache.begin());

        m_protocolTree->clear();
        auto renderLevel = [&](auto self, QTreeWidgetItem* prnt, const QJsonObject& o) -> void {
            for (auto it = o.begin(); it != o.end(); ++it) {
                QString key = it.key();
                if (key == "hex" || key == "frame_number") continue;
                QTreeWidgetItem* item = new QTreeWidgetItem(prnt);
                if (it.value().isObject()) {
                    item->setText(0, key);
                    item->setForeground(0, QColor("#005a9e"));
                    self(self, item, it.value().toObject());
                } else if (it.value().isArray()) {
                    QJsonArray arr = it.value().toArray();
                    item->setText(0, QString("%1: %2").arg(key).arg(arr.isEmpty() ? "" : arr.first().toVariant().toString()));
                } else {
                    item->setText(0, QString("%1: %2").arg(key).arg(it.value().toVariant().toString()));
                }
            }
        };
        renderLevel(renderLevel, m_protocolTree->invisibleRootItem(), layers);
        m_protocolTree->expandAll();

        // 浣跨敤鍏ㄨ鐩栧紩鎿庢彁鍙栬浇鑽?        auto [field, hexPayload] = extractPayload(layers);
        if (field == "CONTROL") {
            m_hexView->setPlainText(hexPayload);
        } else if (!hexPayload.isEmpty()) {
            QString omittedInfo;
            QRegularExpression omitRe("\\[Omitted (\\d+) bytes\\]");
            QRegularExpressionMatch omitMatch = omitRe.match(hexPayload);
            if (omitMatch.hasMatch()) omittedInfo = QString("\n\n... [鍓╀綑 %1 瀛楄妭宸茬渷鐣?鈥?涓轰繚闅滀紶杈撶ǔ瀹氭€э紝浠呭睍绀哄墠 680 瀛楄妭杞借嵎]").arg(omitMatch.captured(1));
            
            hexPayload.remove(QRegularExpression("\\[Omitted[^\\]]*\\]"));
            QString clean = hexPayload.replace(":", "").remove(QRegularExpression("[^0-9a-fA-F]"));
            QString formatted;
            for (int i = 0; i < clean.length(); i += 2) {
                formatted += clean.mid(i, 2).toUpper() + " ";
                if (((i / 2) + 1) % 8 == 0) formatted += " ";
                if (((i / 2) + 1) % 16 == 0) formatted += "\n";
            }
            m_hexView->setPlainText(formatted.trimmed() + omittedInfo);
        } else {
            m_hexView->setPlainText("[鏈帰娴嬪埌搴旂敤灞傝浇鑽锋暟鎹甝");
        }

        if (m_expertModel) m_expertModel->updateRow(frameId);
    });

    connect(m_probeClient, &ProbeClient::summaryReceived, this, &RTSPAnalysisPage::onProbeSummaryReceived);
}

void RTSPAnalysisPage::proceedWithPlay(const QString& url)
{
    // 鎭㈠鎸夐挳鐘舵€?    m_playButton->setEnabled(true);
    m_playButton->setText("寮€濮嬪垎鏋?);
    
    // Reset UI
    qDebug() << "[RTSPAnalysisPage] Proceeding with play for:" << url;
    m_signalingTable->setRowCount(0);
    m_sdpTranslationText->clear();
    m_statusLabel->setText(QString("Connecting to: %1").arg(url));

    // Start analysis
    m_analyzer->startAnalysis(url);

    // Auto-linkage
    if (m_probeClient && m_probeClient->isConnected() && m_probeLinkageToggle->isChecked()) {
        m_probeClient->sendStartCapture(url);
    }

    m_videoWidget->play(url);
    m_isAnalyzing = true;
}

void RTSPAnalysisPage::onPauseClicked()
{
    if (!m_isAnalyzing) {
        return;
    }

    m_analyzer->stopAnalysis();
    m_videoWidget->stop();

    // Auto-stop Probe capture if enabled
    if (m_probeClient && m_probeClient->isConnected() && m_probeLinkageToggle && m_probeLinkageToggle->isChecked()) {
        m_probeClient->sendStopCapture();
        if (m_probeLogView) {
            m_probeLogView->append("[AUTO] 鍋滄鎺㈤拡鑱斿姩鎶撳寘");
        }
    }

    m_playButton->setEnabled(true);
    m_isAnalyzing = false;
    m_statusLabel->setText("宸叉殏鍋?);
}

void RTSPAnalysisPage::onSignalingRecordCaptured(const SignalingRecord& record)
{
    addSignalingToTable(record);
    // Debounce heavy UI updates - don't call them on every single signaling record
    // These will be updated by the periodic timer instead
}

void RTSPAnalysisPage::onSdpParsed(const SDPInfo& sdpInfo)
{
    qDebug() << "[RTSPAnalysisPage] onSdpParsed called, translatedDescription length:" << sdpInfo.translatedDescription.length();
    updateSDPTranslation(sdpInfo);
    updateScores();
}

void RTSPAnalysisPage::onRtpStatsUpdated(const RTPStats& stats)
{
    // Merge VLC-style player stats into a copy for display/scoring
    RTPStats enrichedStats = stats;
    if (m_videoWidget && m_videoWidget->getPlayer()) {
        auto playerStats = m_videoWidget->getPlayer()->getStreamStats();
        enrichedStats.demuxedPackets = playerStats.packetsReceived;
        enrichedStats.decodedFrames = playerStats.frameCount;
        enrichedStats.demuxLostPackets = playerStats.packetsLost;
        enrichedStats.corruptPackets = playerStats.packetsDisordered;
    }

    updateQoSDisplay(enrichedStats);
    updateLossLabels(enrichedStats);

    // Save QoS sample for scoring (keep last 100 samples)
    m_qosSamples.append(enrichedStats);
    if (m_qosSamples.size() > 100) {
        m_qosSamples.removeFirst();
    }
    // Scores updated by periodic timer, not here
}

void RTSPAnalysisPage::onGopMetricsUpdated(const nccs::GOPMetrics& metrics)
{
    if (!m_gopHealthLabel) return;
    
    // Only display completed GOP metrics if they exist, otherwise show in-progress metrics
    int displayCount = (metrics.lastGopFrameCount > 0) ? metrics.lastGopFrameCount : metrics.gopFrameCount;
    double displayDuration = (metrics.lastGopDurationMs > 0) ? metrics.lastGopDurationMs : metrics.gopDurationMs;

    // Dynamic color coding based on health score
    QString bgColor = "#F0FFF0"; // Default Green (Excellent)
    QString textColor = "#107C10";
    QString borderColor = "#D0F0D0";
    
    if (metrics.gopStability < 60) {
        bgColor = "#FFF4F4"; // Red (Critical)
        textColor = "#D13438";
        borderColor = "#FFD8D8";
    } else if (metrics.gopStability < 85) {
        bgColor = "#FFF9E6"; // Orange/Yellow (Warning)
        textColor = "#D97706";
        borderColor = "#FFECC0";
    }

    m_gopHealthLabel->setStyleSheet(QString(
        "font-size: 12px; font-weight: bold; padding: 4px 8px; border-radius: 4px; "
        "background: %1; color: %2; border: 1px solid %3;"
    ).arg(bgColor, textColor, borderColor));

    m_gopHealthLabel->setText(
        QString("GOP 鍋ュ悍搴? %1% | 甯ф暟: %2 | 鏃堕暱: %3ms")
        .arg(QString::number(metrics.gopStability, 'f', 1))
        .arg(displayCount)
        .arg(QString::number(displayDuration, 'f', 0))
    );
}

void RTSPAnalysisPage::onMetadataReady(int channelId, const nccs::StreamMetadata& metadata)
{
    if (!m_metadataLabel) return;
    
    QString info = QString("<b>%1</b> | %2x%3 | Profile: %4 | Level: %5 | %6 | %7 FPS")
        .arg(metadata.codec)
        .arg(metadata.width)
        .arg(metadata.height)
        .arg(metadata.profile)
        .arg(metadata.level > 0 ? QString::number(metadata.level / 10.0, 'f', 1) : "Unknown")
        .arg(metadata.pixelFormat)
        .arg(metadata.fps, 0, 'f', 1);
    
    m_metadataLabel->setText("娴佹牸寮忚鎯? " + info);
}

void RTSPAnalysisPage::updateLossLabels(const RTPStats& stats)
{
    if (!m_lossDetailsLabel) return;

    double netLossRate = (stats.totalPackets > 0) ? (stats.lostPackets * 100.0 / stats.totalPackets) : 0.0;
    double appLossRate = (stats.appTotalFramesExpected > 0) ? (stats.appLostFrames * 100.0 / stats.appTotalFramesExpected) : 0.0;

    QString info = QString("<b>缃戠粶涓㈠寘 (RTP)</b>: %1% (%2/%3) | <b>閫昏緫涓㈠抚 (App)</b>: %4% (%5/%6)")
        .arg(netLossRate, 0, 'f', 2)
        .arg(stats.lostPackets)
        .arg(stats.totalPackets)
        .arg(appLossRate, 0, 'f', 2)
        .arg(stats.appLostFrames)
        .arg(stats.appTotalFramesExpected);
    
    m_lossDetailsLabel->setText("浼犺緭璐ㄩ噺: " + info);

    // Color based on severity
    if (netLossRate > 5.0 || appLossRate > 10.0) {
        m_lossDetailsLabel->setStyleSheet("font-size: 12px; color: #D13438; background: #FFF4F4; padding: 6px; border-radius: 4px; border: 1px solid #FFD8D8; margin: 4px 0;");
    } else {
        m_lossDetailsLabel->setStyleSheet("font-size: 12px; color: #107C10; background: #F3FAF3; padding: 6px; border-radius: 4px; border: 1px solid #DFEFEF; margin: 4px 0;");
    }
}

void RTSPAnalysisPage::onConnectionStatusChanged(const QString& status)
{
    m_statusLabel->setText(status);
}

void RTSPAnalysisPage::onErrorOccurred(const QString& error)
{
    m_statusLabel->setText(QString("閿欒: %1").arg(error));
    ModernMessageDialog::showError(this, "鍒嗘瀽閿欒", error);
}

void RTSPAnalysisPage::addSignalingToTable(const SignalingRecord& record)
{
    int row = m_signalingTable->rowCount();
    m_signalingTable->insertRow(row);
    qDebug() << "[RTSPAnalysisPage] addSignalingToTable row" << row << "method:" << record.method << "table rows now:" << m_signalingTable->rowCount();

    // Timestamp
    auto* timestampItem = new QTableWidgetItem(QString::number(record.timestampMs));
    timestampItem->setTextAlignment(Qt::AlignCenter);
    m_signalingTable->setItem(row, 0, timestampItem);

    // Direction
    auto* directionItem = new QTableWidgetItem(record.direction);
    directionItem->setTextAlignment(Qt::AlignCenter);
    // Store color hint in UserRole; delegate/palette handles selection override
    if (record.direction == "C->S") {
        directionItem->setData(Qt::UserRole, QColor("#0F6CBD"));
    } else {
        directionItem->setData(Qt::UserRole, QColor("#107C10"));
    }
    m_signalingTable->setItem(row, 1, directionItem);

    // Method/Status 鈥?for responses (method empty), show "statusCode statusText"
    QString methodDisplay = record.method;
    if (methodDisplay.isEmpty() && record.statusCode > 0) {
        methodDisplay = QString("%1 %2").arg(QString::number(record.statusCode), record.statusText.isEmpty() ? record.method : record.statusText);
    }
    auto* methodItem = new QTableWidgetItem(methodDisplay);
    methodItem->setTextAlignment(Qt::AlignCenter);
    if (record.statusCode == 0) {
        QFont font = methodItem->font();
        font.setBold(true);
        methodItem->setFont(font);
    }
    m_signalingTable->setItem(row, 2, methodItem);

    // Status Code
    auto* statusCodeItem = new QTableWidgetItem(record.statusCode == 0 ? "-" : QString::number(record.statusCode));
    statusCodeItem->setTextAlignment(Qt::AlignCenter);
    if (record.statusCode >= 200 && record.statusCode < 300) {
        statusCodeItem->setData(Qt::UserRole, QColor("#107C10"));
    } else if (record.statusCode >= 400) {
        statusCodeItem->setData(Qt::UserRole, QColor("#D13438"));
    }
    m_signalingTable->setItem(row, 3, statusCodeItem);

    // Latency
    auto* latencyItem = new QTableWidgetItem(QString::number(record.latencyMs));
    latencyItem->setTextAlignment(Qt::AlignCenter);
    m_signalingTable->setItem(row, 4, latencyItem);

    // Headers - 鏀硅繘鏄剧ず鏍煎紡
    QString headersStr;
    for (auto it = record.headers.begin(); it != record.headers.end(); ++it) {
        if (!headersStr.isEmpty()) headersStr += " | ";
        headersStr += it.key() + "=" + it.value();
    }
    auto* headersItem = new QTableWidgetItem(headersStr);
    headersItem->setToolTip(headersStr);  // 瀹屾暣淇℃伅鍦╰ooltip涓?    m_signalingTable->setItem(row, 5, headersItem);

    // 鑷姩婊氬姩鍒版渶鏂拌
    m_signalingTable->scrollToItem(m_signalingTable->item(row, 0), QAbstractItemView::EnsureVisible);
    m_signalingTable->update();
    m_signalingTable->viewport()->update();
}

void RTSPAnalysisPage::updateSDPTranslation(const SDPInfo& sdpInfo)
{
    SDPTranslator translator;
    QString translation = translator.translate(sdpInfo);

    // 濡傛灉鏈夊師濮嬭鏁版嵁锛屼篃闄勫姞涓婂幓
    if (!sdpInfo.rawLines.isEmpty()) {
        translation += "\n\n=== 鍘熷SDP鏁版嵁 ===\n";
        translation += sdpInfo.rawLines.join("\n");
    }

    m_sdpTranslationText->setText(translation);
    qDebug() << "[RTSPAnalysisPage] SDP text set, length:" << translation.length() << "widget visible:" << m_sdpTranslationText->isVisible() << "size:" << m_sdpTranslationText->size();
    m_sdpTranslationText->update();
}

void RTSPAnalysisPage::updateQoSDisplay(const RTPStats& stats)
{
    // 鑾峰彇鐩稿鏃堕棿锛堢锛?    static qint64 startTime = QDateTime::currentMSecsSinceEpoch();
    double currentTime = (QDateTime::currentMSecsSinceEpoch() - startTime) / 1000.0;
    
    // 鏇存柊鐘舵€佹爮绠€瑕佹樉绀?- VLC style: 宸茶В澶嶇敤/宸茶В鐮?涓㈠け
    const quint64 estimatedTotalRtp = stats.totalPackets * 20;
    double lossRate = estimatedTotalRtp > 0 ? (stats.lostPackets * 100.0 / estimatedTotalRtp) : 0.0;
    QString qosStatus;

    // Query player for VLC-style stats (demuxed/decoded/lost at FFmpeg level)
    if (m_videoWidget && m_videoWidget->getPlayer()) {
        auto playerStats = m_videoWidget->getPlayer()->getStreamStats();
        double demuxLossRate = playerStats.packetsReceived > 0
            ? (playerStats.packetsLost * 100.0 / playerStats.packetsReceived) : 0.0;
        double decodeRate = playerStats.packetsReceived > 0
            ? (playerStats.frameCount * 100.0 / playerStats.packetsReceived) : 0.0;
        qosStatus = QString("宸茶В澶嶇敤: %1 | 宸茶В鐮? %2 | 涓㈠け: %3 (%4%) | 鎶栧姩: %5ms")
            .arg(playerStats.packetsReceived)
            .arg(playerStats.frameCount)
            .arg(playerStats.packetsLost)
            .arg(QString::number(demuxLossRate, 'f', 2))
            .arg(QString::number(stats.jitterMs, 'f', 1));
    } else {
        qosStatus = QString("搴旂敤灞備涪鍖? %1% | 鎶栧姩: %2ms | 甯ф暟: %3")
            .arg(QString::number(lossRate, 'f', 2))
            .arg(QString::number(stats.jitterMs, 'f', 1))
            .arg(stats.totalPackets);
    }
    m_statusLabel->setText(qosStatus);
    
    // 1. 鏇存柊涓㈠寘鐜囧浘琛?    if (m_lossGraph && m_lossChart) {
        m_lossGraph->addData(currentTime, lossRate);
        m_lossChart->xAxis->setRange(currentTime, 60, Qt::AlignRight);
        m_lossChart->yAxis->rescale();
        if (m_lossChart->yAxis->range().upper < 5) m_lossChart->yAxis->setRangeUpper(5);
        m_lossChart->replot();
    }
    
    // 2. 鏇存柊姣旂壒鐜囧浘琛?    if (m_bitrateGraph && m_bitrateChart) {
        m_bitrateGraph->addData(currentTime, stats.bitrateKbps);
        m_bitrateChart->xAxis->setRange(currentTime, 60, Qt::AlignRight);
        m_bitrateChart->yAxis->rescale();
        if (m_bitrateChart->yAxis->range().upper < 1000) m_bitrateChart->yAxis->setRangeUpper(2000);
        m_bitrateChart->replot();
    }
    
    // 3. 鏇存柊鎶栧姩鍥捐〃
    if (m_jitterGraph && m_jitterChart) {
        m_jitterGraph->addData(currentTime, stats.jitterMs);
        m_jitterChart->xAxis->setRange(currentTime, 60, Qt::AlignRight);
        m_jitterChart->yAxis->rescale();
        if (m_jitterChart->yAxis->range().upper < 10) m_jitterChart->yAxis->setRangeUpper(20);
        m_jitterChart->replot();
    }
}

void RTSPAnalysisPage::updateSequenceDiagram()
{
    if (!m_nativeFlowWidget || !m_analyzer) return;

    QVector<SignalingRecord> records = m_analyzer->getSignalingRecords();
    m_nativeFlowWidget->setRecords(records);
}

QString RTSPAnalysisPage::generateMermaidScript(const QVector<SignalingRecord>& records)
{
    QString script = "sequenceDiagram\n";
    script += "    participant Client\n";
    script += "    participant Server\n";
    
    for (const auto& rec : records) {
        QString label = rec.method;
        if (rec.statusCode > 0) {
            label = QString("%1 %2").arg(QString::number(rec.statusCode), rec.statusText.isEmpty() ? rec.method : rec.statusText);
        }
        
        if (rec.direction == "C->S") {
            script += QString("    Client->>Server: %1\n").arg(label);
        } else {
            script += QString("    Server-->>Client: %1\n").arg(label);
        }
    }
    
    if (records.isEmpty()) {
        script += "    Note over Client,Server: 绛夊緟鎹曡幏淇′护...\n";
    }
    
    return script;
}

void RTSPAnalysisPage::onExportJson()
{
    try {
        if (!m_isAnalyzing) {
            ModernMessageDialog::showWarning(this, "瀵煎嚭JSON", "璇峰厛寮€濮嬪垎鏋愬悗鍐嶅鍑烘姤鍛?);
            return;
        }
        
        // Get file path from user
        QString filePath = QFileDialog::getSaveFileName(
            this,
            "瀵煎嚭JSON鍒嗘瀽鎶ュ憡",
            QString("rtsp_analysis_%1.json").arg(QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss")),
            "JSON鏂囦欢 (*.json)"
        );
        
        if (filePath.isEmpty()) {
            return; // User cancelled
        }
        
        // Get real data from analyzer
        QString targetUrl = m_urlInput->text().trimmed();
        QVector<SignalingRecord> signalingRecords = m_analyzer->getSignalingRecords();
        SDPInfo sdpInfo = m_analyzer->getSDPInfo();
        RTPStats currentStats = m_analyzer->getRTPStats();
        QVector<RTPStats> qosSamples = m_qosSamples;
        QVector<Anomaly> anomalies = m_analyzer->getAnomalies();
        
        // Use scorer to get actual scores
        ComplianceScore complianceScore;
        if (m_complianceScorer) {
            complianceScore = m_complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies);
        }
        
        TransportHealthScore transportScore;
        if (m_transportScorer) {
            transportScore = m_transportScorer->calculateScore(m_qosSamples);
        }
        
        CodecScore codecScore;
        if (m_codecScorer) {
            codecScore = m_codecScorer->calculateScore(m_gopHistory, m_analyzer->getGopMetrics());
        }
        
        // Export to JSON
        ReportExporterJson exporter;
        QString jsonContent = exporter.exportReport(
            targetUrl,
            signalingRecords,
            sdpInfo,
            qosSamples,
            anomalies,
            complianceScore,
            transportScore,
            codecScore
        );
        
        if (jsonContent.isEmpty()) {
            ModernMessageDialog::showError(this, "瀵煎嚭澶辫触", "鐢熸垚JSON鍐呭澶辫触");
            return;
        }
        
        // Save to file
        if (exporter.saveToFile(filePath, jsonContent)) {
            ModernMessageDialog::showInfo(this, "瀵煎嚭鎴愬姛", 
                QString("JSON鍒嗘瀽鎶ュ憡宸叉垚鍔熷鍑哄埌:\n%1\n\n鏂囦欢澶у皬: %2 瀛楄妭")
                .arg(filePath, QString::number(jsonContent.length())));
        } else {
            ModernMessageDialog::showError(this, "瀵煎嚭澶辫触", 
                QString("瀵煎嚭JSON鎶ュ憡鏃跺彂鐢熼敊璇?\n%1").arg(exporter.getLastError()));
        }
    } catch (const std::exception& e) {
        ModernMessageDialog::showError(this, "瀵煎嚭寮傚父", 
            QString("瀵煎嚭杩囩▼涓彂鐢熷紓甯?\n%1").arg(e.what()));
    } catch (...) {
        ModernMessageDialog::showError(this, "瀵煎嚭寮傚父", "瀵煎嚭杩囩▼涓彂鐢熸湭鐭ュ紓甯?);
    }
}

void RTSPAnalysisPage::onExportMarkdown()
{
    try {
        if (!m_isAnalyzing) {
            ModernMessageDialog::showWarning(this, "瀵煎嚭Markdown", "璇峰厛寮€濮嬪垎鏋愬悗鍐嶅鍑烘姤鍛?);
            return;
        }
        
        // Get file path from user
        QString filePath = QFileDialog::getSaveFileName(
            this,
            "瀵煎嚭Markdown鍒嗘瀽鎶ュ憡",
            QString("rtsp_analysis_%1.md").arg(QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss")),
            "Markdown鏂囦欢 (*.md)"
        );
        
        if (filePath.isEmpty()) {
            return; // User cancelled
        }
        
        // Get real data from analyzer
        QString targetUrl = m_urlInput->text().trimmed();
        QVector<SignalingRecord> signalingRecords = m_analyzer->getSignalingRecords();
        SDPInfo sdpInfo = m_analyzer->getSDPInfo();
        RTPStats currentStats = m_analyzer->getRTPStats();
        QVector<RTPStats> qosSamples = m_qosSamples;
        QVector<Anomaly> anomalies = m_analyzer->getAnomalies();
        QVector<NALUInfo> naluRecords = m_analyzer->getNaluRecords();
        
        // Use scorer to get actual scores
        ComplianceScore complianceScore;
        if (m_complianceScorer) {
            complianceScore = m_complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies);
        }
        
        TransportHealthScore transportScore;
        if (m_transportScorer) {
            transportScore = m_transportScorer->calculateScore(m_qosSamples);
        }
        
        CodecScore codecScore;
        if (m_codecScorer) {
            codecScore = m_codecScorer->calculateScore(m_gopHistory, m_analyzer->getGopMetrics());
        }
        
        // Export to MD
        ReportExporterMd exporter;
        QString mdContent = exporter.exportReport(
            targetUrl,
            signalingRecords,
            sdpInfo,
            qosSamples,
            anomalies,
            complianceScore,
            transportScore,
            naluRecords,
            codecScore
        );
        
        if (mdContent.isEmpty()) {
            ModernMessageDialog::showError(this, "瀵煎嚭澶辫触", "鐢熸垚Markdown鍐呭澶辫触");
            return;
        }
        
        // Save to file
        if (exporter.saveToFile(filePath, mdContent)) {
            ModernMessageDialog::showInfo(this, "瀵煎嚭鎴愬姛", 
                QString("Markdown鍒嗘瀽鎶ュ憡宸叉垚鍔熷鍑哄埌:\n%1\n\n鏂囦欢澶у皬: %2 瀛楄妭")
                .arg(filePath, QString::number(mdContent.length())));
        } else {
            ModernMessageDialog::showError(this, "瀵煎嚭澶辫触", 
                QString("瀵煎嚭Markdown鎶ュ憡鏃跺彂鐢熼敊璇?\n%1").arg(exporter.getLastError()));
        }
    } catch (const std::exception& e) {
        ModernMessageDialog::showError(this, "瀵煎嚭寮傚父", 
            QString("瀵煎嚭杩囩▼涓彂鐢熷紓甯?\n%1").arg(e.what()));
    } catch (...) {
        ModernMessageDialog::showError(this, "瀵煎嚭寮傚父", "瀵煎嚭杩囩▼涓彂鐢熸湭鐭ュ紓甯?);
    }
}

void RTSPAnalysisPage::setupUi()
{
    qDebug() << "[RTSPAnalysisPage] Setting up UI";
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(16);

    setupControlBar();
    setupEnvironmentPanel();
    mainLayout->addWidget(m_controlPanel);
    qDebug() << "[RTSPAnalysisPage] Control panel added to layout";

    // Main splitter: video (left) + analysis (right)
    m_mainSplitter = new QSplitter(Qt::Horizontal, this);
    qDebug() << "[RTSPAnalysisPage] Main splitter created";

    setupVideoArea();
    setupAnalysisArea();

    // Ensure the splitter handles are interactive and visible
    m_mainSplitter->setHandleWidth(6); // Thicker handle for easier dragging
    m_mainSplitter->setChildrenCollapsible(true);
    
    // Set a smaller minimum width to allow more resizing freedom
    if (m_analysisTabs) {
        m_analysisTabs->setMinimumWidth(200); 
    }
    if (m_videoContainer) {
        m_videoContainer->setMinimumWidth(200);
    }

    m_mainSplitter->addWidget(m_videoContainer);
    m_mainSplitter->addWidget(m_analysisTabs);
    
    // Initial stretch factors
    m_mainSplitter->setStretchFactor(0, 1);
    m_mainSplitter->setStretchFactor(1, 1);

    // Set an initial visible size split (video:analysis).
    m_mainSplitter->setSizes({ 900, 700 });

    qDebug() << "[RTSPAnalysisPage] Video container and analysis tabs added to splitter";
    qDebug() << "[RTSPAnalysisPage] Analysis tabs count:" << m_analysisTabs->count();

    mainLayout->addWidget(m_mainSplitter, 1);
    mainLayout->addWidget(m_envPanel);
    qDebug() << "[RTSPAnalysisPage] Main splitter added to layout";
    qDebug() << "[RTSPAnalysisPage] UI setup complete";
}

void RTSPAnalysisPage::setupVideoArea()
{
    m_videoContainer = new QGroupBox("瑙嗛鎾斁", this);
    auto* videoLayout = new QVBoxLayout(m_videoContainer);
    videoLayout->setContentsMargins(16, 16, 16, 16);
    videoLayout->setSpacing(0);
    
    // Create a black background container for video
    auto* videoFrame = new QFrame(m_videoContainer);
    videoFrame->setStyleSheet("background-color: #000000; border: none;");
    auto* frameLayout = new QVBoxLayout(videoFrame);
    frameLayout->setContentsMargins(0, 0, 0, 0);
    
    // Create single video widget for analysis
    m_videoWidget = new VideoRenderWidget(this, 0);
    m_videoWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    frameLayout->addWidget(m_videoWidget);
    
    videoLayout->addWidget(videoFrame, 1);
}

void RTSPAnalysisPage::setupAnalysisArea()
{
    qDebug() << "[RTSPAnalysisPage] Setting up analysis area";

    m_analysisTabs = new QTabWidget(this);
    qDebug() << "[RTSPAnalysisPage] Created QTabWidget:" << m_analysisTabs;
    connect(m_analysisTabs, &QTabWidget::currentChanged, this, &RTSPAnalysisPage::onNaluTabChanged);

    setupSequenceDiagramArea();
    qDebug() << "[RTSPAnalysisPage] Sequence diagram widget:" << m_sequenceDiagramWidget;

    setupSignalingView();
    qDebug() << "[RTSPAnalysisPage] Signaling view widget:" << m_signalingViewWidget;

    setupSDPTranslationView();
    qDebug() << "[RTSPAnalysisPage] SDP translation widget:" << m_sdpTranslationWidget;

    setupQoSCharts();
    qDebug() << "[RTSPAnalysisPage] QoS charts widget:" << m_qosChartsWidget;

    setupScoreDashboard();
    qDebug() << "[RTSPAnalysisPage] Score dashboard widget:" << m_scoreDashboardWidget;

    setupNaluTimelineArea();
    qDebug() << "[RTSPAnalysisPage] NALU timeline widget:" << m_naluTimelineWidget;

    setupDeepDiagnosisArea();
    qDebug() << "[RTSPAnalysisPage] Deep diagnosis widget:" << m_deepDiagnosisWidget;

    setupProbeManagementArea();
    qDebug() << "[RTSPAnalysisPage] Probe management widget:" << m_probeManagementWidget;

    m_analysisTabs->addTab(m_sequenceDiagramWidget, "搴忓垪鍥?);
    m_analysisTabs->addTab(m_signalingViewWidget, "淇′护璁板綍");
    m_analysisTabs->addTab(m_sdpTranslationWidget, "SDP缈昏瘧");
    m_analysisTabs->addTab(m_naluTimelineWidget, "NALU 娉抽亾鍥?);
    m_analysisTabs->addTab(m_deepDiagnosisWidget, "娣卞害璇婃柇");
    m_analysisTabs->addTab(m_probeManagementWidget, "鎺㈤拡鑱斿姩");
    m_analysisTabs->addTab(m_qosChartsWidget, "QoS鍥捐〃");
    m_analysisTabs->addTab(m_scoreDashboardWidget, "璇勪及浠〃鐩?);

    // Force table refresh when deep diagnosis tab becomes visible
    connect(m_analysisTabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (!m_analysisTabs) return;
        if (m_analysisTabs->tabText(index) != "娣卞害璇婃柇") return;
        if (!m_packetTableView || !m_expertModel) return;
        m_expertModel->forceRefresh();
        m_packetTableView->reset();
        m_packetTableView->viewport()->update();
    });

    qDebug() << "[RTSPAnalysisPage] Added all tabs, tab count:" << m_analysisTabs->count();
}

void RTSPAnalysisPage::setupSequenceDiagramArea()
{
    qDebug() << "[RTSPAnalysisPage] Setting up sequence diagram area (NativeFlowWidget)";
    m_sequenceDiagramWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_sequenceDiagramWidget);
    layout->setContentsMargins(0, 0, 0, 0);

    m_nativeFlowWidget = new NativeFlowWidget(m_sequenceDiagramWidget);
    layout->addWidget(m_nativeFlowWidget);

    qDebug() << "[RTSPAnalysisPage] Sequence diagram area setup complete";
}

void RTSPAnalysisPage::setupSignalingView()
{
    qDebug() << "[RTSPAnalysisPage] Setting up signaling view";
    m_signalingViewWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_signalingViewWidget);
    layout->setContentsMargins(10, 10, 10, 10);

    // Create table widget for signaling records
    m_signalingTable = new QTableWidget(m_signalingViewWidget);
    qDebug() << "[RTSPAnalysisPage] Created signaling table:" << m_signalingTable;
    
    // Set up columns
    m_signalingTable->setColumnCount(6);
    QStringList headers;
    headers << "鏃堕棿鎴?ms)" << "鏂瑰悜" << "鏂规硶/鐘舵€? << "鐘舵€佺爜" << "寤惰繜(ms)" << "澶撮儴淇℃伅";
    m_signalingTable->setHorizontalHeaderLabels(headers);
    
    // Configure table appearance
    m_signalingTable->setAlternatingRowColors(true);
    m_signalingTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_signalingTable->setSelectionMode(QAbstractItemView::ExtendedSelection);  // Allow multi-select with Ctrl/Shift
    m_signalingTable->horizontalHeader()->setStretchLastSection(true);
    m_signalingTable->verticalHeader()->setVisible(false);
    
    // Set column widths
    m_signalingTable->setColumnWidth(0, 80);   // Timestamp
    m_signalingTable->setColumnWidth(1, 60);   // Direction
    m_signalingTable->setColumnWidth(2, 100);  // Method/Status
    m_signalingTable->setColumnWidth(3, 70);   // Status Code
    m_signalingTable->setColumnWidth(4, 70);   // Latency
    m_signalingTable->setColumnWidth(5, 400);  // Headers - 澧炲姞鍥哄畾瀹藉害
    m_signalingTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Interactive);  // Headers鍒楀彲璋冩暣
    
    // Style the table
    m_signalingTable->setStyleSheet(
        "QTableWidget { background-color: #FFFFFF; border: 1px solid #E5E5E5; gridline-color: #F0F0F0; }"
        "QTableWidget::item { padding: 8px; }"
        "QTableWidget::item:selected { background-color: #0078D4; color: white; }"
        "QTableWidget::item:selected:alternate { background-color: #0078D4; color: white; }"
        "QHeaderView::section { background-color: #F8F9FA; color: #333333; padding: 8px; border: none; border-bottom: 2px solid #E5E5E5; font-weight: 600; }"
        "QTableWidget::item:alternate { background-color: #FAFBFC; }"
    );

    // Selection highlight via QPalette (more reliable than stylesheet)
    QPalette sigPal = m_signalingTable->palette();
    sigPal.setColor(QPalette::Highlight, QColor("#0078D4"));
    sigPal.setColor(QPalette::HighlightedText, QColor("white"));
    m_signalingTable->setPalette(sigPal);

    // Custom delegate: unselected items use UserRole color hint, selected items use palette
    m_signalingTable->setItemDelegate(new ColorHintDelegate(this));
    
    layout->addWidget(m_signalingTable);

    // Install event filter for Ctrl+C copy and Ctrl+A select-all
    m_signalingTable->installEventFilter(this);
}

void RTSPAnalysisPage::setupSDPTranslationView()
{
    qDebug() << "[RTSPAnalysisPage] Setting up SDP translation view";
    m_sdpTranslationWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_sdpTranslationWidget);
    layout->setContentsMargins(10, 10, 10, 10);

    // Create text edit for SDP translation
    m_sdpTranslationText = new QTextEdit(m_sdpTranslationWidget);
    qDebug() << "[RTSPAnalysisPage] Created SDP translation text edit:" << m_sdpTranslationText;
    m_sdpTranslationText->setReadOnly(true);
    m_sdpTranslationText->setLineWrapMode(QTextEdit::WidgetWidth);
    m_sdpTranslationText->setFont(QFont("Consolas", 10));
    
    // Style the text edit (light theme)
    m_sdpTranslationText->setStyleSheet(
        "QTextEdit { "
        "background-color: #FFFFFF; "
        "color: #1A1A1A; "
        "border: 1px solid #E5E5E5; "
        "border-radius: 6px; "
        "padding: 8px; "
        "selection-background-color: #CFE8FF; "
        "}"
    );
    
    layout->addWidget(m_sdpTranslationText);
}

void RTSPAnalysisPage::setupQoSCharts()
{
    m_qosChartsWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_qosChartsWidget);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(15);
    
    auto createChart = [this](const QString& title, const QString& yAxisLabel, QColor color) {
        auto* container = new QGroupBox(title, this);
        auto* vLayout = new QVBoxLayout(container);
        auto* chart = new QCustomPlot(container);
        vLayout->addWidget(chart);
        
        chart->setBackground(QBrush(Qt::white));
        chart->xAxis->setLabel("鏃堕棿 (s)");
        chart->yAxis->setLabel(yAxisLabel);
        
        auto* graph = chart->addGraph();
        graph->setPen(QPen(color, 2));
        graph->setBrush(QBrush(color.lighter(150)));
        
        chart->xAxis->setRange(0, 60); // 榛樿鏄剧ず60绉?        chart->yAxis->setRange(0, 10); // 鍒濆Y杞磋寖鍥?        
        chart->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
        
        return std::make_pair(chart, graph);
    };
    
    auto lossResult = createChart("搴旂敤灞備涪鍖呯巼 (%)", "涓㈠寘鐜?, QColor(220, 53, 69));
    m_lossChart = lossResult.first;
    m_lossGraph = lossResult.second;
    layout->addWidget(m_lossChart->parentWidget());
    
    auto bitrateResult = createChart("鐮佺巼娉㈠姩 (kbps)", "姣旂壒鐜?, QColor(13, 110, 253));
    m_bitrateChart = bitrateResult.first;
    m_bitrateGraph = bitrateResult.second;
    layout->addWidget(m_bitrateChart->parentWidget());
    
    auto jitterResult = createChart("鎶栧姩鍒嗘瀽 (ms)", "鎶栧姩", QColor(255, 193, 7));
    m_jitterChart = jitterResult.first;
    m_jitterGraph = jitterResult.second;
    layout->addWidget(m_jitterChart->parentWidget());
}

void RTSPAnalysisPage::setupScoreDashboard()
{
    m_scoreDashboardWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_scoreDashboardWidget);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(15);
    
    // Overall score section
    auto* overallGroup = new QGroupBox("缁煎悎璇勫垎", m_scoreDashboardWidget);
    auto* overallLayout = new QHBoxLayout(overallGroup);
    
    m_overallScoreLabel = new QLabel("0.0", overallGroup);
    m_overallScoreLabel->setAlignment(Qt::AlignCenter);
    m_overallScoreLabel->setStyleSheet(
        "font-size: 48px; font-weight: bold; color: #0078D4; background: #F0F8FF; "
        "border-radius: 10px; padding: 20px; min-width: 120px;"
    );
    
    m_scoreCategoryLabel = new QLabel("绛夊緟鍒嗘瀽...", overallGroup);
    m_scoreCategoryLabel->setAlignment(Qt::AlignCenter);
    m_scoreCategoryLabel->setStyleSheet("font-size: 16px; color: #666666; padding: 10px;");
    m_scoreCategoryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    
    overallLayout->addWidget(m_overallScoreLabel);
    overallLayout->addWidget(m_scoreCategoryLabel, 1);
    layout->addWidget(overallGroup);

    // Dual panel: Transport + Codec
    auto* dualRow = new QHBoxLayout();

    auto* transportGroup = new QGroupBox("浼犺緭鍋ュ悍搴﹁瘎鍒?, m_scoreDashboardWidget);
    auto* transportLayout = new QVBoxLayout(transportGroup);

    m_transportScoreLabel = new QLabel("骞虫粦搴? 0 | 涓㈠寘鐜? 0% | 鎶栧姩: 0ms | RTT: 0ms", transportGroup);
    m_transportScoreLabel->setStyleSheet("font-size: 13px; color: #333333; padding: 5px;");
    m_transportScoreLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    transportLayout->addWidget(m_transportScoreLabel);

    m_transportConfidenceLabel = new QLabel("缃俊搴? Level C", transportGroup);
    m_transportConfidenceLabel->setStyleSheet("font-size: 12px; color: #666666; padding: 5px;");
    m_transportConfidenceLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    transportLayout->addWidget(m_transportConfidenceLabel);

    dualRow->addWidget(transportGroup, 1);

    auto* codecGroup = new QGroupBox("鐮佹祦鍋ュ悍搴﹁瘎鍒?, m_scoreDashboardWidget);
    auto* codecLayout = new QVBoxLayout(codecGroup);
    codecLayout->setSpacing(4);

    // 绗竴琛岋細涓昏璇勫垎椤?    auto* codecRow1 = new QLabel("GOP绋冲畾: -- | I/P姣斾緥: --", codecGroup);
    codecRow1->setStyleSheet("font-size: 13px; color: #333333; padding: 2px; font-weight: 500;");
    codecRow1->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_codecScoreLabel = codecRow1; // Keep reference for update
    codecLayout->addWidget(codecRow1);

    // 绗簩琛岋細娆¤璇勫垎椤?    m_codecScoreLabel2 = new QLabel("NALU鍚堣: -- | 鏃跺簭: --", codecGroup);
    m_codecScoreLabel2->setStyleSheet("font-size: 13px; color: #333333; padding: 2px; font-weight: 500;");
    m_codecScoreLabel2->setTextInteractionFlags(Qt::TextSelectableByMouse);
    codecLayout->addWidget(m_codecScoreLabel2);
    
    m_codecDetailsLabel = new QLabel("绛夊緟鐮佹祦鏁版嵁...", codecGroup);
    m_codecDetailsLabel->setStyleSheet("font-size: 12px; color: #666666; padding: 5px;");
    m_codecDetailsLabel->setWordWrap(true);
    m_codecDetailsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    codecLayout->addWidget(m_codecDetailsLabel);

    dualRow->addWidget(codecGroup, 1);
    layout->addLayout(dualRow);
    
    // Compliance score section
    auto* complianceGroup = new QGroupBox("鍗忚鍚堣鎬ц瘎鍒?, m_scoreDashboardWidget);
    auto* complianceLayout = new QVBoxLayout(complianceGroup);
    
    m_complianceScoreLabel = new QLabel("RFC鍚堣: 0 | SDP鏍囧噯: 0 | RTP鍚堣: 0 | 鏃跺簭姝ｇ‘鎬? 0 | 閿欒澶勭悊: 0", complianceGroup);
    m_complianceScoreLabel->setStyleSheet("font-size: 13px; color: #333333; padding: 5px;");
    m_complianceScoreLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    complianceLayout->addWidget(m_complianceScoreLabel);
    
    m_complianceDeductionLabel = new QLabel("鎵ｅ垎鏄庣粏: 鏆傛棤鏁版嵁", complianceGroup);
    m_complianceDeductionLabel->setStyleSheet("font-size: 12px; color: #666666; padding: 5px;");
    m_complianceDeductionLabel->setWordWrap(true);
    m_complianceDeductionLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    complianceLayout->addWidget(m_complianceDeductionLabel);
    
    layout->addWidget(complianceGroup);
    
    // Scoring criteria section (scrollable)
    auto* criteriaGroup = new QGroupBox("璇勫垎鏍囧噯璇存槑", m_scoreDashboardWidget);
    auto* criteriaLayout = new QVBoxLayout(criteriaGroup);
    
    auto* scrollArea = new QScrollArea(criteriaGroup);
    scrollArea->setWidgetResizable(true);
    scrollArea->setMaximumHeight(300);
    scrollArea->setStyleSheet(
        "QScrollArea { border: 1px solid #E5E5E5; border-radius: 6px; background-color: #FFFFFF; }"
        "QScrollBar:vertical { width: 10px; background-color: #F0F0F0; }"
        "QScrollBar::handle:vertical { background-color: #C0C0C0; border-radius: 5px; }"
    );
    
    auto* criteriaContent = new QWidget(scrollArea);
    auto* criteriaContentLayout = new QVBoxLayout(criteriaContent);
    criteriaContentLayout->setContentsMargins(10, 10, 10, 10);
    criteriaContentLayout->setSpacing(10);
    
    // Compliance criteria
    auto* complianceCriteria = new QLabel(
        "<b>鍗忚鍚堣鎬ц瘎鍒嗘爣鍑嗭細</b><br><br>"
        "<b>1. RFC 2326 鍚堣鎬?(鏉冮噸 30%)</b><br>"
        "- 鍖呭惈蹇呴渶鏂规硶锛歄PTIONS (+10鍒?, DESCRIBE (+15鍒?, SETUP (+20鍒?, PLAY (+15鍒?, TEARDOWN (+5鍒?<br>"
        "- 鍖呭惈 Session 澶?(+20鍒?<br>"
        "- 鍖呭惈 CSeq 澶?(+25鍒?<br>"
        "- 鐘舵€佺爜鏈夋晥 (1xx-5xx) (+20鍒?<br><br>"
        "<b>2. SDP 鏍囧噯鍚堣鎬?(鏉冮噸 20%)</b><br>"
        "- 鍖呭惈鐗堟湰瀛楁 v= (+20鍒?<br>"
        "- 鍖呭惈婧愬瓧娈?o= (+15鍒?<br>"
        "- 鍖呭惈浼氳瘽鍚?s= (+10鍒?<br>"
        "- 鍖呭惈杩炴帴瀛楁 c= (+15鍒?<br>"
        "- 鍖呭惈鏃堕棿瀛楁 t= (+15鍒?<br>"
        "- 鍖呭惈濯掍綋瀛楁 m= (+25鍒?<br>"
        "- 濯掍綋娴佸弬鏁版湁鏁?(+10鍒?<br><br>"
        "<b>3. RTP 鍚堣鎬?(鏉冮噸 20%)</b><br>"
        "- 涓㈠寘鐜囷細0% 鏃犳墸鍒嗭紝姣?%鎵?鍒?br>"
        "- 涔卞簭鐜囷細姣?%鎵?鍒?br>"
        "- 鎶栧姩锛?100ms 寮€濮嬫墸鍒嗭紝姣?ms鎵?.5鍒?br>"
        "- RTT锛?500ms 寮€濮嬫墸鍒嗭紝姣?ms鎵?.1鍒?br><br>"
        "<b>4. 鏃跺簭姝ｇ‘鎬?(鏉冮噸 15%)</b><br>"
        "- 楂樺欢杩?(>1000ms) 姣忔鎵?鍒?br>"
        "- 涓欢杩?(>500ms) 姣忔鎵?鍒?br>"
        "- 骞冲潎寤惰繜 >200ms 鎵?0鍒嗭紝>100ms 鎵?鍒?br>"
        "- CSeq 涓嶅崟璋冩墸5鍒?br><br>"
        "<b>5. 閿欒澶勭悊 (鏉冮噸 15%)</b><br>"
        "- 閿欒鐜囷細姣?%鎵?.5鍒?br>"
        "- 鏈嶅姟鍣ㄩ敊璇?(5xx) 姣忔鎵?鍒?br>"
        "- 鏃犻敊璇仮澶嶆墸5鍒?,
        criteriaContent
    );
    complianceCriteria->setWordWrap(true);
    complianceCriteria->setStyleSheet("font-size: 12px; color: #333333; background-color: #FFFFFF;");
    complianceCriteria->setTextInteractionFlags(Qt::TextSelectableByMouse);
    criteriaContentLayout->addWidget(complianceCriteria);
    
    // Transport criteria
    auto* transportCriteria = new QLabel(
        "<b><br>浼犺緭鍋ュ悍搴﹁瘎鍒嗘爣鍑嗭細</b><br><br>"
        "<b>1. 骞虫粦搴︽寚鏁?/b><br>"
        "- 鍩轰簬姣旂壒鐜囧拰鎶栧姩鐨勭ǔ瀹氭€у垎鏋?br>"
        "- 绯绘暟鍙樺紓搴?(CV) 瓒婁綆锛屽钩婊戝害瓒婇珮<br>"
        "- 鎵ｅ垎锛欳V 脳 50<br><br>"
        "<b>2. 涓㈠寘鐜?/b><br>"
        "- 浼樼锛氣墹0.1% (鏃犳墸鍒?<br>"
        "- 鑹ソ锛氣墹1% (瓒呭嚭0.1%閮ㄥ垎姣?%鎵?0鍒?<br>"
        "- 鍙帴鍙楋細鈮?% (瓒呭嚭1%閮ㄥ垎姣?%鎵?5鍒?<br>"
        "- 宸細>3% (瓒呭嚭3%閮ㄥ垎姣?%鎵?0鍒?<br><br>"
        "<b>3. 鎶栧姩</b><br>"
        "- 浼樼锛氣墹10ms (鏃犳墸鍒?<br>"
        "- 鑹ソ锛氣墹30ms (瓒呭嚭10ms閮ㄥ垎姣?ms鎵?.5鍒?<br>"
        "- 鍙帴鍙楋細鈮?0ms (瓒呭嚭30ms閮ㄥ垎姣?ms鎵?鍒?<br>"
        "- 宸細>50ms (瓒呭嚭50ms閮ㄥ垎姣?ms鎵?.5鍒?<br><br>"
        "<b>4. RTT (寰€杩旀椂寤?</b><br>"
        "- 浼樼锛氣墹50ms (鏃犳墸鍒?<br>"
        "- 鑹ソ锛氣墹100ms (瓒呭嚭50ms閮ㄥ垎姣?ms鎵?.2鍒?<br>"
        "- 鍙帴鍙楋細鈮?00ms (瓒呭嚭100ms閮ㄥ垎姣?ms鎵?.3鍒?<br>"
        "- 宸細>200ms (瓒呭嚭200ms閮ㄥ垎姣?ms鎵?.5鍒?<br><br>"
        "<b>5. 缁煎悎璇勫垎</b><br>"
        "- 缁煎悎璇勫垎 = (鍗忚鍚堣鎬?+ 浼犺緭鍋ュ悍搴? / 2<br>"
        "- 鈮?0鍒嗭細浼樼 (缁胯壊)<br>"
        "- 鈮?5鍒嗭細鑹ソ (榛勮壊)<br>"
        "- 鈮?0鍒嗭細鍙婃牸 (榛勮壊)<br>"
        "- <60鍒嗭細闇€鏀硅繘 (绾㈣壊)<br><br>"
        "<b>6. 缃俊搴︾瓑绾?/b><br>"
        "- Level A锛氭暟鎹厖瓒?(>1000鍖? 鈮?0鏍锋湰)锛屼弗鏍肩鍚?RFC<br>"
        "- Level B锛氭暟鎹竴鑸?(>100鍖? 鈮?鏍锋湰)锛岃繎浼艰瘎浼?br>"
        "- Level C锛氭暟鎹笉瓒筹紝璇勪及涓嶅彲闈?,
        criteriaContent
    );
    transportCriteria->setWordWrap(true);
    transportCriteria->setStyleSheet("font-size: 12px; color: #333333; background-color: #FFFFFF;");
    transportCriteria->setTextInteractionFlags(Qt::TextSelectableByMouse);
    criteriaContentLayout->addWidget(transportCriteria);
    
    criteriaContentLayout->addStretch();
    scrollArea->setWidget(criteriaContent);
    criteriaLayout->addWidget(scrollArea);
    
    layout->addWidget(criteriaGroup);
    
    layout->addStretch();
}

void RTSPAnalysisPage::onNaluCaptured(const NALUInfo& info)
{
    // Always update GOP history for stats, but UI updates are decoupled
    m_gopHistory.append(info);
    if (m_gopHistory.size() > 300) m_gopHistory.removeFirst();

    if (!m_naluTable) return;

    // Only queue for UI if NALU tab is visible
    if (m_analysisTabs->currentWidget() == m_naluTimelineWidget) {
        m_naluPendingQueue.append(info);
    }
}

void RTSPAnalysisPage::onNaluTabChanged(int index)
{
    if (m_analysisTabs->widget(index) == m_naluTimelineWidget) {
        qDebug() << "[RTSPAnalysisPage] NALU Tab visible, triggering full refresh";
        updateGopBar();
        // Optionally trigger a full table refresh if needed, 
        // but currently we just start receiving new batches.
    }
}

void RTSPAnalysisPage::onNaluBatchTimeout()
{
    if (!m_naluTable || m_naluPendingQueue.isEmpty()) return;

    // Swap queue to process
    QVector<NALUInfo> batch;
    batch.swap(m_naluPendingQueue);

    // Update stats
    for (int i = 0; i < batch.size(); ++i) {
        const auto& info = batch[i];
        if (info.type == NALUType::IDR) {
            m_gopIdrCount++;
            if (m_lastIdrTimeMs > 0) {
                qint64 interval = info.timestampMs - m_lastIdrTimeMs;
                if (interval > 0) {
                    if (m_minIdrIntervalMs == 0 || interval < m_minIdrIntervalMs) m_minIdrIntervalMs = interval;
                    if (interval > m_maxIdrIntervalMs) m_maxIdrIntervalMs = interval;
                    m_sumIdrIntervalMs += interval;
                    m_idrIntervalCount++;
                }
            }
            m_lastIdrTimeMs = info.timestampMs;
        } else if (info.type == NALUType::P_Slice) {
            m_gopPCount++;
        } else if (info.type == NALUType::B_Slice) {
            m_gopBCount++;
        } else if (info.type == NALUType::Slice) {
            m_gopPCount++; // Fallback for general slice
        } else if (info.type == NALUType::SPS) {
            m_gopSpsCount++;
        } else if (info.type == NALUType::PPS) {
            m_gopPpsCount++;
        }
    }

    // Update stats labels
    int total = m_gopIdrCount + m_gopPCount + m_gopBCount + m_gopSpsCount + m_gopPpsCount;
    if (total > 0) {
        double idrRatio = m_gopIdrCount * 100.0 / total;
        double avgInterval = m_idrIntervalCount > 0 ? m_sumIdrIntervalMs / (double)m_idrIntervalCount : 0;
        
        if (m_gopCountLabel) {
            m_gopCountLabel->setText(
                QString("绱甯ф暟: IDR: %1 (%2%)  P: %3  B: %4  SPS: %5  PPS: %6")
                .arg(m_gopIdrCount).arg(idrRatio, 0, 'f', 1)
                .arg(m_gopPCount).arg(m_gopBCount).arg(m_gopSpsCount).arg(m_gopPpsCount));
        }
        
        if (m_gopIntervalLabel) {
            m_gopIntervalLabel->setText(
                QString("GOP 闂撮殧: avg=%1ms  min=%2ms  max=%3ms")
                .arg(avgInterval, 0, 'f', 0).arg(m_minIdrIntervalMs).arg(m_maxIdrIntervalMs));
        }
    }

    // Update GOP pattern label
    if (m_gopIdrCount > 0 && (m_gopPCount > 0 || m_gopBCount > 0)) {
        int avgPBLen = (m_gopPCount + m_gopBCount) / qMax(1, m_gopIdrCount);
        QString pattern = "I";
        if (m_gopBCount > 0) {
            pattern += QString(" + P/B (GOP=%1)").arg(avgPBLen + 1);
        } else {
            pattern += QString(" + %1P").arg(avgPBLen);
        }
        
        // Smooth out pattern updates to prevent rapid flickering
        static QString lastPattern;
        static int patternRepeatCount = 0;
        if (pattern == lastPattern) {
            patternRepeatCount++;
        } else {
            if (patternRepeatCount > 5) { // Only update if new pattern persists for a few batches
                m_gopPatternLabel->setText(QString("GOP 缁撴瀯: %1").arg(pattern));
                lastPattern = pattern;
                patternRepeatCount = 0;
            } else {
                patternRepeatCount++;
            }
        }
    }

    // Update GOP color bar
    updateGopBar();

    // Only add key events to table (IDR, SPS, PPS, VPS) 鈥?skip P/B slices
    checkNaluAutoScrollState();
    m_naluTable->setUpdatesEnabled(false);
    for (int i = 0; i < batch.size(); ++i) {
        const auto& info = batch[i];
        // Only show key events in table
        if (info.type != NALUType::IDR && info.type != NALUType::SPS &&
            info.type != NALUType::PPS && info.type != NALUType::VPS &&
            info.type != NALUType::SEI) {
            continue;
        }
        int row = m_naluTable->rowCount();
        if (row > 200) {
            m_naluTable->removeRow(0);
            row = m_naluTable->rowCount();
        }
        m_naluTable->insertRow(row);

        auto* ptsItem = new QTableWidgetItem(QString::number(info.timestampMs));
        auto* typeItem = new QTableWidgetItem(info.typeName);
        auto* sizeItem = new QTableWidgetItem(QString::number(info.size));

        ptsItem->setTextAlignment(Qt::AlignCenter);
        typeItem->setTextAlignment(Qt::AlignCenter);
        sizeItem->setTextAlignment(Qt::AlignCenter);

        typeItem->setData(Qt::UserRole, QColor("#D13438"));
        QFont font = typeItem->font();
        font.setBold(true);
        typeItem->setFont(font);

        m_naluTable->setItem(row, 0, ptsItem);
        m_naluTable->setItem(row, 1, typeItem);
        m_naluTable->setItem(row, 2, sizeItem);
    }
    m_naluTable->setUpdatesEnabled(true);

    if (m_naluAutoScroll) {
        m_naluTable->scrollToBottom();
    }
}

void RTSPAnalysisPage::onNaluAutoScrollToggled()
{
    m_naluAutoScroll = !m_naluAutoScroll;
    if (m_naluAutoScroll) {
        m_naluAutoScrollBtn->setText("\u2b07 Auto-scroll: ON");
        m_naluTable->scrollToBottom();
    } else {
        m_naluAutoScrollBtn->setText("\u2b07 Auto-scroll: OFF");
    }
}

void RTSPAnalysisPage::checkNaluAutoScrollState()
{
    if (!m_naluTable || !m_naluAutoScroll) return;
    // If user has scrolled up from bottom, pause auto-scroll
    auto* bar = m_naluTable->verticalScrollBar();
    if (bar && bar->value() < bar->maximum() - 10) {
        m_naluAutoScroll = false;
        m_naluAutoScrollBtn->setText("\u2b07 Auto-scroll: OFF");
    }
}


void RTSPAnalysisPage::setupNaluTimelineArea()
{
    m_naluTimelineWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_naluTimelineWidget);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(6);

    // Title bar with auto-scroll toggle
    auto* titleBar = new QHBoxLayout();
    QLabel* title = new QLabel("GOP 缁撴瀯鍒嗘瀽", m_naluTimelineWidget);
    title->setStyleSheet("font-weight: bold; font-size: 14px;");
    titleBar->addWidget(title);
    titleBar->addStretch();

    m_naluAutoScrollBtn = new QPushButton("\u2b07 Auto-scroll: ON", m_naluTimelineWidget);
    m_naluAutoScrollBtn->setCheckable(false);
    m_naluAutoScrollBtn->setStyleSheet(
        "QPushButton { padding: 4px 12px; border: 1px solid #ccc; border-radius: 4px; background: #f0f0f0; }"
        "QPushButton:hover { background: #e0e0e0; }");
    connect(m_naluAutoScrollBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onNaluAutoScrollToggled);
    titleBar->addWidget(m_naluAutoScrollBtn);
    layout->addLayout(titleBar);

    // Health Stats Row
    auto* healthRow = new QHBoxLayout();
    m_gopHealthLabel = new QLabel("GOP 鍋ュ悍搴? 绛夊緟鏁版嵁...", m_naluTimelineWidget);
    m_gopHealthLabel->setStyleSheet("font-size: 12px; color: #107C10; font-weight: bold; background: #F0FFF0; padding: 4px 8px; border-radius: 4px; border: 1px solid #D0F0D0;");
    healthRow->addWidget(m_gopHealthLabel);
    
    m_gopPatternLabel = new QLabel("GOP 缁撴瀯: 绛夊緟鍒嗘瀽...", m_naluTimelineWidget);
    m_gopPatternLabel->setStyleSheet("font-size: 12px; color: #333; font-weight: bold; background: #F5F5F5; padding: 4px 8px; border-radius: 4px; border: 1px solid #E0E0E0;");
    healthRow->addWidget(m_gopPatternLabel);
    healthRow->addStretch();
    layout->addLayout(healthRow);

    // Detailed Stats Row
    auto* statsRow = new QHBoxLayout();
    m_gopCountLabel = new QLabel("绱甯ф暟: 绛夊緟鏁版嵁...", m_naluTimelineWidget);
    m_gopCountLabel->setStyleSheet("font-size: 11px; color: #666; padding: 2px 0;");
    statsRow->addWidget(m_gopCountLabel);
    statsRow->addStretch();
    layout->addLayout(statsRow);

    m_gopIntervalLabel = new QLabel("GOP 闂撮殧: 绛夊緟鏁版嵁...", m_naluTimelineWidget);
    m_gopIntervalLabel->setStyleSheet("font-size: 11px; color: #666; padding: 2px 0;");
    layout->addWidget(m_gopIntervalLabel);

    m_metadataLabel = new QLabel("娴佹牸寮忚鎯? 绛夊緟瑙ｆ瀽...", m_naluTimelineWidget);
    m_metadataLabel->setStyleSheet("font-size: 12px; color: #0078D4; background: #F0F7FF; padding: 6px; border-radius: 4px; border: 1px solid #CDE6FF; margin: 2px 0;");
    layout->addWidget(m_metadataLabel);

    m_lossDetailsLabel = new QLabel("浼犺緭璐ㄩ噺: 绛夊緟鍒嗘瀽...", m_naluTimelineWidget);
    m_lossDetailsLabel->setStyleSheet("font-size: 12px; color: #D13438; background: #FFF4F4; padding: 6px; border-radius: 4px; border: 1px solid #FFD8D8; margin: 2px 0;");
    layout->addWidget(m_lossDetailsLabel);

    // GOP color bar 鈥?each frame is a colored block
    m_gopBarWidget = new GopBarWidget(m_naluTimelineWidget);
    m_gopBarWidget->setFixedHeight(40);
    m_gopBarWidget->setStyleSheet("background: #1a1a2e; border: 1px solid #333; border-radius: 4px;");
    layout->addWidget(m_gopBarWidget);

    // Legend
    auto* legendBar = new QHBoxLayout();
    auto addLegend = [&](const QString& color, const QString& text) {
        auto* dot = new QLabel(m_naluTimelineWidget);
        dot->setFixedSize(12, 12);
        dot->setStyleSheet(QString("background: %1; border-radius: 2px;").arg(color));
        legendBar->addWidget(dot);
        auto* lbl = new QLabel(text, m_naluTimelineWidget);
        lbl->setStyleSheet("font-size: 11px; color: #666;");
        legendBar->addWidget(lbl);
    };
    addLegend("#D13438", "IDR (I)"); 
    addLegend("#0078D4", "P甯?); 
    addLegend("#00B7C3", "B甯?);
    addLegend("#16C60C", "SPS/PPS"); 
    addLegend("#F9F1A0", "SEI");
    legendBar->addStretch();
    layout->addLayout(legendBar);

    // Key events table (only IDR, SPS, PPS, VPS)
    auto* tableLabel = new QLabel("鍏抽敭甯т簨浠?(IDR / SPS / PPS / VPS)", m_naluTimelineWidget);
    tableLabel->setStyleSheet("font-size: 12px; font-weight: bold; color: #444; margin-top: 6px;");
    layout->addWidget(tableLabel);

    m_naluTable = new QTableWidget(m_naluTimelineWidget);
    m_naluTable->setColumnCount(3);
    m_naluTable->setHorizontalHeaderLabels({"鐩稿鏃堕棿 (ms)", "NALU 绫诲瀷", "澶у皬 (Bytes)"});
    m_naluTable->horizontalHeader()->setStretchLastSection(true);
    m_naluTable->verticalHeader()->setVisible(false);
    m_naluTable->setAlternatingRowColors(true);
    m_naluTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_naluTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_naluTable->setColumnWidth(0, 120);
    m_naluTable->setColumnWidth(1, 150);
    m_naluTable->installEventFilter(this);
    m_naluTable->setStyleSheet(
        "QTableWidget { background-color: #FFFFFF; border: 1px solid #E5E5E5; gridline-color: #F0F0F0; }"
        "QTableWidget::item { padding: 6px; }"
        "QTableWidget::item:selected { background-color: #0078D4; color: white; }"
        "QTableWidget::item:selected:alternate { background-color: #0078D4; color: white; }"
        "QHeaderView::section { background-color: #F8F9FA; color: #333333; padding: 6px; border: none; border-bottom: 2px solid #E5E5E5; font-weight: 600; }"
        "QTableWidget::item:alternate { background-color: #FAFBFC; }"
    );

    QPalette naluPal = m_naluTable->palette();
    naluPal.setColor(QPalette::Highlight, QColor("#0078D4"));
    naluPal.setColor(QPalette::HighlightedText, QColor("white"));
    m_naluTable->setPalette(naluPal);
    m_naluTable->setItemDelegate(new ColorHintDelegate(this));
    layout->addWidget(m_naluTable);

    // Batch update timer: flush pending NALU records every 200ms
    m_naluBatchTimer = new QTimer(this);
    m_naluBatchTimer->setInterval(200);
    connect(m_naluBatchTimer, &QTimer::timeout, this, &RTSPAnalysisPage::onNaluBatchTimeout);
    m_naluBatchTimer->start();

    // Periodic update timer for heavy UI operations (scores, sequence diagram)
    // These must NOT be called on every signal - they are too expensive
    m_periodicUpdateTimer = new QTimer(this);
    m_periodicUpdateTimer->setInterval(2000);
    connect(m_periodicUpdateTimer, &QTimer::timeout, this, [this]() {
        // Scoring is relatively lightweight compared to Diagram/NALU
        updateScores();

        // Heavy component decoupling: only update if visible
        if (m_analysisTabs->currentWidget() == m_sequenceDiagramWidget) {
            updateSequenceDiagram();
        }
    });
    m_periodicUpdateTimer->start(); // 鍏抽敭锛氬繀椤?start() 鍚﹀垯搴忓垪鍥惧拰璇勫垎姘歌繙涓嶆洿鏂?}

void RTSPAnalysisPage::setupControlBar()
{
    m_controlPanel = new QGroupBox(this);
    m_controlPanel->setFixedHeight(70);
    m_controlPanel->setStyleSheet("QGroupBox { border: none; background-color: #FFFFFF; margin: 0; padding: 0; }");
    auto* controlLayout = new QHBoxLayout(m_controlPanel);
    controlLayout->setContentsMargins(24, 0, 24, 0);
    controlLayout->setSpacing(16);
    
    // RTSP鍦板潃
    auto* urlLabel = new QLabel("RTSP鍦板潃:", m_controlPanel);
    urlLabel->setStyleSheet("font-size: 14px; color: #1D1D1F; font-weight: 600;");
    
    m_urlInput = new QLineEdit(m_controlPanel);
    m_urlInput->setPlaceholderText("rtsp://example.com/stream");
    m_urlInput->setMinimumWidth(500);
    m_urlInput->setStyleSheet(R"(
        QLineEdit {
            padding: 8px 14px; border: 1px solid #D1D5DB; border-radius: 8px;
            background-color: #FFFFFF; font-size: 13px; color: #1F2937;
        }
        QLineEdit:focus { border: 2px solid #007AFF; }
    )");
    
    // 鎾斁鎸夐挳
    m_playButton = new QPushButton("鈻?寮€濮嬪垎鏋?, m_controlPanel);
    m_playButton->setFixedSize(110, 36);
    m_playButton->setStyleSheet(R"(
        QPushButton {
            background-color: #007AFF; color: white; border: none; border-radius: 8px; font-weight: 600;
        }
        QPushButton:hover { background-color: #0051D5; }
    )");
    
    // 鏆傚仠鎸夐挳
    m_pauseButton = new QPushButton("鈴?鏆傚仠", m_controlPanel);
    m_pauseButton->setFixedSize(90, 36);
    m_pauseButton->setStyleSheet("QPushButton { background-color: #8E8E93; color: white; border: none; border-radius: 8px; font-weight: 600; }");
    
    // 鐘舵€?    m_statusLabel = new QLabel("灏辩华", m_controlPanel);
    m_statusLabel->setStyleSheet("font-size: 13px; color: #86868B; font-weight: 500; margin-left: 10px;");
    
    controlLayout->addWidget(urlLabel);
    controlLayout->addWidget(m_urlInput);
    controlLayout->addWidget(m_playButton);
    controlLayout->addWidget(m_pauseButton);
    controlLayout->addWidget(m_statusLabel);
    controlLayout->addStretch();
    
    connect(m_playButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPlayClicked);
    connect(m_pauseButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPauseClicked);
}

void RTSPAnalysisPage::setupEnvironmentPanel()
{
    m_envPanel = new QWidget(this);
    m_envPanel->setFixedHeight(35);
    m_envPanel->setStyleSheet("background-color: #f3f2f1; border-top: 1px solid #edebe9;");
    
    auto* layout = new QHBoxLayout(m_envPanel);
    layout->setContentsMargins(15, 0, 15, 0);
    layout->setSpacing(20);

    QLabel* title = new QLabel("鐜鑷:", m_envPanel);
    title->setStyleSheet("font-weight: bold; color: #323130;");
    layout->addWidget(title);

    m_tsharkStatusLabel = new QLabel(m_envPanel);
    m_npcapStatusLabel = new QLabel(m_envPanel);
    updateEnvironmentStatus();

    layout->addWidget(m_tsharkStatusLabel);
    layout->addWidget(m_npcapStatusLabel);

    layout->addStretch();

    // Core integrated engine status
    QLabel* coreStatus = new QLabel("鉁?Core Analysis: Built-in", m_envPanel);
    coreStatus->setStyleSheet("color: #0078D4;");
    layout->addWidget(coreStatus);
}

void RTSPAnalysisPage::updateEnvironmentStatus()
{
    auto status = EnvironmentChecker::checkAll();

    if (m_tsharkStatusLabel) {
        if (status.tsharkAvailable) {
            m_tsharkStatusLabel->setText("鉁?TShark: 宸插氨缁?);
            m_tsharkStatusLabel->setToolTip(status.tsharkVersion + "\n璺緞: " + status.tsharkPath);
            m_tsharkStatusLabel->setStyleSheet("color: #107C10;");
        } else {
            m_tsharkStatusLabel->setText("鉂?TShark: 鏈壘鍒?);
            m_tsharkStatusLabel->setToolTip("涓撳妯″紡闇€瑕?Wireshark/TShark銆傝瀹夎骞跺湪榛樿璺緞涓嬭繍琛屻€?);
            m_tsharkStatusLabel->setStyleSheet("color: #D13438;");
        }
    }

    if (m_npcapStatusLabel) {
        if (status.npcapAvailable) {
            m_npcapStatusLabel->setText("鉁?Npcap: 宸插畨瑁?);
            m_npcapStatusLabel->setStyleSheet("color: #107C10;");
        } else {
            m_npcapStatusLabel->setText("鈿狅笍 Npcap: 鏈娴嬪埌");
            m_npcapStatusLabel->setToolTip("瀹炴椂鎶撳寘闇€瑕?Npcap銆傚鏋滃彧闇€鍒嗘瀽宸插瓨鍦ㄧ殑 RTSP 娴侊紝鍒欓潪蹇呴€夈€?);
            m_npcapStatusLabel->setStyleSheet("color: #797775;");
        }
    }
}

void RTSPAnalysisPage::onToggleProbeLinkage(bool enabled)
{
    m_shouldBeConnected = enabled;
    if (enabled) {
        if (m_probeLinkageToggle) m_probeLinkageToggle->setText("鏂紑鑱斿姩");
        if (m_probeLogView) m_probeLogView->append("[CMD] 姝ｅ湪杩炴帴 Probe (127.0.0.1:9999)...");
        if (m_probeClient) m_probeClient->connectToProbe();
        if (m_probeReconnectTimer) m_probeReconnectTimer->start();
    } else {
        if (m_probeLinkageToggle) m_probeLinkageToggle->setText("寮€鍚仈鍔?);
        if (m_probeReconnectTimer) m_probeReconnectTimer->stop();
        if (m_probeClient) m_probeClient->disconnectFromProbe();
        if (m_probeLogView) m_probeLogView->append("[CMD] 宸蹭富鍔ㄦ柇寮€ Probe 杩炴帴");

        if (m_probeConnectionStatus) {
            m_probeConnectionStatus->setText("鏈繛鎺?);
            m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #86868B;");
        }
    }
}

void RTSPAnalysisPage::onAutoReconnectTick()
{
    if (m_shouldBeConnected && m_probeClient && !m_probeClient->isConnected()) {
        m_probeLogView->append("[SYS] 鑷姩閲嶈繛涓?..");
        m_probeClient->connectToProbe();
    }
}

void RTSPAnalysisPage::onProbeCommandRequested()
{
    if (!m_probeClient || !m_probeClient->isConnected()) {
        ModernMessageDialog::showWarning(this, "鎺㈤拡鏈繛鎺?, "璇峰厛鍚敤鎺㈤拡鑱斿姩骞剁‘璁よ繛鎺ユ垚鍔熴€?);
        return;
    }
    QString url = m_urlInput ? m_urlInput->text() : "";
    m_probeClient->sendStartCapture(url);
    m_probeLogView->append(QString("[CMD] 宸蹭笅鍙?START_CAPTURE: %1").arg(url));
}

void RTSPAnalysisPage::onRefreshEnvironment()
{
    updateEnvironmentStatus();
    m_probeLogView->append("[CMD] 鐜鐘舵€佸凡鍒锋柊");
}

void RTSPAnalysisPage::updateGopBar()
{
    if (m_gopBarWidget) m_gopBarWidget->updateData(m_gopHistory);
}

void RTSPAnalysisPage::setupDeepDiagnosisArea()
{
    m_deepDiagnosisWidget = new QWidget(this);
    QVBoxLayout* mainLayout = new QVBoxLayout(m_deepDiagnosisWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    // 1. 椤堕儴涓撲笟宸ュ叿鏍?(娓呯悊鍐椾綑锛岃В鍐抽伄鎸?
    QWidget* toolBar = new QWidget(this);
    toolBar->setFixedHeight(50);
    toolBar->setStyleSheet("background: #f8f9fa; border-bottom: 1px solid #dee2e6;");
    QHBoxLayout* toolLayout = new QHBoxLayout(toolBar);
    toolLayout->setContentsMargins(15, 0, 15, 0);
    toolLayout->setSpacing(20);

    m_freezeBtn = new QPushButton("鉂勶笍 鍐荤粨瑙嗗浘", this);
    m_freezeBtn->setCheckable(true);
    m_freezeBtn->setFixedWidth(110);
    m_freezeBtn->setStyleSheet(R"(
        QPushButton { border: 1px solid #ccc; padding: 6px; border-radius: 4px; background: #fff; font-family: 'Microsoft YaHei'; font-weight: bold; }
        QPushButton:checked { background: #0078d4; color: white; border-color: #005a9e; }
    )");

    m_autoScrollBtn = new QPushButton("猬囷笍 鑷姩婊氬姩", this);
    m_autoScrollBtn->setCheckable(true);
    m_autoScrollBtn->setChecked(true);
    m_autoScrollBtn->setFixedWidth(110);
    m_autoScrollBtn->setStyleSheet(m_freezeBtn->styleSheet());

    m_packetCountLabel = new QLabel("鎶ユ枃鎬绘暟: 0", this);
    m_packetCountLabel->setStyleSheet("font-weight: bold; color: #0078d4; font-family: 'Microsoft YaHei'; font-size: 14px;");

    QPushButton* exportBtn = new QPushButton("馃搨 瀵煎嚭 CSV", this);
    exportBtn->setStyleSheet("background: #28a745; color: white; border: none; padding: 8px 18px; border-radius: 4px; font-weight: bold;");
    connect(exportBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onExportMarkdown);

    toolLayout->addWidget(m_freezeBtn);
    toolLayout->addWidget(m_autoScrollBtn);
    toolLayout->addWidget(m_packetCountLabel);
    toolLayout->addStretch();
    toolLayout->addWidget(exportBtn);
    mainLayout->addWidget(toolBar);

    // 2. Wireshark 椋庢牸宸﹀彸 Splitter
    QSplitter* mainHSplitter = new QSplitter(Qt::Horizontal, this);
    mainHSplitter->setObjectName("mainHSplitter");
    mainHSplitter->setHandleWidth(4);

    // --- 宸︿晶锛氬垪琛?+ 鏍?+ Hex ---
    QWidget* leftWidget = new QWidget(this);
    QVBoxLayout* leftLayout = new QVBoxLayout(leftWidget);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(0);

    // 绛涢€夊伐鍏锋爮 (鏈寸礌鏂规硶瀹炵幇绛涢€?
    QWidget* filterBar = new QWidget(leftWidget);
    filterBar->setStyleSheet("background: #f8f9fa; border-bottom: 1px solid #dee2e6;");
    QHBoxLayout* filterLayout = new QHBoxLayout(filterBar);
    filterLayout->setContentsMargins(10, 5, 10, 5);
    filterLayout->setSpacing(10);

    QLabel* filterIcon = new QLabel("馃攳 绛涢€?", filterBar);
    filterIcon->setStyleSheet("font-weight: bold; color: #666;");
    filterLayout->addWidget(filterIcon);

    m_filterSource = new QLineEdit(filterBar);
    m_filterSource->setPlaceholderText("婧?IP...");
    m_filterSource->setFixedWidth(120);
    filterLayout->addWidget(m_filterSource);

    m_filterDest = new QLineEdit(filterBar);
    m_filterDest->setPlaceholderText("鐩殑 IP...");
    m_filterDest->setFixedWidth(120);
    filterLayout->addWidget(m_filterDest);

    m_filterProtocol = new QLineEdit(filterBar);
    m_filterProtocol->setPlaceholderText("鍗忚 (濡?RTP)...");
    m_filterProtocol->setFixedWidth(120);
    filterLayout->addWidget(m_filterProtocol);

    auto onFilterChanged = [this]() {
        if (m_expertModel) {
            m_expertModel->setFilter(m_filterSource->text(), m_filterDest->text(), m_filterProtocol->text());
        }
    };
    connect(m_filterSource, &QLineEdit::textChanged, this, onFilterChanged);
    connect(m_filterDest, &QLineEdit::textChanged, this, onFilterChanged);
    connect(m_filterProtocol, &QLineEdit::textChanged, this, onFilterChanged);

    filterLayout->addStretch();
    leftLayout->addWidget(filterBar);

    QSplitter* vSplitter = new QSplitter(Qt::Vertical, leftWidget);
    vSplitter->setHandleWidth(2);

    m_packetTableView = new QTableView(this);
    m_packetTableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_packetTableView->setAlternatingRowColors(true);
    m_packetTableView->setWordWrap(false);
    m_packetTableView->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_packetTableView->setItemDelegateForColumn(6, new NoElideDelegate(m_packetTableView));
    
    for (int c = 0; c < 7; ++c)
        m_packetTableView->horizontalHeader()->setSectionResizeMode(c, QHeaderView::Interactive);
        
    m_packetTableView->horizontalHeader()->resizeSection(0, 60);
    m_packetTableView->horizontalHeader()->resizeSection(1, 90);
    m_packetTableView->horizontalHeader()->resizeSection(2, 130);
    m_packetTableView->horizontalHeader()->resizeSection(3, 130);
    m_packetTableView->horizontalHeader()->resizeSection(4, 70);
    m_packetTableView->horizontalHeader()->resizeSection(5, 60);
    m_packetTableView->horizontalHeader()->resizeSection(6, 600);
    m_packetTableView->verticalHeader()->setVisible(false);
    m_packetTableView->verticalHeader()->setDefaultSectionSize(26);
    m_packetTableView->setStyleSheet("QTableView { border: none; font-size: 13px; gridline-color: #f0f0f0; } QHeaderView::section { background-color: #3d4449; color: white; padding: 6px; font-weight: bold; border: 1px solid #2b2e32; }");

    vSplitter->addWidget(m_packetTableView);

    // 鍗忚灞傜骇瑙ｆ瀽鍖猴紙甯︾墿鐞嗘爣棰橈級
    QWidget* treeContainer = new QWidget(this);
    QVBoxLayout* treeLayout = new QVBoxLayout(treeContainer);
    treeLayout->setContentsMargins(0, 0, 0, 0);
    treeLayout->setSpacing(0);
    m_treeTitle = new QLabel(" [ 鍗忚灞傜骇璇︾粏瑙ｆ瀽 ]", treeContainer);
    m_treeTitle->setStyleSheet("background: #f0f0f0; border-top: 1px solid #ccc; font-weight: bold; padding: 4px; color: #333;");
    treeLayout->addWidget(m_treeTitle);
    
    m_protocolTree = new QTreeWidget(treeContainer);
    m_protocolTree->setHeaderHidden(true);
    m_protocolTree->setStyleSheet("QTreeWidget { border: none; background: white; font-family: 'Consolas', 'Microsoft YaHei'; }");
    m_protocolTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    treeLayout->addWidget(m_protocolTree);
    vSplitter->addWidget(treeContainer);

    // 鍘熷瀛楄妭鍖猴紙甯︾墿鐞嗘爣棰橈級
    QWidget* hexContainer = new QWidget(this);
    QVBoxLayout* hexLayout = new QVBoxLayout(hexContainer);
    hexLayout->setContentsMargins(0, 0, 0, 0);
    hexLayout->setSpacing(0);
    m_hexTitle = new QLabel(" [ 鍘熷瀛楄妭鏁版嵁 (HEX) ]", hexContainer);
    m_hexTitle->setStyleSheet("background: #f0f0f0; border-top: 1px solid #ccc; font-weight: bold; padding: 4px; color: #333;");
    hexLayout->addWidget(m_hexTitle);

    m_hexView = new QTextEdit(hexContainer);
    m_hexView->setReadOnly(true);
    m_hexView->setFont(QFont("Consolas", 10));
    m_hexView->setStyleSheet("QTextEdit { border: none; background: #fdfdfd; }");
    m_hexView->setPlaceholderText("鍘熷瀛楄妭瑙嗗浘 (Hex View)");
    hexLayout->addWidget(m_hexView);
    vSplitter->addWidget(hexContainer);

    vSplitter->setStretchFactor(0, 3);
    vSplitter->setStretchFactor(1, 4);
    vSplitter->setStretchFactor(2, 2);
    leftLayout->addWidget(vSplitter);

    mainHSplitter->addWidget(leftWidget);

    // --- 鍙充晶锛氬崗璁垎甯冮ゼ鍥?---
    QWidget* rightWidget = new QWidget(this);
    rightWidget->setMinimumWidth(200);
    rightWidget->setStyleSheet("background: #fdfdfd; border-left: 1px solid #dee2e6;");
    QVBoxLayout* rightLayout = new QVBoxLayout(rightWidget);
    rightLayout->setContentsMargins(10, 15, 10, 10);
    rightLayout->setSpacing(10);

    QLabel* pieTitle = new QLabel("瀹炴椂鍗忚鍒嗗竷", rightWidget);
    pieTitle->setAlignment(Qt::AlignCenter);
    pieTitle->setStyleSheet("font-size: 15px; font-weight: bold; color: #333; padding: 5px;");
    rightLayout->addWidget(pieTitle);

    m_protocolPieWidget = new ProtocolPieWidget(rightWidget);
    rightLayout->addWidget(m_protocolPieWidget, 1);

    mainHSplitter->addWidget(rightWidget);
    mainHSplitter->setStretchFactor(0, 4); // 璁╁乏渚у崰鎹富瑕佺┖闂?    mainHSplitter->setStretchFactor(1, 1); // 鍙充晶鍒濆杈冪獎

    mainLayout->addWidget(mainHSplitter);

    auto treeItemDepth = [](QTreeWidgetItem* item) -> int {
        int d = 0;
        while (item && item->parent()) { ++d; item = item->parent(); }
        return d;
    };
    auto itemTextLine = [&](QTreeWidgetItem* item) -> QString {
        int d = treeItemDepth(item);
        return QString(d * 2, ' ') + item->text(0);
    };
    auto collectAllTreeLines = [&](auto&& self, QTreeWidgetItem* item, QStringList& out) -> void {
        if (!item) return;
        out << itemTextLine(item);
        for (int i = 0; i < item->childCount(); ++i) {
            self(self, item->child(i), out);
        }
    };

    auto copySelected = [this, &itemTextLine]() {
        if (!m_protocolTree) return;
        const auto items = m_protocolTree->selectedItems();
        if (items.isEmpty()) return;
        QStringList lines;
        lines.reserve(items.size());
        for (QTreeWidgetItem* it : items) {
            if (it) lines << itemTextLine(it);
        }
        QGuiApplication::clipboard()->setText(lines.join("\n"));
    };
    auto copyAll = [this, &collectAllTreeLines]() {
        if (!m_protocolTree) return;
        QStringList lines;
        for (int i = 0; i < m_protocolTree->topLevelItemCount(); ++i) {
            collectAllTreeLines(collectAllTreeLines, m_protocolTree->topLevelItem(i), lines);
        }
        QGuiApplication::clipboard()->setText(lines.join("\n"));
    };

    m_protocolTree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_protocolTree, &QWidget::customContextMenuRequested, this, [this, copySelected, copyAll](const QPoint& pos) {
        if (!m_protocolTree) return;
        QMenu menu(m_protocolTree);
        QAction* actCopySel = menu.addAction("澶嶅埗閫変腑");
        QAction* actCopyAll = menu.addAction("澶嶅埗鍏ㄩ儴");
        connect(actCopySel, &QAction::triggered, m_protocolTree, copySelected);
        connect(actCopyAll, &QAction::triggered, m_protocolTree, copyAll);
        menu.exec(m_protocolTree->viewport()->mapToGlobal(pos));
    });

    QShortcut* scCopy = new QShortcut(QKeySequence::Copy, m_protocolTree, nullptr, nullptr, Qt::WidgetShortcut);
    connect(scCopy, &QShortcut::activated, m_protocolTree, copySelected);
    QShortcut* scSelectAll = new QShortcut(QKeySequence::SelectAll, m_protocolTree, nullptr, nullptr, Qt::WidgetShortcut);
    connect(scSelectAll, &QShortcut::activated, m_protocolTree, [this]() {
        if (m_protocolTree) m_protocolTree->selectAll();
    });
}

void RTSPAnalysisPage::setupProbeManagementArea()
{
    m_probeManagementWidget = new QWidget(this);
    QVBoxLayout* mainLayout = new QVBoxLayout(m_probeManagementWidget);
    mainLayout->setContentsMargins(20, 20, 20, 20);
    mainLayout->setSpacing(20);

    QWidget* header = new QWidget(this);
    QHBoxLayout* hLayout = new QHBoxLayout(header);
    m_probeConnectionStatus = new QLabel("馃敆 鎺㈤拡杩炴帴鐘舵€? 鏈繛鎺?, this);
    m_probeConnectionStatus->setStyleSheet("font-size: 16px; font-weight: bold; color: #888;");
    m_probeLinkageToggle = new QPushButton("寮€鍚仈鍔?, this);
    m_probeLinkageToggle->setCheckable(true);
    m_probeLinkageToggle->setFixedWidth(130);
    m_probeLinkageToggle->setStyleSheet("QPushButton { background: #007aff; color: white; border-radius: 8px; padding: 10px; font-weight: bold; } QPushButton:checked { background: #ff3b30; }");
    connect(m_probeLinkageToggle, &QPushButton::toggled, this, &RTSPAnalysisPage::onToggleProbeLinkage);
    hLayout->addWidget(m_probeConnectionStatus); hLayout->addStretch(); hLayout->addWidget(m_probeLinkageToggle);
    mainLayout->addWidget(header);

    m_probeLogView = new QTextEdit(this);
    m_probeLogView->setReadOnly(true);
    m_probeLogView->setStyleSheet("background: #1e1e1e; color: #00ff00; font-family: 'Consolas'; border-radius: 10px; padding: 10px;");
    mainLayout->addWidget(new QLabel("鑱斿姩瀹炴椂鏃ュ織 (Linkage Logs):"));
    mainLayout->addWidget(m_probeLogView, 1);
}

void RTSPAnalysisPage::onProbeSummaryReceived(const nccs::ProbeSummary& summary)
{
    // KPI 鏍囩鍙兘瀛樺湪浜庡叾浠栭〉闈紙QoS/璇勫垎锛夛紝杩欓噷瀹夊叏鏇存柊
    if (m_ppsValLabel)     m_ppsValLabel->setText(QString::number(summary.pps, 'f', 0));
    if (m_bitrateValLabel) m_bitrateValLabel->setText(QString::number(summary.bitrateKbps, 'f', 1));
    if (m_lossValLabel)    m_lossValLabel->setText(QString::number(summary.packetLossRate, 'f', 2));
    if (m_jitterValLabel)  m_jitterValLabel->setText(QString::number(summary.jitterMs, 'f', 2));

    // 楗煎浘瀹屽叏鐢卞墠绔?packetsUpdated 椹卞姩锛屼笉鍐嶇敤鍚庣鎺ㄩ€佽鐩?    // 锛堝悗绔帹閫佺殑 protocolDistribution 鍙兘鏄┖鐨勬垨杩囨椂鐨勶紝瀵艰嚧鏁版嵁鍙樺浐瀹氾級
}

void RTSPAnalysisPage::onProbeConnectionChanged(bool connected)
{
    if (connected) {
        m_probeConnectionStatus->setText("宸茶繛鎺?);
        m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #32D74B;");
        m_probeLogView->append("[SYS] Probe 杩炴帴鎴愬姛锛屾鍦ㄨ闃呮繁搴﹁瘖鏂?..");
        
        if (m_probeClient) {
            m_probeClient->sendSubscribeDiagnosis();
            
            // If already analyzing, auto-trigger START_CAPTURE so probe begins capturing
            if (m_isAnalyzing && m_urlInput && !m_urlInput->text().isEmpty()) {
                QString url = m_urlInput->text();
                m_probeClient->sendStartCapture(url);
                m_probeLogView->append(QString("[AUTO] 宸茶嚜鍔ㄨЕ鍙戞帰閽堟姄鍖? %1").arg(url));
            }
        }
    } else {
        m_probeConnectionStatus->setText("杩炴帴涓柇 (鑷姩閲嶈繛涓?");
        m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #FF9500;");
        
        if (!m_shouldBeConnected) {
            m_probeConnectionStatus->setText("鏈繛鎺?);
            m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #86868B;");
        }
    }
}

void RTSPAnalysisPage::onProbeLogMessage(const QString& msg, const QString& type)
{
    if (m_probeLogView) {
        QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
        m_probeLogView->append(QString("[%1][%2] %3").arg(timestamp, type, msg));
    }
}

void RTSPAnalysisPage::applyModernStyle()
{
    setStyleSheet(R"(
        RTSPAnalysisPage {
            background-color: #F5F5F7;
        }
        
        QGroupBox {
            font-weight: 600;
            border: 1px solid #E5E5E5;
            border-radius: 12px;
            margin-top: 12px;
            padding-top: 16px;
            background-color: #FFFFFF;
            color: #1D1D1F;
            font-size: 14px;
        }
        
        QGroupBox::title {
            subcontrol-origin: margin;
            subcontrol-position: top left;
            padding: 0 12px;
            color: #1D1D1F;
            font-size: 14px;
        }
        
        QTabWidget::pane {
            border: 1px solid #E5E5E5;
            border-radius: 12px;
            background-color: #FFFFFF;
        }
        
        QTabBar::tab {
            background-color: #F5F5F7;
            color: #86868B;
            padding: 12px 20px;
            border-top-left-radius: 8px;
            border-top-right-radius: 8px;
            margin-right: 4px;
            font-size: 13px;
            font-weight: 500;
        }
        
        QTabBar::tab:selected {
            background-color: #FFFFFF;
            color: #007AFF;
            border-bottom: 2px solid #007AFF;
        }
        
        QTabBar::tab:hover:!selected {
            background-color: #E8E8ED;
            color: #1D1D1F;
        }
        
        QSplitter::handle {
            background-color: #E5E5E5;
            width: 1px;
        }
        
        QSplitter::handle:hover {
            background-color: #007AFF;
            width: 2px;
        }
        
        QLabel {
            color: #1D1D1F;
            font-size: 13px;
        }
        
        QTableWidget {
            background-color: #FFFFFF;
            border: 1px solid #E5E5E5;
            border-radius: 8px;
            gridline-color: #F5F5F7;
            selection-background-color: #007AFF;
            selection-color: #FFFFFF;
        }
        
        QTableWidget::item {
            padding: 8px;
            color: #1D1D1F;
        }
        
        QTableWidget::item:selected {
            background-color: #007AFF;
            color: #FFFFFF;
        }
        
        QHeaderView::section {
            background-color: #F5F5F7;
            color: #1D1D1F;
            padding: 10px 12px;
            border: none;
            border-bottom: 1px solid #E5E5E5;
            border-right: 1px solid #E5E5E5;
            font-weight: 600;
            font-size: 12px;
        }
        
        QTableWidget::item:alternate {
            background-color: #F9F9FA;
        }
        
        QTextEdit {
            background-color: #FFFFFF;
            border: 1px solid #E5E5E5;
            border-radius: 8px;
            padding: 12px;
            color: #1D1D1F;
            font-size: 13px;
        }
        
        QScrollBar:vertical {
            border: none;
            background-color: #F5F5F7;
            width: 10px;
            border-radius: 5px;
        }
        
        QScrollBar::handle:vertical {
            background-color: #C7C7CC;
            border-radius: 5px;
            min-height: 30px;
        }
        
        QScrollBar::handle:vertical:hover {
            background-color: #8E8E93;
        }
        
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            border: none;
            background: none;
        }
        
        QScrollBar:horizontal {
            border: none;
            background-color: #F5F5F7;
            height: 10px;
            border-radius: 5px;
        }
        
        QScrollBar::handle:horizontal {
            background-color: #C7C7CC;
            border-radius: 5px;
            min-width: 30px;
        }
        
        QScrollBar::handle:horizontal:hover {
            background-color: #8E8E93;
        }
        
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
            border: none;
            background: none;
        }
    )");
}

void RTSPAnalysisPage::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::WindowStateChange) {
        bool minimized = windowState() & Qt::WindowMinimized;
        if (minimized && !m_silentMode) {
            enterSilentMode();
        } else if (!minimized && m_silentMode) {
            exitSilentMode();
        }
    }
    QWidget::changeEvent(event);
}

void RTSPAnalysisPage::hideEvent(QHideEvent* event)
{
    if (!m_silentMode && qApp->property("expert.silent.enabled").toBool()) {
        enterSilentMode();
    }
    QWidget::hideEvent(event);
}

void RTSPAnalysisPage::showEvent(QShowEvent* event)
{
    if (m_silentMode) {
        exitSilentMode();
    }
    QWidget::showEvent(event);
}

void RTSPAnalysisPage::enterSilentMode()
{
    m_silentMode = true;
    qDebug() << "[PERF][SILENT] enter silent mode";
}

void RTSPAnalysisPage::exitSilentMode()
{
    m_silentMode = false;
    qDebug() << "[PERF][SILENT] exit silent mode";
}

void RTSPAnalysisPage::updateScores()
{
    if (!m_analyzer || !m_complianceScorer || !m_transportScorer || !m_codecScorer) return;

    QVector<SignalingRecord> signalingRecords = m_analyzer->getSignalingRecords();
    SDPInfo sdpInfo = m_analyzer->getSDPInfo();
    QVector<Anomaly> anomalies = m_analyzer->getAnomalies();

    // 1. Update Compliance Score
    ComplianceScore compliance = m_complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies);

    // 2. Update Transport Health Score
    TransportHealthScore transport = m_transportScorer->calculateScore(m_qosSamples);

    // 3. Update Codec Health Score
    // Note: Using m_gopHistory for recent NALU analysis as m_naluRecords was not defined in header
    CodecScore codec = m_codecScorer->calculateScore(m_gopHistory, m_analyzer->getGopMetrics(), sdpInfo);

    // 4. Calculate overall weighted score (simple average of three dimensions)
    double overallScore = (compliance.overallScore + transport.overallScore + codec.overallScore) / 3.0;

    // Update UI
    m_overallScoreLabel->setText(QString::number(overallScore, 'f', 1));
    
    // Set color based on score
    QString color = "#D13438"; // Red
    QString category = "闇€鏀硅繘";
    if (overallScore >= 90) {
        color = "#107C10"; // Green
        category = "浼樼";
    } else if (overallScore >= 75) {
        color = "#D97706"; // Yellow/Orange
        category = "鑹ソ";
    } else if (overallScore >= 60) {
        color = "#D97706"; // Yellow/Orange
        category = "鍙婃牸";
    }
    
    m_overallScoreLabel->setStyleSheet(
        QString("font-size: 48px; font-weight: bold; color: %1; background: #F0F8FF; "
        "border-radius: 10px; padding: 20px; min-width: 120px;").arg(color)
    );
    m_scoreCategoryLabel->setText(category);

    // Update Compliance UI
    m_complianceScoreLabel->setText(QString("RFC鍚堣: %1 | SDP鏍囧噯: %2 | 鍗忚寮傚父鎯╃綒: %3 | 鏃跺簭: %4 | 閿欒澶勭悊: %5")
        .arg(QString::number(compliance.rfcCompliance, 'f', 0))
        .arg(QString::number(compliance.sdpStandard, 'f', 0))
        .arg(QString::number(compliance.rtpCompliance, 'f', 0))
        .arg(QString::number(compliance.timingCorrectness, 'f', 0))
        .arg(QString::number(compliance.errorHandling, 'f', 0)));

    QString deductions;
    if (compliance.deductionDetails.isEmpty()) {
        deductions = "鎵ｅ垎鏄庣粏: 鏆傛棤鎵ｅ垎 (瀹岀編鍚堣)";
    } else {
        deductions = "鎵ｅ垎鏄庣粏: ";
        for (auto it = compliance.deductionDetails.begin(); it != compliance.deductionDetails.end(); ++it) {
            deductions += QString("\n鈥?%1 (%2)").arg(it.key(), it.value());
        }
    }
    m_complianceDeductionLabel->setText(deductions);

    // Update Transport UI
    m_transportScoreLabel->setText(QString("骞虫粦搴? %1 | 涓㈠寘鐜? %2% | 鎶栧姩: %3ms | RTT: %4ms")
        .arg(QString::number(transport.smoothnessIndex, 'f', 0))
        .arg(QString::number(transport.packetLossRate, 'f', 2))
        .arg(QString::number(transport.jitterMs, 'f', 1))
        .arg(QString::number(transport.rttMs, 'f', 0)));

    QString confidenceStr = "缃俊搴? ";
    switch (transport.confidence) {
        case ConfidenceLevel::LevelA: confidenceStr += "Level A (楂?- 鏁版嵁鍏呰冻)"; break;
        case ConfidenceLevel::LevelB: confidenceStr += "Level B (涓?- 鏁版嵁涓€鑸?"; break;
        case ConfidenceLevel::LevelC: confidenceStr += "Level C (浣?- 鏁版嵁涓嶈冻)"; break;
    }
    m_transportConfidenceLabel->setText(confidenceStr);

    // Codec UI
    if (m_codecScoreLabel) {
        m_codecScoreLabel->setText(QString("GOP绋冲畾: %1 | I/P姣斾緥: %2")
            .arg(QString::number(codec.gopStability, 'f', 0))
            .arg(QString::number(codec.iFrameRatioScore, 'f', 0)));
        
        if (m_codecScoreLabel2) {
            m_codecScoreLabel2->setText(QString("NALU鍚堣: %1 | 鏃跺簭: %2")
                .arg(QString::number(codec.naluCompliance, 'f', 0))
                .arg(QString::number(codec.timingSmoothness, 'f', 0)));
        }

        QString modeStr;
        switch (codec.transmissionMode) {
            case ParameterSetMode::InBand: modeStr = "甯﹀唴 (In-Band)"; break;
            case ParameterSetMode::OutOfBand: modeStr = "甯﹀ (Out-of-Band/SDP)"; break;
            case ParameterSetMode::Hybrid: modeStr = "娣峰悎 (Hybrid)"; break;
            default: modeStr = "鏈煡 (Unknown)"; break;
        }

        m_codecDetailsLabel->setText(QString("璇︽儏: 妯″紡 %1 | 骞冲潎GOP %2ms | I/P姣?%3x | 缂哄けSPS/PPS: %4")
            .arg(modeStr)
            .arg(QString::number(codec.avgGopSize, 'f', 0))
            .arg(QString::number(codec.iToPRatio, 'f', 1))
            .arg(codec.missingSpsPpsCount));
    }
}

bool RTSPAnalysisPage::eventFilter(QObject* watched, QEvent* event)
{
    // Ctrl+C / Ctrl+A support for both signaling and NALU tables
    QTableWidget* table = nullptr;
    if (watched == m_signalingTable) table = m_signalingTable;
    else if (watched == m_naluTable) table = m_naluTable;

    if (table && event->type() == QEvent::KeyPress) {
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        if (keyEvent->matches(QKeySequence::Copy)) {
            QList<QTableWidgetSelectionRange> ranges = table->selectedRanges();
            if (ranges.isEmpty()) return false;

            QString text;
            auto selectedItems = table->selectedItems();
            
            if (selectedItems.size() == 1) {
                text = selectedItems.first()->text();
            } else {
                QString headerText;
                for (int c = ranges.first().leftColumn(); c <= ranges.first().rightColumn(); ++c) {
                    if (c > ranges.first().leftColumn()) headerText += "\t";
                    auto* hdrItem = table->horizontalHeaderItem(c);
                    headerText += hdrItem ? hdrItem->text() : "";
                }
                text += headerText + "\n";

                for (int r = ranges.first().topRow(); r <= ranges.first().bottomRow(); ++r) {
                    QString rowText;
                    for (int c = ranges.first().leftColumn(); c <= ranges.first().rightColumn(); ++c) {
                        if (c > ranges.first().leftColumn()) rowText += "\t";
                        auto* item = table->item(r, c);
                        rowText += item ? item->text() : "";
                    }
                    text += rowText + "\n";
                }
            }
            QApplication::clipboard()->setText(text.trimmed());
            return true;
        }
        if (keyEvent->matches(QKeySequence::SelectAll)) {
            table->selectAll();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace nccs
