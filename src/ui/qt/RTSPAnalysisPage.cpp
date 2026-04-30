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
#include <QUrl>
#include <QHeaderView>
#include <QApplication>
#include <QDateTime>
#include <QMessageBox>
#include <QTimer>
#include <QScrollArea>
#include <QGuiApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QGuiApplication>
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

    // 1. 业务层结论优先 (RTSP/SDP)
    if (layers.contains("rtsp")) {
        QJsonObject o = layers.value("rtsp").toObject();
        QString m = getFirst(o.value("rtsp_rtsp_method"));
        QString c = getFirst(o.value("rtsp_rtsp_status_code"));
        if (!m.isEmpty()) return m;
        if (!c.isEmpty()) return "Reply: " + c;
    }
    if (layers.contains("sdp")) return "SDP Description";

    // 2. 媒体流结论 (RTP/RTCP)
    if (layers.contains("rtp")) {
        QJsonObject o = layers.value("rtp").toObject();
        return "RTP Seq=" + getFirst(o.value("rtp_rtp_seq"));
    }
    if (layers.contains("rtcp")) return "RTCP Report";

    // 3. 异常监控 (哨兵模式)
    if (layers.contains("tcp")) {
        QJsonObject o = layers.value("tcp").toObject();
        QString flags = getFirst(o.value("tcp_tcp_flags_str"));
        if (flags.contains("RST", Qt::CaseInsensitive)) return "⚠️ TCP [RST]";
        if (flags.contains("FIN", Qt::CaseInsensitive)) return "TCP [FIN]";
    }

    // 4. 特殊设备发现
    if (layers.contains("eth")) {
        QString srcResolved = getFirst(layers.value("eth").toObject().value("eth_eth_src_oui_resolved"));
        if (srcResolved.contains("Tp-Link", Qt::CaseInsensitive)) return "[Tp-Link Device]";
        if (srcResolved.contains("Tenda", Qt::CaseInsensitive)) return "[Tenda Device]";
    }

    // 5. 发现服务
    if (layers.contains("data")) {
        QString rawData = getFirst(layers.value("data").toObject().value("data_data_data"));
        if (rawData.contains("http", Qt::CaseInsensitive)) return "Discovery (HTTP)";
    }

    // 兜底结论
    if (layers.contains("tcp")) return "TCP Data";
    if (layers.contains("udp")) return "UDP Payload";
    return "Data Payload";
}

// 缓存最近 2000 个包的智能摘要，供列表模型跨文件使用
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
    , m_useBackendTruth(false)
    , m_lastBackendDataTime(0)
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

    m_targetBatchInterval = 200;
    if (m_tshark) m_tshark->setBatchInterval(m_targetBatchInterval);
    m_batchElapsedTimer.start();

    // 关键修复：setupUi() 阶段 setupDeepDiagnosisArea() 可能已创建 m_packetTableView，
    // 但当时 m_expertModel 尚未 new，导致 View 绑定了空 model。这里必须重绑一次。
    if (m_packetTableView) {
        m_packetTableView->setModel(m_expertModel);

        // 关键修复：在 setModel 之后再设置 Header 样式和列宽，防止 ASSERT "visual != -1"
        auto* header = m_packetTableView->horizontalHeader();
        if (header && m_expertModel->columnCount() >= 7) {
            for (int c = 0; c < 7; ++c)
                header->setSectionResizeMode(c, QHeaderView::Interactive);
                
            header->resizeSection(0, 60);
            header->resizeSection(1, 90);
            header->resizeSection(2, 130);
            header->resizeSection(3, 130);
            header->resizeSection(4, 70);
            header->resizeSection(5, 60);
            header->resizeSection(6, 600);
        }
        // Selection -> request detail (强制同步：无论是否冻结，手动选择必须触发详情更新)
        if (m_packetTableView->selectionModel()) {
            connect(m_packetTableView->selectionModel(), &QItemSelectionModel::currentRowChanged,
                    this, [this](const QModelIndex& current, const QModelIndex&) {
                if (current.isValid() && m_expertModel) {
                    // 极致加固：直接从表格的第一列读取显示的 FrameNumber 文本
                    // 这样可以完全绕过“冻结”导致的视觉行与底层索引错位问题
                    bool ok;
                    uint64_t frameId = m_expertModel->data(m_expertModel->index(current.row(), 0)).toULongLong(&ok);
                    if (!ok || frameId == 0) return;

                    s_lastSelectedFrameForInfo = frameId;
                    
                    // 1. 同步清理旧视图，避免残留
                    m_protocolTree->clear();
                    m_hexView->clear();
                    
                    // 2. 优先尝试本地 TShark 详情缓存 (M4.2 核心优化)
                    if (m_tsharkDetailCache.contains(frameId)) {
                        m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): 来自本地实时引擎").arg(frameId));
                        QJsonDocument doc(m_tsharkDetailCache.value(frameId));
                        renderDetailTree(frameId, doc.toJson(QJsonDocument::Indented));
                        return;
                    }

                    // 3. 缓存未命中，再发起异步远程请求 (Probe)
                    m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): 正在向后端请求详情...").arg(frameId));
                    m_lastRequestedDetailFrame = frameId; 
                    if (m_probeClient) {
                        m_probeClient->requestPacketDetail(frameId);
                    }
                }
            });
        }

        // packetsUpdated -> 冻结/滚动/饼图/抖动
        connect(m_expertModel, &ExpertTableModel::packetsUpdated, this, [this]() {
            if (!m_packetManager || !m_packetCountLabel) return;
            int total = m_packetManager->count();
            m_packetCountLabel->setText(QString("报文总数: %1").arg(total));

            // 冻结：停止一切 UI 刷新（不受降频影响，立即生效）
            if (m_freezeBtn && m_freezeBtn->isChecked()) return;

            m_batchElapsedTimer.restart();

            // 自动滚动（每次都执行，不受降频影响）
            if (m_autoScrollBtn && m_autoScrollBtn->isChecked()) {
                QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
            }

            // 降频 500ms（只影响统计计算，不影响滚动和冻结）
            if (!m_lastStatTimer.isValid()) m_lastStatTimer.start();
            if (m_lastStatTimer.elapsed() < 500) return;
            m_lastStatTimer.restart();

            // 前端协议统计（仅作为本地捕获或 Fallback 模式使用）
            // 如果最近收到了探针的 summary，这里可以跳过计算以节省性能
            if (m_probeClient && m_probeClient->isConnected()) {
                // 如果是连接状态，由 summaryReceived 驱动更新，此处直接跳过
                // 但如果是冻结状态下解冻，可以执行一次
            } else {
                QMap<QString, double> stats;
                int startIdx = qMax(0, total - 1000);
                for (int i = startIdx; i < total; ++i) {
                    auto pkt = m_packetManager->getAt(i);
                    stats[pkt.protocol] = stats.value(pkt.protocol, 0.0) + 1.0;
                }
                
                // 补齐已经发现但当前 1000 个包中没有出现的协议，设为 0%
                for (const QString& proto : m_discoveredProtocols) {
                    if (!stats.contains(proto)) {
                        stats[proto] = 0.0;
                    }
                }

                if (m_protocolPieWidget) m_protocolPieWidget->setData(stats);
            }
        });

        // 冻结按钮 -> 控制 Model 的 frozen 状态
        if (m_freezeBtn) {
            connect(m_freezeBtn, &QPushButton::toggled, this, [this](bool checked) {
                if (m_expertModel) {
                    m_expertModel->setFrozen(checked);
                }
                if (!checked) {
                    // 解冻：强制刷新到最新数据 + 滚动到底部
                    if (m_expertModel) {
                        m_expertModel->forceRefresh();
                    }
                    if (m_packetTableView) {
                        QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
                    }
                    // 同时刷新饼图统计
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
        ModernMessageDialog::showError(this, "TShark 分析错误", error);
    });

    // Probe/Linkage client (必须在 connect 之前创建！)
    m_probeClient = new ProbeClient(this);
    m_probeReconnectTimer = new QTimer(this);
    m_probeReconnectTimer->setInterval(3000);
    connect(m_probeReconnectTimer, &QTimer::timeout, this, &RTSPAnalysisPage::onAutoReconnectTick);

    connect(m_probeClient, &ProbeClient::connectionStatusChanged, this, &RTSPAnalysisPage::onProbeConnectionChanged);
    connect(m_probeClient, &ProbeClient::summaryReceived, this, &RTSPAnalysisPage::onProbeSummaryReceived);
    connect(m_probeClient, &ProbeClient::logMessage, this, &RTSPAnalysisPage::onProbeLogMessage);
    // 统一信号绑定：通过 reconnectProbeSignals() 集中管理数据信号
    // (包含 V3.0 全覆盖 Payload 提取引擎 + 8 层 JSON 防御)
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
        QString icon = (anomaly.severity == "error") ? "❌" : "⚠️";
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
                m_analyzer->updateSDPInfo(sdpInfo); // This emits sdpParsed → onSdpParsed → updateSDPTranslation + updateScores
            }
        });
    }
    qDebug() << "[RTSPAnalysisPage] Constructor complete";
}

RTSPAnalysisPage::~RTSPAnalysisPage()
{
    qDebug() << "[RTSPAnalysisPage] Destructor called, cleaning up threads...";
    
    if (m_analyzer) {
        m_analyzer->stopAnalysis();
        if (!m_analyzer->wait(2000)) {
            qDebug() << "[RTSPAnalysisPage] Analyzer thread wait timeout, terminating...";
            m_analyzer->terminate();
            m_analyzer->wait();
        }
    }
    
    if (m_tshark) {
        m_tshark->stopCapture();
        // TSharkProcess likely handles its own internal cleanup/wait
    }

    if (m_probeReconnectTimer) {
        m_probeReconnectTimer->stop();
    }
    
    qDebug() << "[RTSPAnalysisPage] Destructor complete";
}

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
    qDebug() << "[RTSPAnalysisPage] ===== 开始分析按钮被点击 =====";
    if (m_probeLogView) m_probeLogView->append("[USER] 点击开始分析");

    // 自动开启探针联动：用户不需要手动点“开启联动”
    if (m_probeLinkageToggle && !m_probeLinkageToggle->isChecked()) {
        if (m_probeLogView) m_probeLogView->append("[AUTO] 未开启联动，已自动开启 Probe 联动并尝试自启动后端...");
        m_probeLinkageToggle->setChecked(true); // will trigger onToggleProbeLinkage(true)
    }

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
    qDebug() << "[RTSPAnalysisPage] 输入的RTSP URL:" << url;

    if (url.isEmpty()) {
        qDebug() << "[RTSPAnalysisPage] URL为空，显示警告对话框";
        ModernMessageDialog::showWarning(this, "提示", "请输入RTSP流地址");
        return;
    }

    if (m_isAnalyzing || m_playButton->isEnabled() == false) {
        qDebug() << "[RTSPAnalysisPage] 正在分析或重置中，执行强力物理清理";
        
        // 1. 禁用按钮，防止连点导致信号重入
        m_playButton->setEnabled(false);
        m_playButton->setText("正在重置...");

        // 2. 核心加固：立即断开所有可能引起 UI 模型崩溃的异步数据信号
        disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, nullptr, nullptr);
        disconnect(m_probeClient, &ProbeClient::packetDetailReceived, nullptr, nullptr);
        disconnect(m_probeClient, &ProbeClient::summaryReceived, nullptr, nullptr);

        // 3. 停止本地分析和视频组件
        m_analyzer->stopAnalysis();
        m_videoWidget->stop();

        // 4. 发送强制重置指令
        if (m_probeClient && m_probeClient->isConnected()) {
            m_probeClient->sendResetCapture();
        }

        // 延迟 500ms 等待后端清理完成并清空本地模型，再恢复信号连接
        QTimer::singleShot(500, this, [this, url]() {
            // 彻底清空旧模型数据，防止索引错位
            if (m_packetManager) m_packetManager->clear();
            m_tsharkDetailCache.clear(); // 物理重置详情缓存
            if (m_expertModel) {
                m_expertModel->setFilter("", "", ""); 
                // 内部已含清空逻辑
            }
            
            // 重新绑定信号（此时环境已洁净）
            reconnectProbeSignals();
            
            // 序号对齐：当重新开始分析时，确保重置全局序号，并开启强制重写
            if (m_packetManager) {
                m_packetManager->resetSequence(0);
                m_packetManager->setForceOverwriteSequence(true);
            }
            
            // 继续执行正常的播放流程
            proceedWithPlay(url);
        });
        return;
    }

    proceedWithPlay(url);
}

void RTSPAnalysisPage::renderDetailTree(uint64_t frameId, const QString& json)
{
    if (!m_protocolTree || !m_hexView) return;

    // 1. 同步清理
    m_protocolTree->clear();
    m_hexView->clear();

    // 稳健性内核：JSON 碎纸机 V4.5 (智能正则翻译 + 序号强制覆盖)
    QString cleanJson = json;
    cleanJson.remove(QChar('\0'));
    cleanJson = cleanJson.trimmed();
    
    // 正则翻译引擎：剥离所有前缀，例如 eth_eth_src_resolved -> Source MAC
    auto getDisplayName = [](const QString& key) -> QString {
        static QMap<QString, QString> dict = {
            {"method", "Request Method"}, {"status_code", "Status Code"},
            {"seq", "RTP Sequence"}, {"timestamp", "RTP Timestamp"},
            {"ssrc", "SSRC Identifier"}, {"payload", "Payload Type"},
            {"marker", "Marker Bit"}, {"subprotocol", "RTCP Type"},
            {"src", "Source IP"}, {"dst", "Destination IP"},
            {"addr", "MAC Address"}, {"src_resolved", "Source MAC"},
            {"dst_resolved", "Destination MAC"}, {"time_relative", "Relative Time"},
            {"len", "Frame Length (Bytes)"}, {"srcport", "Source Port"},
            {"dstport", "Destination Port"}, {"flags_str", "TCP Flags"}
        };
        
        // 1. 提取核心 Key：取最后一个下划线或点号之后的段落，或者最后两段
        // 例如：rtp_rtp_ssrc -> ssrc
        QString coreKey = key;
        if (key.contains('_')) coreKey = key.split('_').last();
        else if (key.contains('.')) coreKey = key.split('.').last();
        
        if (dict.contains(coreKey)) return dict.value(coreKey);
        
        // 2. 尝试提取倒数两段（针对 src_resolved 这种）
        QStringList parts = key.split(QRegularExpression("[\\._]"));
        if (parts.size() >= 2) {
            QString lastTwo = parts.at(parts.size()-2) + "_" + parts.last();
            if (dict.contains(lastTwo)) return dict.value(lastTwo);
        }
        
        return key;
    };

    auto repairMangledJson = [](QString input) -> QString {
        if (!input.startsWith('{')) {
            int firstBrace = input.indexOf('{');
            if (firstBrace > 0) input = input.mid(firstBrace);
            else if (input.contains(":")) input = "{\"mangled_root\":{" + input + "}}";
        }
        // 自动闭合括号逻辑
        int braceDepth = input.count('{') - input.count('}');
        int bracketDepth = input.count('[') - input.count(']');
        while (bracketDepth-- > 0) input += "]";
        while (braceDepth-- > 0) input += "}";
        return input;
    };

    QJsonDocument doc = QJsonDocument::fromJson(cleanJson.toUtf8());
    bool wasTruncated = false;
    if (doc.isNull()) {
        wasTruncated = true;
        cleanJson = repairMangledJson(cleanJson);
        doc = QJsonDocument::fromJson(cleanJson.toUtf8());
    }

    if (doc.isNull()) {
        m_protocolTree->setHeaderLabel(QString(" 协议详情 (Frame %1): ⚠️ 数据损毁").arg(frameId));
        return;
    }

    QJsonObject root = doc.object();
    QJsonObject layers = root.contains("layers") ? root.value("layers").toObject() : root;
    
    // 强制序号对齐：用前端分配的序号覆盖 JSON 里的原始序号，解决 UI 上的视觉不一致
    m_protocolTree->setHeaderLabel(QString(" 协议层级分层 (No. %1): %2").arg(frameId).arg(extractSummaryFromJson(layers)));

    // 3. 呈现效果基线：逐级剥茧渲染
    auto renderLevel = [&](auto self, QTreeWidgetItem* prnt, const QJsonObject& o) -> void {
        for (auto it = o.begin(); it != o.end(); ++it) {
            QString key = it.key();
            if (key == "hex" || key == "frame_raw") continue;
            
            QTreeWidgetItem* item = new QTreeWidgetItem(prnt);
            QString translated = getDisplayName(key); // 使用新的显示名称翻译引擎
            
            if (it.value().isObject()) {
                item->setText(0, translated);
                item->setForeground(0, QColor("#007AFF")); // 基线蓝色标识层级
                self(self, item, it.value().toObject());
            } else if (it.value().isArray()) {
                QJsonArray arr = it.value().toArray();
                QString val = arr.isEmpty() ? "" : arr.first().toVariant().toString();
                item->setText(0, QString("%1: %2").arg(translated, val));
            } else {
                item->setText(0, QString("%1: %2").arg(translated, it.value().toVariant().toString()));
            }

            // [NEW] Deep Analysis for H.264 SPS (Enhanced Sniffing)
            bool isSpsType = false;
            QString rawSpsData;

            // Path A: TShark already identified H.264 layers
            if (key.contains("h264_h264_nal_unit_type") || key.contains("nal_unit_type")) {
                QString typeVal = it.value().isString() ? it.value().toString() : it.value().toVariant().toString();
                if (typeVal == "7") {
                    isSpsType = true;
                    if (o.contains("h264_h264_rbsp")) rawSpsData = o.value("h264_h264_rbsp").toVariant().toString();
                    else if (o.contains("h264_rbsp")) rawSpsData = o.value("h264_rbsp").toVariant().toString();
                }
            }
            
            // Path B: TShark only identified RTP, manual sniff the first byte of payload
            if (!isSpsType && (key == "rtp" || key.contains("rtp_raw"))) {
                 QString rtpRaw = it.value().isString() ? it.value().toString() : it.value().toVariant().toString();
                 if (rtpRaw.length() > 24) { // RTP Header is 12 bytes (24 hex chars)
                     QString payloadStart = rtpRaw.mid(24, 2); 
                     bool ok;
                     int firstByte = payloadStart.toInt(&ok, 16);
                     if (ok && (firstByte & 0x1F) == 7) { // NAL Type 7 = SPS
                         isSpsType = true;
                         rawSpsData = rtpRaw.mid(24);
                     }
                 }
            }

            if (isSpsType && !rawSpsData.isEmpty()) {
                QByteArray rawBytes = QByteArray::fromHex(rawSpsData.toUtf8().replace(":", ""));
                MediaStreamInfo spsInfo = NALUParser::parseSPS(rawBytes);
                
                if (spsInfo.width > 0) {
                    QTreeWidgetItem* deepItem = new QTreeWidgetItem(prnt);
                    deepItem->setText(0, "✨ SPS Semantic Analysis (Deep)");
                    deepItem->setForeground(0, QColor("#D4AF37")); // Golden color
                    deepItem->setBackground(0, QBrush(QColor("#FFF9E6")));
                    
                    new QTreeWidgetItem(deepItem, {QString("Profile: %1").arg(spsInfo.profile)});
                    new QTreeWidgetItem(deepItem, {QString("Level: %1").arg(spsInfo.level)});
                    new QTreeWidgetItem(deepItem, {QString("Resolution: %1x%2").arg(spsInfo.width).arg(spsInfo.height)});
                    
                    QMapIterator<QString, QString> extraIt(spsInfo.extra);
                    while (extraIt.hasNext()) {
                        extraIt.next();
                        new QTreeWidgetItem(deepItem, {QString("%1: %2").arg(extraIt.key(), extraIt.value())});
                    }
                    deepItem->setExpanded(true);
                }
            }
        }
    };

    renderLevel(renderLevel, m_protocolTree->invisibleRootItem(), layers);
    m_protocolTree->expandAll();

    // 4. 十六进制实时联动 (神还原效果)
    if (layers.contains("frame_raw") || layers.contains("data")) {
        QString hex = layers.value("frame_raw").toString();
        if (hex.isEmpty()) hex = layers.value("data").toObject().value("data_data_data").toString();
        
        QString formatted;
        for (int i = 0; i < hex.length(); i += 2) {
            formatted += hex.mid(i, 2) + " ";
            if ((i + 2) % 32 == 0) formatted += "\n";
        }
        m_hexView->setPlainText(formatted.trimmed());
    }
}

void RTSPAnalysisPage::reconnectProbeSignals()
{
    // 1. 彻底断开旧连接
    if (m_probeClient) {
        disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, nullptr, nullptr);
        disconnect(m_probeClient, &ProbeClient::packetDetailReceived, nullptr, nullptr);
        disconnect(m_probeClient, &ProbeClient::summaryReceived, nullptr, nullptr);
    }
    if (m_tshark) {
        disconnect(m_tshark, &TSharkProcess::packetsReceivedBatch, nullptr, nullptr);
    }

    // 2. [核心] 大一统数据流水线：TShark -> 列表 + 泳道图 + 统计
    if (m_tshark) {
        connect(m_tshark, &TSharkProcess::packetsReceivedBatch, this, [this](const QVector<nccs::TSharkPacket>& packets) {
            if (!m_packetManager) return;
            for (const auto& pkt : packets) {
                // A. 专家分析列表摘要
                nccs::PacketSummary summary;
                summary.frameNumber = m_packetManager->getNextSequence();
                summary.timestamp = pkt.relativeTime;
                
                // 协议归一化
                QString fullProto = pkt.protocol.toLower();
                if (fullProto.contains("rtp")) summary.protocol = "RTP";
                else if (fullProto.contains("rtcp")) summary.protocol = "RTCP";
                else if (fullProto.contains("rtsp")) summary.protocol = "RTSP";
                else if (fullProto.contains("sdp")) summary.protocol = "SDP";
                else summary.protocol = pkt.protocol.split(':').last().toUpper();

                summary.srcIp = pkt.source;
                summary.dstIp = pkt.destination;
                summary.length = pkt.length;
                summary.info = pkt.info;

                // B. [关键] SPS/PPS 自动识别与统计对齐
                if (pkt.hasRtp) {
                    NALUInfo nalu;
                    nalu.timestampMs = static_cast<qint64>(pkt.relativeTime * 1000);
                    nalu.size = pkt.length;
                    
                    int typeVal = 0;
                    if (pkt.rawDetails.contains("h264_h264_nal_unit_type")) {
                        typeVal = pkt.rawDetails.value("h264_h264_nal_unit_type").toVariant().toInt();
                    } else if (pkt.info.contains("SPS")) {
                        typeVal = 7;
                    } else if (pkt.info.contains("PPS")) {
                        typeVal = 8;
                    }

                    if (typeVal == 7) nalu.type = NALUType::SPS;
                    else if (typeVal == 8) nalu.type = NALUType::PPS;
                    else if (typeVal == 5) nalu.type = NALUType::IDR;
                    else nalu.type = NALUType::Slice;

                    onNaluCaptured(nalu); // 物理驱动泳道图和统计
                }

                // C. 详情缓存
                if (m_tsharkDetailCache.size() > 5000) m_tsharkDetailCache.remove(m_tsharkDetailCache.firstKey());
                m_tsharkDetailCache.insert(summary.frameNumber, pkt.rawDetails);

                m_packetManager->addPacket(summary);
                m_discoveredProtocols.insert(summary.protocol);
            }
        });
    }

    // 3. 探针数据连接 (如有)
    if (m_probeClient) {
        connect(m_probeClient, &ProbeClient::packetSummaryReceived, this, [this](nccs::PacketSummary pkt) {
            if (m_packetManager) {
                // 如果是后端推送的包，已经带了序号归一化逻辑，但为了安全这里可以再次确认
                if (pkt.frameNumber == 0) pkt.frameNumber = m_packetManager->getNextSequence();
                m_packetManager->addPacket(pkt);
                m_discoveredProtocols.insert(pkt.protocol);
            }
        });
        connect(m_probeClient, &ProbeClient::packetDetailReceived, this, [this](uint64_t frameId, const QString& json) {
            if (frameId == m_lastRequestedDetailFrame) renderDetailTree(frameId, json);
        });
        connect(m_probeClient, &ProbeClient::summaryReceived, this, [this](const nccs::ProbeSummary& summary) {
            onProbeSummaryReceived(summary);
            
            // 重要：优先使用探针推送的真实协议占比数据更新饼图
            if (!summary.protocolDistribution.isEmpty()) {
                // 修复：如果处于冻结状态，不更新 UI
                if (m_freezeBtn && m_freezeBtn->isChecked()) return;

                if (m_protocolPieWidget) m_protocolPieWidget->setData(summary.protocolDistribution);
                // 同步更新已发现的协议列表
                for (const QString& proto : summary.protocolDistribution.keys()) {
                    m_discoveredProtocols.insert(proto);
                }
            }
        });
    }
}

void RTSPAnalysisPage::proceedWithPlay(const QString& url)
{
    if (m_probeLogView) m_probeLogView->append(QString("[INFO] 正在准备播放环境: %1").arg(url));
    // 恢复按钮状态
    m_playButton->setEnabled(true);
    m_playButton->setText("开始分析");

    // Mode A: Gate Control (硬门槛阻断)
    auto envStatus = EnvironmentChecker::checkAll();
    if (m_probeLogView) m_probeLogView->append("[SYS] 执行 Gate Control 物理诊断...");
    QStringList gateErrors;
    if (!envStatus.isAdmin) gateErrors << "Admin Gate: 请以管理员权限运行程序以开启抓包模式。";
    if (!envStatus.tsharkAvailable) gateErrors << "TShark Path Gate: 未检测到 TShark，请安装 Wireshark 并确保路径正确。";
    if (!envStatus.npcapAvailable) gateErrors << "Interface Gate: 未检测到 Npcap 驱动，无法执行底层抓包。";

    if (!gateErrors.isEmpty()) {
        ModernMessageDialog::showError(this, "Gate Control 拦截", 
            "当前环境未通过物理诊断门槛，无法进入深度诊断模式：\n\n" + gateErrors.join("\n"));
        return;
    }

    // RTP Decode Gate (模拟 1s 探测，可选，此处先执行基础启动)
    
    // Reset UI
    qDebug() << "[RTSPAnalysisPage] Proceeding with play for:" << url;
    m_signalingTable->setRowCount(0);
    m_sdpTranslationText->clear();
    m_statusLabel->setText(QString("Connecting to: %1").arg(url));

    // Start analysis
    m_analyzer->startAnalysis(url);

    // [NEW] Dynamic RTP Port Discovery & TShark Injection
    int targetRtpPort = 0;
    connect(m_analyzer, &RTSPAnalyzerThread::rtpPortDiscovered, this, [this, url, ifaceName = QString()](int port) {
        if (port > 0 && m_tshark && !m_tshark->isRunning()) {
            QString host = QUrl(url).host();
            QString iface = m_tshark->detectInterfaceForHost(host);
            if (!iface.isEmpty()) {
                m_tshark->startLiveCapture(iface, "", "", port);
                if (m_probeLogView) m_probeLogView->append(QString("[TShark] 检测到 RTP 端口 %1，动态注入抓包引擎").arg(port));
            }
        }
    }, Qt::SingleShotConnection);

    // Auto-linkage
    if (m_probeClient && m_probeClient->isConnected() && m_probeLinkageToggle->isChecked()) {
        m_probeClient->sendStartCapture(url);
    }

    // 数据源整合：手动控制，不再自动启动本地 TShark 实例
    // 以便观察独立的后探针进程 (RTSP-Analyzer-Probe) 的联动效果
    /*
    if (m_tshark) {
        auto envStatus = EnvironmentChecker::checkAll();
        if (envStatus.tsharkAvailable) {
            m_tshark->setTSharkPath(envStatus.tsharkPath);
            m_tshark->cacheInterfaceList();
            QString iface = m_tshark->detectInterfaceForHost(QUrl(url).host());
            if (!iface.isEmpty()) {
                m_tshark->startLiveCapture(iface, "port 554 or udp");
                qDebug() << "[RTSPAnalysisPage] TShark live capture started on interface" << iface;
            } else {
                qDebug() << "[RTSPAnalysisPage] TShark: no matching interface for target, skipping live capture";
            }
        }
    }
    */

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

    // 停止 TShark 实时抓包
    if (m_tshark && m_tshark->isRunning()) {
        m_tshark->stopCapture();
        qDebug() << "[RTSPAnalysisPage] TShark live capture stopped";
    }

    // Auto-stop Probe capture if enabled
    if (m_probeClient && m_probeClient->isConnected() && m_probeLinkageToggle && m_probeLinkageToggle->isChecked()) {
        m_probeClient->sendStopCapture();
        if (m_probeLogView) {
            m_probeLogView->append("[AUTO] 停止探针联动抓包");
        }
    }

    m_playButton->setEnabled(true);
    m_isAnalyzing = false;
    m_statusLabel->setText("已暂停");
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
    if (m_probeLogView) m_probeLogView->append("[INFO] 已成功解析 SDP 信息");
    updateSDPTranslation(sdpInfo);
    updateScores();
}

void RTSPAnalysisPage::onRtpStatsUpdated(const RTPStats& stats)
{
    // [Dual-Track Architecture: Shadow Signal]
    // 1. Check if Backend Truth is active and healthy
    bool backendHealthy = (m_useBackendTruth && m_probeClient && m_probeClient->isConnected());
    
    // Auto-fallback if backend data is stale (> 3s)
    if (backendHealthy && m_lastBackendDataTime > 0) {
        if (QDateTime::currentMSecsSinceEpoch() - m_lastBackendDataTime > 3000) {
            backendHealthy = false;
            if (m_probeLogView) m_probeLogView->append("[WARN] 探针数据超时，自动回退到影子信号 (Shadow Signal)");
            qDebug() << "[RTSPAnalysisPage] Backend stale, falling back to Shadow Signal";
        }
    }

    if (backendHealthy) {
        // Validation: If FFmpeg sees data but Backend is 0, log potential protocol desync
        if (stats.bitrateKbps > 10 && m_ppsValLabel && m_ppsValLabel->text() == "0") {
            if (m_probeLogView) m_probeLogView->append("[⚠️ 协议失焦] 检测到视频流，但网络引擎无法识别 RTP 格式");
            qDebug() << "[RTSPAnalysisPage] Protocol desync detected: FFmpeg active but Backend silent";
        }
        return; // Prioritize Backend Truth
    }

    // 2. Fallback / Standard mode: Use FFmpeg logic signal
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

    // Save QoS sample for scoring
    m_qosSamples.append(enrichedStats);
    if (m_qosSamples.size() > 100) m_qosSamples.removeFirst();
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
        QString("GOP 健康度: %1% | 帧数: %2 | 时长: %3ms")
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
    
    m_metadataLabel->setText("流格式详情: " + info);

    // Update Live Fingerprint in SDP View
    if (m_liveFingerprintText) {
        QString fingerprint = QString("=== Live H.264 SPS Analysis ===\n\n"
                                      "Time: %1\n"
                                      "Codec: %2\n"
                                      "Resolution: %3 x %4\n"
                                      "Profile ID: %5\n"
                                      "Level: %6\n\n"
                                      "--- Deep Parameters ---\n")
                .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"))
                .arg(metadata.codec)
                .arg(metadata.width)
                .arg(metadata.height)
                .arg(metadata.profile)
                .arg(metadata.level > 0 ? QString::number(metadata.level / 10.0, 'f', 1) : "Unknown");
        
        // Append all extra params
        QMapIterator<QString, QString> i(metadata.extra);
        while (i.hasNext()) {
            i.next();
            fingerprint += QString("%1: %2\n").arg(i.key()).arg(i.value());
        }
        
        m_liveFingerprintText->setText(fingerprint);
    }
}

void RTSPAnalysisPage::updateLossLabels(const RTPStats& stats)
{
    if (!m_lossDetailsLabel) return;

    double netLossRate = (stats.totalPackets > 0) ? (stats.lostPackets * 100.0 / stats.totalPackets) : 0.0;
    double appLossRate = (stats.appTotalFramesExpected > 0) ? (stats.appLostFrames * 100.0 / stats.appTotalFramesExpected) : 0.0;

    QString info = QString("<b>网络丢包 (RTP)</b>: %1% (%2/%3) | <b>逻辑丢帧 (App)</b>: %4% (%5/%6)")
        .arg(netLossRate, 0, 'f', 2)
        .arg(stats.lostPackets)
        .arg(stats.totalPackets)
        .arg(appLossRate, 0, 'f', 2)
        .arg(stats.appLostFrames)
        .arg(stats.appTotalFramesExpected);
    
    m_lossDetailsLabel->setText("传输质量: " + info);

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
    m_statusLabel->setText(QString("错误: %1").arg(error));
    ModernMessageDialog::showError(this, "分析错误", error);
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

    // Method/Status — for responses (method empty), show "statusCode statusText"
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

    // Headers - 改进显示格式
    QString headersStr;
    for (auto it = record.headers.begin(); it != record.headers.end(); ++it) {
        if (!headersStr.isEmpty()) headersStr += " | ";
        headersStr += it.key() + "=" + it.value();
    }
    auto* headersItem = new QTableWidgetItem(headersStr);
    headersItem->setToolTip(headersStr);  // 完整信息在tooltip中
    m_signalingTable->setItem(row, 5, headersItem);

    // 自动滚动到最新行
    m_signalingTable->scrollToItem(m_signalingTable->item(row, 0), QAbstractItemView::EnsureVisible);
    m_signalingTable->update();
    m_signalingTable->viewport()->update();
}

void RTSPAnalysisPage::updateSDPTranslation(const SDPInfo& sdpInfo)
{
    SDPTranslator translator;
    QString translation = translator.translate(sdpInfo);

    // 如果有原始行数据，也附加上去
    if (!sdpInfo.rawLines.isEmpty()) {
        translation += "\n\n=== 原始SDP数据 ===\n";
        translation += sdpInfo.rawLines.join("\n");
    }

    m_sdpTranslationText->setText(translation);
    qDebug() << "[RTSPAnalysisPage] SDP text set, length:" << translation.length() << "widget visible:" << m_sdpTranslationText->isVisible() << "size:" << m_sdpTranslationText->size();
    m_sdpTranslationText->update();
}

void RTSPAnalysisPage::updateQoSDisplay(const RTPStats& stats)
{
    // 获取相对时间（秒）
    static qint64 startTime = QDateTime::currentMSecsSinceEpoch();
    double currentTime = (QDateTime::currentMSecsSinceEpoch() - startTime) / 1000.0;
    
    // 更新状态栏简要显示 - VLC style: 已解复用/已解码/丢失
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
        qosStatus = QString("已解复用: %1 | 已解码: %2 | 丢失: %3 (%4%) | 抖动: %5ms")
            .arg(playerStats.packetsReceived)
            .arg(playerStats.frameCount)
            .arg(playerStats.packetsLost)
            .arg(QString::number(demuxLossRate, 'f', 2))
            .arg(QString::number(stats.jitterMs, 'f', 1));
    } else {
        qosStatus = QString("应用层丢包: %1% | 抖动: %2ms | 帧数: %3")
            .arg(QString::number(lossRate, 'f', 2))
            .arg(QString::number(stats.jitterMs, 'f', 1))
            .arg(stats.totalPackets);
    }
    m_statusLabel->setText(qosStatus);
    
    // 1. 更新丢包率图表
    if (m_lossGraph && m_lossChart) {
        m_lossGraph->addData(currentTime, lossRate);
        m_lossChart->xAxis->setRange(currentTime, 60, Qt::AlignRight);
        m_lossChart->yAxis->rescale();
        if (m_lossChart->yAxis->range().upper < 5) m_lossChart->yAxis->setRangeUpper(5);
        m_lossChart->replot();
    }
    
    // 2. 更新比特率图表
    if (m_bitrateGraph && m_bitrateChart) {
        m_bitrateGraph->addData(currentTime, stats.bitrateKbps);
        m_bitrateChart->xAxis->setRange(currentTime, 60, Qt::AlignRight);
        m_bitrateChart->yAxis->rescale();
        if (m_bitrateChart->yAxis->range().upper < 1000) m_bitrateChart->yAxis->setRangeUpper(2000);
        m_bitrateChart->replot();
    }
    
    // 3. 更新抖动图表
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
        script += "    Note over Client,Server: 等待捕获信令...\n";
    }
    
    return script;
}

void RTSPAnalysisPage::onExportJson()
{
    try {
        if (!m_isAnalyzing) {
            ModernMessageDialog::showWarning(this, "导出JSON", "请先开始分析后再导出报告");
            return;
        }
        
        // Get file path from user
        QString filePath = QFileDialog::getSaveFileName(
            this,
            "导出JSON分析报告",
            QString("rtsp_analysis_%1.json").arg(QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss")),
            "JSON文件 (*.json)"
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
        
        // Get NALU records and protocol distribution
        QVector<NALUInfo> naluRecords = m_analyzer->getNaluRecords();
        QMap<QString, double> protocolDistribution;
        if (m_packetManager) {
            int total = static_cast<int>(m_packetManager->count());
            int startIdx = qMax(0, total - 1000);
            for (int i = startIdx; i < total; ++i) {
                auto pkt = m_packetManager->getAt(i);
                protocolDistribution[pkt.protocol] = protocolDistribution.value(pkt.protocol, 0.0) + 1.0;
            }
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
            naluRecords,
            protocolDistribution,
            codecScore
        );
        
        if (jsonContent.isEmpty()) {
            ModernMessageDialog::showError(this, "导出失败", "生成JSON内容失败");
            return;
        }
        
        // Save to file
        if (exporter.saveToFile(filePath, jsonContent)) {
            ModernMessageDialog::showInfo(this, "导出成功", 
                QString("JSON分析报告已成功导出到:\n%1\n\n文件大小: %2 字节")
                .arg(filePath, QString::number(jsonContent.length())));
        } else {
            ModernMessageDialog::showError(this, "导出失败", 
                QString("导出JSON报告时发生错误:\n%1").arg(exporter.getLastError()));
        }
    } catch (const std::exception& e) {
        ModernMessageDialog::showError(this, "导出异常", 
            QString("导出过程中发生异常:\n%1").arg(e.what()));
    } catch (...) {
        ModernMessageDialog::showError(this, "导出异常", "导出过程中发生未知异常");
    }
}

void RTSPAnalysisPage::onExportMarkdown()
{
    try {
        if (!m_isAnalyzing) {
            ModernMessageDialog::showWarning(this, "导出Markdown", "请先开始分析后再导出报告");
            return;
        }
        
        // Get file path from user
        QString filePath = QFileDialog::getSaveFileName(
            this,
            "导出Markdown分析报告",
            QString("rtsp_analysis_%1.md").arg(QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss")),
            "Markdown文件 (*.md)"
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
        
        // Get protocol distribution
        QMap<QString, double> protocolDistribution;
        if (m_packetManager) {
            int total = static_cast<int>(m_packetManager->count());
            int startIdx = qMax(0, total - 1000);
            for (int i = startIdx; i < total; ++i) {
                auto pkt = m_packetManager->getAt(i);
                protocolDistribution[pkt.protocol] = protocolDistribution.value(pkt.protocol, 0.0) + 1.0;
            }
        }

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
            protocolDistribution,
            codecScore
        );
        
        if (mdContent.isEmpty()) {
            ModernMessageDialog::showError(this, "导出失败", "生成Markdown内容失败");
            return;
        }
        
        // Save to file
        if (exporter.saveToFile(filePath, mdContent)) {
            ModernMessageDialog::showInfo(this, "导出成功", 
                QString("Markdown分析报告已成功导出到:\n%1\n\n文件大小: %2 字节")
                .arg(filePath, QString::number(mdContent.length())));
        } else {
            ModernMessageDialog::showError(this, "导出失败", 
                QString("导出Markdown报告时发生错误:\n%1").arg(exporter.getLastError()));
        }
    } catch (const std::exception& e) {
        ModernMessageDialog::showError(this, "导出异常", 
            QString("导出过程中发生异常:\n%1").arg(e.what()));
    } catch (...) {
        ModernMessageDialog::showError(this, "导出异常", "导出过程中发生未知异常");
    }
}

void RTSPAnalysisPage::setupUi()
{
    qDebug() << "[RTSPAnalysisPage] Setting up UI - Performing Physical Cleanup";
    
    // 物理级强力清扫：彻底销毁所有已有的子控件，防止旧版本的幽灵组件残留
    QList<QWidget*> legacyWidgets = findChildren<QWidget*>();
    for (QWidget* w : legacyWidgets) {
        // 特别针对可能导致色块的旧状态标签和 Panel
        if (w->objectName().contains("statusLabel", Qt::CaseInsensitive) || 
            w->objectName().contains("envPanel", Qt::CaseInsensitive)) {
            w->setParent(nullptr);
            w->deleteLater();
        }
    }
    
    if (layout()) {
        delete layout();
    }
    
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    setupControlBar();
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
    qDebug() << "[RTSPAnalysisPage] Main splitter added to layout";
    qDebug() << "[RTSPAnalysisPage] UI setup complete";
}

void RTSPAnalysisPage::setupVideoArea()
{
    m_videoContainer = new QGroupBox("视频播放", this);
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

    setupDashboardPage();
    qDebug() << "[RTSPAnalysisPage] Dashboard page widget:" << m_dashboardWidget;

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

    m_analysisTabs->addTab(m_dashboardWidget, "首页仪表盘");
    m_analysisTabs->addTab(m_sequenceDiagramWidget, "序列图");
    m_analysisTabs->addTab(m_signalingViewWidget, "信令记录");
    m_analysisTabs->addTab(m_sdpTranslationWidget, "SDP翻译");
    m_analysisTabs->addTab(m_naluTimelineWidget, "GOP/NALU");
    m_analysisTabs->addTab(m_deepDiagnosisWidget, "深度诊断");
    m_analysisTabs->addTab(m_qosChartsWidget, "QoS图表");
    m_analysisTabs->addTab(m_scoreDashboardWidget, "评估仪表盘");

    // 设置 Tab 图标 (Index 0 Dashboard)
    m_analysisTabs->setTabIcon(0, QIcon(":/icons/dashboard.png")); 

    // Force table refresh when deep diagnosis tab becomes visible
    connect(m_analysisTabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (!m_analysisTabs) return;
        if (m_analysisTabs->tabText(index) != "深度诊断") return;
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
    headers << "时间戳(ms)" << "方向" << "方法/状态" << "状态码" << "延迟(ms)" << "头部信息";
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
    m_signalingTable->setColumnWidth(5, 400);  // Headers - 增加固定宽度
    m_signalingTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Interactive);  // Headers列可调整
    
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
    auto* mainLayout = new QHBoxLayout(m_sdpTranslationWidget);
    mainLayout->setContentsMargins(10, 10, 10, 10);
    mainLayout->setSpacing(15);

    // Left Panel: Original SDP Translation
    auto* leftGroup = new QGroupBox("SDP Session Declaration", m_sdpTranslationWidget);
    auto* leftLayout = new QVBoxLayout(leftGroup);
    m_sdpTranslationText = new QTextEdit(leftGroup);
    m_sdpTranslationText->setReadOnly(true);
    m_sdpTranslationText->setFont(QFont("Consolas", 10));
    m_sdpTranslationText->setStyleSheet(
        "QTextEdit { background-color: #FFFFFF; color: #1A1A1A; border: 1px solid #E5E5E5; border-radius: 4px; padding: 5px; }"
    );
    leftLayout->addWidget(m_sdpTranslationText);
    mainLayout->addWidget(leftGroup, 3);

    // Right Panel: Live SPS Fingerprint
    auto* rightGroup = new QGroupBox("Live SPS Fingerprint (from Bitstream)", m_sdpTranslationWidget);
    auto* rightLayout = new QVBoxLayout(rightGroup);
    m_liveFingerprintText = new QTextEdit(rightGroup);
    m_liveFingerprintText->setReadOnly(true);
    m_liveFingerprintText->setFont(QFont("Consolas", 10));
    m_liveFingerprintText->setStyleSheet(
        "QTextEdit { background-color: #F8F9FA; color: #0066CC; border: 1px solid #E5E5E5; border-radius: 4px; padding: 5px; }"
    );
    m_liveFingerprintText->setPlaceholderText("Waiting for in-stream SPS NALUs...");
    rightLayout->addWidget(m_liveFingerprintText);
    mainLayout->addWidget(rightGroup, 2);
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
        chart->xAxis->setLabel("时间 (s)");
        chart->yAxis->setLabel(yAxisLabel);
        
        auto* graph = chart->addGraph();
        graph->setPen(QPen(color, 2));
        graph->setBrush(QBrush(color.lighter(150)));
        
        chart->xAxis->setRange(0, 60); // 默认显示60秒
        chart->yAxis->setRange(0, 10); // 初始Y轴范围
        
        chart->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
        
        return std::make_pair(chart, graph);
    };
    
    auto lossResult = createChart("应用层丢包率 (%)", "丢包率", QColor(220, 53, 69));
    m_lossChart = lossResult.first;
    m_lossGraph = lossResult.second;
    layout->addWidget(m_lossChart->parentWidget());
    
    auto bitrateResult = createChart("码率波动 (kbps)", "比特率", QColor(13, 110, 253));
    m_bitrateChart = bitrateResult.first;
    m_bitrateGraph = bitrateResult.second;
    layout->addWidget(m_bitrateChart->parentWidget());
    
    auto jitterResult = createChart("抖动分析 (ms)", "抖动", QColor(255, 193, 7));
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
    auto* overallGroup = new QGroupBox("综合评分", m_scoreDashboardWidget);
    auto* overallLayout = new QHBoxLayout(overallGroup);
    
    m_overallScoreLabel = new QLabel("0.0", overallGroup);
    m_overallScoreLabel->setAlignment(Qt::AlignCenter);
    m_overallScoreLabel->setStyleSheet(
        "font-size: 48px; font-weight: bold; color: #0078D4; background: #F0F8FF; "
        "border-radius: 10px; padding: 20px; min-width: 120px;"
    );
    
    m_scoreCategoryLabel = new QLabel("等待分析...", overallGroup);
    m_scoreCategoryLabel->setAlignment(Qt::AlignCenter);
    m_scoreCategoryLabel->setStyleSheet("font-size: 16px; color: #666666; padding: 10px;");
    m_scoreCategoryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    
    overallLayout->addWidget(m_overallScoreLabel);
    overallLayout->addWidget(m_scoreCategoryLabel, 1);
    layout->addWidget(overallGroup);

    // Dual panel: Transport + Codec
    auto* dualRow = new QHBoxLayout();

    auto* transportGroup = new QGroupBox("传输健康度评分", m_scoreDashboardWidget);
    auto* transportLayout = new QVBoxLayout(transportGroup);

    m_transportScoreLabel = new QLabel("平滑度: 0 | 丢包率: 0% | 抖动: 0ms | RTT: 0ms", transportGroup);
    m_transportScoreLabel->setStyleSheet("font-size: 13px; color: #333333; padding: 5px;");
    m_transportScoreLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    transportLayout->addWidget(m_transportScoreLabel);

    m_transportConfidenceLabel = new QLabel("置信度: Level C", transportGroup);
    m_transportConfidenceLabel->setStyleSheet("font-size: 12px; color: #666666; padding: 5px;");
    m_transportConfidenceLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    transportLayout->addWidget(m_transportConfidenceLabel);

    dualRow->addWidget(transportGroup, 1);

    auto* codecGroup = new QGroupBox("码流健康度评分", m_scoreDashboardWidget);
    auto* codecLayout = new QVBoxLayout(codecGroup);
    codecLayout->setSpacing(4);

    // 第一行：主要评分项
    auto* codecRow1 = new QLabel("GOP稳定: -- | I/P比例: --", codecGroup);
    codecRow1->setStyleSheet("font-size: 13px; color: #333333; padding: 2px; font-weight: 500;");
    codecRow1->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_codecScoreLabel = codecRow1; // Keep reference for update
    codecLayout->addWidget(codecRow1);

    // 第二行：次要评分项
    m_codecScoreLabel2 = new QLabel("NALU合规: -- | 时序: --", codecGroup);
    m_codecScoreLabel2->setStyleSheet("font-size: 13px; color: #333333; padding: 2px; font-weight: 500;");
    m_codecScoreLabel2->setTextInteractionFlags(Qt::TextSelectableByMouse);
    codecLayout->addWidget(m_codecScoreLabel2);
    
    m_codecDetailsLabel = new QLabel("等待码流数据...", codecGroup);
    m_codecDetailsLabel->setStyleSheet("font-size: 12px; color: #666666; padding: 5px;");
    m_codecDetailsLabel->setWordWrap(true);
    m_codecDetailsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    codecLayout->addWidget(m_codecDetailsLabel);

    dualRow->addWidget(codecGroup, 1);
    layout->addLayout(dualRow);
    
    // Compliance score section
    auto* complianceGroup = new QGroupBox("协议合规性评分", m_scoreDashboardWidget);
    auto* complianceLayout = new QVBoxLayout(complianceGroup);
    
    m_complianceScoreLabel = new QLabel("RFC合规: 0 | SDP标准: 0 | RTP合规: 0 | 时序正确性: 0 | 错误处理: 0", complianceGroup);
    m_complianceScoreLabel->setStyleSheet("font-size: 13px; color: #333333; padding: 5px;");
    m_complianceScoreLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    complianceLayout->addWidget(m_complianceScoreLabel);
    
    m_complianceDeductionLabel = new QLabel("扣分明细: 暂无数据", complianceGroup);
    m_complianceDeductionLabel->setStyleSheet("font-size: 12px; color: #666666; padding: 5px;");
    m_complianceDeductionLabel->setWordWrap(true);
    m_complianceDeductionLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    complianceLayout->addWidget(m_complianceDeductionLabel);
    
    layout->addWidget(complianceGroup);
    
    // Scoring criteria section (scrollable)
    auto* criteriaGroup = new QGroupBox("评分标准说明", m_scoreDashboardWidget);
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
        "<b>协议合规性评分标准：</b><br><br>"
        "<b>1. RFC 2326 合规性 (权重 30%)</b><br>"
        "- 包含必需方法：OPTIONS (+10分), DESCRIBE (+15分), SETUP (+20分), PLAY (+15分), TEARDOWN (+5分)<br>"
        "- 包含 Session 头 (+20分)<br>"
        "- 包含 CSeq 头 (+25分)<br>"
        "- 状态码有效 (1xx-5xx) (+20分)<br><br>"
        "<b>2. SDP 标准合规性 (权重 20%)</b><br>"
        "- 包含版本字段 v= (+20分)<br>"
        "- 包含源字段 o= (+15分)<br>"
        "- 包含会话名 s= (+10分)<br>"
        "- 包含连接字段 c= (+15分)<br>"
        "- 包含时间字段 t= (+15分)<br>"
        "- 包含媒体字段 m= (+25分)<br>"
        "- 媒体流参数有效 (+10分)<br><br>"
        "<b>3. RTP 合规性 (权重 20%)</b><br>"
        "- 丢包率：0% 无扣分，每1%扣2分<br>"
        "- 乱序率：每1%扣1分<br>"
        "- 抖动：>100ms 开始扣分，每1ms扣0.5分<br>"
        "- RTT：>500ms 开始扣分，每1ms扣0.1分<br><br>"
        "<b>4. 时序正确性 (权重 15%)</b><br>"
        "- 高延迟 (>1000ms) 每次扣5分<br>"
        "- 中延迟 (>500ms) 每次扣2分<br>"
        "- 平均延迟 >200ms 扣10分，>100ms 扣5分<br>"
        "- CSeq 不单调扣5分<br><br>"
        "<b>5. 错误处理 (权重 15%)</b><br>"
        "- 错误率：每1%扣1.5分<br>"
        "- 服务器错误 (5xx) 每次扣5分<br>"
        "- 无错误恢复扣5分",
        criteriaContent
    );
    complianceCriteria->setWordWrap(true);
    complianceCriteria->setStyleSheet("font-size: 12px; color: #333333; background-color: #FFFFFF;");
    complianceCriteria->setTextInteractionFlags(Qt::TextSelectableByMouse);
    criteriaContentLayout->addWidget(complianceCriteria);
    
    // Transport criteria
    auto* transportCriteria = new QLabel(
        "<b><br>传输健康度评分标准：</b><br><br>"
        "<b>1. 平滑度指数</b><br>"
        "- 基于比特率和抖动的稳定性分析<br>"
        "- 系数变异度 (CV) 越低，平滑度越高<br>"
        "- 扣分：CV × 50<br><br>"
        "<b>2. 丢包率</b><br>"
        "- 优秀：≤0.1% (无扣分)<br>"
        "- 良好：≤1% (超出0.1%部分每1%扣10分)<br>"
        "- 可接受：≤3% (超出1%部分每1%扣15分)<br>"
        "- 差：>3% (超出3%部分每1%扣20分)<br><br>"
        "<b>3. 抖动</b><br>"
        "- 优秀：≤10ms (无扣分)<br>"
        "- 良好：≤30ms (超出10ms部分每1ms扣0.5分)<br>"
        "- 可接受：≤50ms (超出30ms部分每1ms扣1分)<br>"
        "- 差：>50ms (超出50ms部分每1ms扣1.5分)<br><br>"
        "<b>4. RTT (往返时延)</b><br>"
        "- 优秀：≤50ms (无扣分)<br>"
        "- 良好：≤100ms (超出50ms部分每1ms扣0.2分)<br>"
        "- 可接受：≤200ms (超出100ms部分每1ms扣0.3分)<br>"
        "- 差：>200ms (超出200ms部分每1ms扣0.5分)<br><br>"
        "<b>5. 综合评分</b><br>"
        "- 综合评分 = (协议合规性 + 传输健康度) / 2<br>"
        "- ≥90分：优秀 (绿色)<br>"
        "- ≥75分：良好 (黄色)<br>"
        "- ≥60分：及格 (黄色)<br>"
        "- <60分：需改进 (红色)<br><br>"
        "<b>6. 置信度等级</b><br>"
        "- Level A：数据充足 (>1000包, ≥10样本)，严格符合 RFC<br>"
        "- Level B：数据一般 (>100包, ≥3样本)，近似评估<br>"
        "- Level C：数据不足，评估不可靠",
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
                QString("累计帧数: IDR: %1 (%2%)  P: %3  B: %4  SPS: %5  PPS: %6")
                .arg(m_gopIdrCount).arg(idrRatio, 0, 'f', 1)
                .arg(m_gopPCount).arg(m_gopBCount).arg(m_gopSpsCount).arg(m_gopPpsCount));
        }
        
        if (m_gopIntervalLabel) {
            m_gopIntervalLabel->setText(
                QString("GOP 间隔: avg=%1ms  min=%2ms  max=%3ms")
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
                m_gopPatternLabel->setText(QString("GOP 结构: %1").arg(pattern));
                lastPattern = pattern;
                patternRepeatCount = 0;
            } else {
                patternRepeatCount++;
            }
        }
    }

    // Update GOP color bar
    updateGopBar();

    // Only add key events to table (IDR, SPS, PPS, VPS) — skip P/B slices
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
        QString typeName = info.typeName;
        if (typeName.isEmpty()) {
            typeName = NALUParser::naluTypeToString(info.type);
        }
        auto* typeItem = new QTableWidgetItem(typeName);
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
    QLabel* title = new QLabel("GOP 结构分析", m_naluTimelineWidget);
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
    m_gopHealthLabel = new QLabel("GOP 健康度: 等待数据...", m_naluTimelineWidget);
    m_gopHealthLabel->setStyleSheet("font-size: 12px; color: #107C10; font-weight: bold; background: #F0FFF0; padding: 4px 8px; border-radius: 4px; border: 1px solid #D0F0D0;");
    healthRow->addWidget(m_gopHealthLabel);
    
    m_gopPatternLabel = new QLabel("GOP 结构: 等待分析...", m_naluTimelineWidget);
    m_gopPatternLabel->setStyleSheet("font-size: 12px; color: #333; font-weight: bold; background: #F5F5F5; padding: 4px 8px; border-radius: 4px; border: 1px solid #E0E0E0;");
    healthRow->addWidget(m_gopPatternLabel);
    healthRow->addStretch();
    layout->addLayout(healthRow);

    // Detailed Stats Row
    auto* statsRow = new QHBoxLayout();
    m_gopCountLabel = new QLabel("累计帧数: 等待数据...", m_naluTimelineWidget);
    m_gopCountLabel->setStyleSheet("font-size: 11px; color: #666; padding: 2px 0;");
    statsRow->addWidget(m_gopCountLabel);
    statsRow->addStretch();
    layout->addLayout(statsRow);

    m_gopIntervalLabel = new QLabel("GOP 间隔: 等待数据...", m_naluTimelineWidget);
    m_gopIntervalLabel->setStyleSheet("font-size: 11px; color: #666; padding: 2px 0;");
    layout->addWidget(m_gopIntervalLabel);

    m_metadataLabel = new QLabel("流格式详情: 等待解析...", m_naluTimelineWidget);
    m_metadataLabel->setStyleSheet("font-size: 12px; color: #0078D4; background: #F0F7FF; padding: 6px; border-radius: 4px; border: 1px solid #CDE6FF; margin: 2px 0;");
    layout->addWidget(m_metadataLabel);

    m_lossDetailsLabel = new QLabel("传输质量: 等待分析...", m_naluTimelineWidget);
    m_lossDetailsLabel->setStyleSheet("font-size: 12px; color: #D13438; background: #FFF4F4; padding: 6px; border-radius: 4px; border: 1px solid #FFD8D8; margin: 2px 0;");
    layout->addWidget(m_lossDetailsLabel);

    // GOP color bar — each frame is a colored block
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
    addLegend("#0078D4", "P帧"); 
    addLegend("#00B7C3", "B帧");
    addLegend("#16C60C", "SPS/PPS"); 
    addLegend("#F9F1A0", "SEI");
    legendBar->addStretch();
    layout->addLayout(legendBar);

    // Key events table (only IDR, SPS, PPS, VPS)
    auto* tableLabel = new QLabel("关键帧事件 (IDR / SPS / PPS / VPS)", m_naluTimelineWidget);
    tableLabel->setStyleSheet("font-size: 12px; font-weight: bold; color: #444; margin-top: 6px;");
    layout->addWidget(tableLabel);

    m_naluTable = new QTableWidget(m_naluTimelineWidget);
    m_naluTable->setColumnCount(3);
    m_naluTable->setHorizontalHeaderLabels({"相对时间 (ms)", "NALU 类型", "大小 (Bytes)"});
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
    m_periodicUpdateTimer->start(); // 关键：必须 start() 否则序列图和评分永远不更新
}

void RTSPAnalysisPage::setupControlBar()
{
    // 物理隔离：使用一个透明且无样式的 Widget 包裹 GroupBox，防止全局样式溢出
    m_controlPanel = new QWidget(this);
    m_controlPanel->setFixedHeight(80);
    m_controlPanel->setObjectName("controlPanelRoot");
    m_controlPanel->setStyleSheet("QWidget#controlPanelRoot { background-color: #F5F5F7; border-bottom: 1px solid #E5E5E5; }");
    
    auto* rootLayout = new QVBoxLayout(m_controlPanel);
    rootLayout->setContentsMargins(12, 10, 12, 10);
    rootLayout->setSpacing(0);

    auto* groupBox = new QGroupBox(m_controlPanel);
    groupBox->setStyleSheet("QGroupBox { border: none; background: transparent; margin: 0; padding: 0; }");
    auto* controlLayout = new QHBoxLayout(groupBox);
    controlLayout->setContentsMargins(20, 0, 20, 0);
    controlLayout->setSpacing(16);
    
    // RTSP地址
    auto* urlLabel = new QLabel("RTSP地址:", groupBox);
    urlLabel->setStyleSheet("font-size: 14px; color: #1D1D1F; font-weight: 600; background: transparent;");
    
    m_urlInput = new QLineEdit(groupBox);
    m_urlInput->setPlaceholderText("rtsp://example.com/stream");
    m_urlInput->setMinimumWidth(500);
    m_urlInput->setStyleSheet(R"(
        QLineEdit {
            padding: 8px 14px; border: 1px solid #D1D5DB; border-radius: 8px;
            background-color: #FFFFFF; font-size: 13px; color: #1F2937;
        }
        QLineEdit:focus { border: 2px solid #007AFF; }
    )");
    
    // 播放按钮
    m_playButton = new QPushButton("▶ 开始分析", groupBox);
    m_playButton->setFixedSize(110, 36);
    m_playButton->setStyleSheet(R"(
        QPushButton {
            background-color: #007AFF; color: white; border: none; border-radius: 8px; font-weight: 600;
        }
        QPushButton:hover { background-color: #0051D5; }
    )");
    
    // 暂停按钮
    m_pauseButton = new QPushButton("⏸ 暂停", groupBox);
    m_pauseButton->setFixedSize(90, 36);
    m_pauseButton->setStyleSheet("QPushButton { background-color: #8E8E93; color: white; border: none; border-radius: 8px; font-weight: 600; }");
    
    // 状态
    m_statusLabel = new QLabel("就绪", groupBox);
    m_statusLabel->setStyleSheet("font-size: 13px; color: #86868B; font-weight: 500; margin-left: 10px; background: transparent;");
    
    controlLayout->addWidget(urlLabel);
    controlLayout->addWidget(m_urlInput);
    controlLayout->addWidget(m_playButton);
    controlLayout->addWidget(m_pauseButton);
    controlLayout->addWidget(m_statusLabel);
    controlLayout->addStretch();
    
    rootLayout->addWidget(groupBox);

    connect(m_playButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPlayClicked);
    connect(m_pauseButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPauseClicked);
}

void RTSPAnalysisPage::setupDashboardPage()
{
    m_dashboardWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_dashboardWidget);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(20);

    // Section 1: 环境诊断 (Environment)
    auto* envGroup = new QGroupBox("系统环境诊断 (Environment Diagnosis)", m_dashboardWidget);
    auto* envLayout = new QGridLayout(envGroup);
    envLayout->setContentsMargins(15, 20, 15, 15);
    envLayout->setSpacing(15);
    
    m_tsharkStatusLabel = new QLabel(envGroup);
    m_npcapStatusLabel = new QLabel(envGroup);
    updateEnvironmentStatus(); // 初始检测

    envLayout->addWidget(new QLabel("TShark 状态:"), 0, 0);
    envLayout->addWidget(m_tsharkStatusLabel, 0, 1);
    envLayout->addWidget(new QLabel("Npcap 状态:"), 1, 0);
    envLayout->addWidget(m_npcapStatusLabel, 1, 1);
    
    auto* refreshEnvBtn = new QPushButton(" 立即重新检测环境", envGroup);
    refreshEnvBtn->setFixedWidth(200);
    refreshEnvBtn->setStyleSheet("QPushButton { background: #f5f5f7; border: 1px solid #d2d2d7; border-radius: 6px; padding: 6px; font-weight: 500; } QPushButton:hover { background: #e8e8ed; }");
    connect(refreshEnvBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::updateEnvironmentStatus);
    envLayout->addWidget(refreshEnvBtn, 2, 0, 1, 2);

    layout->addWidget(envGroup);

    // Section 2: 探针联动 (Probe Linkage)
    auto* probeGroup = new QGroupBox("探针联动控制 (Probe Linkage)", m_dashboardWidget);
    auto* probeLayout = new QVBoxLayout(probeGroup);
    probeLayout->setContentsMargins(15, 20, 15, 15);

    auto* probeHeader = new QWidget(probeGroup);
    auto* probeHeaderLayout = new QHBoxLayout(probeHeader);
    probeHeaderLayout->setContentsMargins(0, 0, 0, 0);
    
    m_probeConnectionStatus = new QLabel("🔗 探针连接状态: 未连接", probeHeader);
    m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #86868B;");
    
    m_probeLinkageToggle = new QPushButton("开启联动", probeHeader);
    m_probeLinkageToggle->setCheckable(true);
    m_probeLinkageToggle->setFixedWidth(130);
    m_probeLinkageToggle->setStyleSheet("QPushButton { background: #007aff; color: white; border-radius: 8px; padding: 10px; font-weight: bold; } QPushButton:checked { background: #ff3b30; }");
    connect(m_probeLinkageToggle, &QPushButton::toggled, this, &RTSPAnalysisPage::onToggleProbeLinkage);
    
    probeHeaderLayout->addWidget(m_probeConnectionStatus);
    probeHeaderLayout->addStretch();
    probeHeaderLayout->addWidget(m_probeLinkageToggle);
    probeLayout->addWidget(probeHeader);

    m_probeLogView = new QTextEdit(probeGroup);
    m_probeLogView->setReadOnly(true);
    m_probeLogView->setPlaceholderText("前端业务流 (信号/状态)...");
    m_probeLogView->setStyleSheet("background: #1e1e1e; color: #00ff00; font-family: 'Consolas'; font-size: 11px; border-radius: 4px; padding: 5px;");
    
    m_backendLogView = new QTextEdit(probeGroup);
    m_backendLogView->setReadOnly(true);
    m_backendLogView->setPlaceholderText("后端实时流 (stdout/stderr)...");
    m_backendLogView->setStyleSheet("background: #1e1e1e; color: #ffa500; font-family: 'Consolas'; font-size: 11px; border-radius: 4px; padding: 5px;");

    m_logSplitter = new QSplitter(Qt::Horizontal, probeGroup);
    m_logSplitter->addWidget(m_probeLogView);
    m_logSplitter->addWidget(m_backendLogView);
    m_logSplitter->setStretchFactor(0, 1);
    m_logSplitter->setStretchFactor(1, 1);

    QHBoxLayout* logHeaderLayout = new QHBoxLayout();
    logHeaderLayout->addWidget(new QLabel("三位一体调试视图 (左:前端业务 | 右:后端实时):"));
    logHeaderLayout->addStretch();
    
    QPushButton* copyLogBtn = new QPushButton("复制日志", probeGroup);
    copyLogBtn->setFixedWidth(80);
    copyLogBtn->setStyleSheet("QPushButton { background: #f5f5f7; border: 1px solid #d2d2d7; border-radius: 4px; font-size: 11px; }");
    connect(copyLogBtn, &QPushButton::clicked, this, [this]() {
        QString allLog = "--- FRONTEND LOG ---\n" + m_probeLogView->toPlainText() + 
                         "\n\n--- BACKEND LOG ---\n" + m_backendLogView->toPlainText();
        QGuiApplication::clipboard()->setText(allLog);
    });
    
    QPushButton* clearLogBtn = new QPushButton("清空日志", probeGroup);
    clearLogBtn->setFixedWidth(80);
    clearLogBtn->setStyleSheet(copyLogBtn->styleSheet());
    connect(clearLogBtn, &QPushButton::clicked, this, [this]() {
        m_probeLogView->clear();
        m_backendLogView->clear();
    });
    
    logHeaderLayout->addWidget(copyLogBtn);
    logHeaderLayout->addWidget(clearLogBtn);

    probeLayout->addLayout(logHeaderLayout);
    probeLayout->addWidget(m_logSplitter, 1);

    layout->addWidget(probeGroup, 1);
}

void RTSPAnalysisPage::updateEnvironmentStatus()
{
    auto status = EnvironmentChecker::checkAll();

    if (m_tsharkStatusLabel) {
        if (status.tsharkAvailable) {
            m_tsharkStatusLabel->setText("✅ TShark: 已就绪");
            m_tsharkStatusLabel->setToolTip(status.tsharkVersion + "\n路径: " + status.tsharkPath);
            m_tsharkStatusLabel->setStyleSheet("color: #107C10;");
        } else {
            m_tsharkStatusLabel->setText("❌ TShark: 未找到");
            m_tsharkStatusLabel->setToolTip("专家模式需要 Wireshark/TShark。请安装并在默认路径下运行。");
            m_tsharkStatusLabel->setStyleSheet("color: #D13438;");
        }
    }

    if (m_npcapStatusLabel) {
        if (status.npcapAvailable) {
            m_npcapStatusLabel->setText("✅ Npcap: 已安装");
            m_npcapStatusLabel->setStyleSheet("color: #107C10;");
        } else {
            m_npcapStatusLabel->setText("⚠️ Npcap: 未检测到");
            m_npcapStatusLabel->setToolTip("实时抓包需要 Npcap。如果只需分析已存在的 RTSP 流，则非必选。");
            m_npcapStatusLabel->setStyleSheet("color: #797775;");
        }
    }
}

void RTSPAnalysisPage::onToggleProbeLinkage(bool enabled)
{
    m_shouldBeConnected = enabled;
    if (enabled) {
        if (m_probeLinkageToggle) m_probeLinkageToggle->setText("断开联动");
        if (m_probeLogView) m_probeLogView->append("[CMD] 正在连接 Probe (127.0.0.1:9999)...");
        if (m_probeClient) m_probeClient->connectToProbe();
        if (m_probeReconnectTimer) m_probeReconnectTimer->start();
    } else {
        if (m_probeLinkageToggle) m_probeLinkageToggle->setText("开启联动");
        if (m_probeReconnectTimer) m_probeReconnectTimer->stop();
        if (m_probeClient) m_probeClient->disconnectFromProbe();
        if (m_probeLogView) m_probeLogView->append("[CMD] 已主动断开 Probe 连接");

        if (m_probeConnectionStatus) {
            m_probeConnectionStatus->setText("未连接");
            m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #86868B;");
        }
    }
}

void RTSPAnalysisPage::onAutoReconnectTick()
{
    if (m_shouldBeConnected && m_probeClient && !m_probeClient->isConnected()) {
        m_probeLogView->append("[SYS] 自动重连中...");
        m_probeClient->connectToProbe();
    }
}

void RTSPAnalysisPage::onProbeCommandRequested()
{
    if (!m_probeClient || !m_probeClient->isConnected()) {
        ModernMessageDialog::showWarning(this, "探针未连接", "请先启用探针联动并确认连接成功。");
        return;
    }
    QString url = m_urlInput ? m_urlInput->text() : "";
    m_probeClient->sendStartCapture(url);
    m_probeLogView->append(QString("[CMD] 已下发 START_CAPTURE: %1").arg(url));
}

void RTSPAnalysisPage::onRefreshEnvironment()
{
    updateEnvironmentStatus();
    m_probeLogView->append("[CMD] 环境状态已刷新");
}

void RTSPAnalysisPage::updateGopBar()
{
    if (m_gopBarWidget) m_gopBarWidget->updateData(m_gopHistory);
}

void RTSPAnalysisPage::updateRefreshCountdown()
{
    if (!m_batchCountdownLabel) return;

    qint64 elapsed = m_batchElapsedTimer.elapsed();
    int remaining = qMax(0, m_targetBatchInterval - static_cast<int>(elapsed));
    
    // 如果没有正在分析的数据，或者 TShark 没开，显示静止状态
    if (!m_isAnalyzing) {
        m_batchCountdownLabel->setText("刷新倒计时: --ms");
        m_batchCountdownLabel->setStyleSheet("color: #666; font-weight: normal;");
        return;
    }

    m_batchCountdownLabel->setText(QString("刷新倒计时: %1ms").arg(remaining));
    
    // 进度条颜色感官
    if (remaining < 50) {
        m_batchCountdownLabel->setStyleSheet("color: #FF3B30; font-weight: bold;"); // 红色表示即将刷新
    } else {
        m_batchCountdownLabel->setStyleSheet("color: #007AFF; font-weight: bold;"); // 蓝色表示等待中
    }
}

void RTSPAnalysisPage::setupDeepDiagnosisArea()
{
    m_deepDiagnosisWidget = new QWidget(this);
    QVBoxLayout* mainLayout = new QVBoxLayout(m_deepDiagnosisWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    // 1. 顶部专业工具栏 (清理冗余，解决遮挡)
    QWidget* toolBar = new QWidget(this);
    toolBar->setFixedHeight(50);
    toolBar->setStyleSheet("background: #f8f9fa; border-bottom: 1px solid #dee2e6;");
    QHBoxLayout* toolLayout = new QHBoxLayout(toolBar);
    toolLayout->setContentsMargins(15, 0, 15, 0);
    toolLayout->setSpacing(20);

    m_freezeBtn = new QPushButton("❄️ 冻结视图", this);
    m_freezeBtn->setCheckable(true);
    m_freezeBtn->setFixedWidth(110);
    m_freezeBtn->setStyleSheet(R"(
        QPushButton { border: 1px solid #ccc; padding: 6px; border-radius: 4px; background: #fff; font-family: 'Microsoft YaHei'; font-weight: bold; }
        QPushButton:checked { background: #0078d4; color: white; border-color: #005a9e; }
    )");

    m_autoScrollBtn = new QPushButton("⬇️ 自动滚动", this);
    m_autoScrollBtn->setCheckable(true);
    m_autoScrollBtn->setChecked(true);
    m_autoScrollBtn->setFixedWidth(110);
    m_autoScrollBtn->setStyleSheet(m_freezeBtn->styleSheet());

    m_packetCountLabel = new QLabel("报文总数: 0", this);
    m_packetCountLabel->setStyleSheet("font-weight: bold; color: #0078d4; font-family: 'Microsoft YaHei'; font-size: 14px;");

    QPushButton* exportBtn = new QPushButton("📂 导出 CSV", this);
    exportBtn->setStyleSheet("background: #28a745; color: white; border: none; padding: 8px 18px; border-radius: 4px; font-weight: bold;");
    connect(exportBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onExportMarkdown);

    toolLayout->addWidget(m_freezeBtn);
    toolLayout->addWidget(m_autoScrollBtn);
    toolLayout->addWidget(m_packetCountLabel);
    toolLayout->addStretch();
    toolLayout->addWidget(exportBtn);
    mainLayout->addWidget(toolBar);

    // 2. Wireshark 风格左右 Splitter
    QSplitter* mainHSplitter = new QSplitter(Qt::Horizontal, this);
    mainHSplitter->setObjectName("mainHSplitter");
    mainHSplitter->setHandleWidth(4);

    // --- 左侧：列表 + 树 + Hex ---
    QWidget* leftWidget = new QWidget(this);
    QVBoxLayout* leftLayout = new QVBoxLayout(leftWidget);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(0);

    // 筛选工具栏 (朴素方法实现筛选)
    QWidget* filterBar = new QWidget(leftWidget);
    filterBar->setStyleSheet("background: #f8f9fa; border-bottom: 1px solid #dee2e6;");
    QHBoxLayout* filterLayout = new QHBoxLayout(filterBar);
    filterLayout->setContentsMargins(10, 5, 10, 5);
    filterLayout->setSpacing(10);

    QLabel* filterIcon = new QLabel("🔍 筛选:", filterBar);
    filterIcon->setStyleSheet("font-weight: bold; color: #666;");
    filterLayout->addWidget(filterIcon);

    m_filterSource = new QLineEdit(filterBar);
    m_filterSource->setPlaceholderText("源 IP...");
    m_filterSource->setFixedWidth(120);
    filterLayout->addWidget(m_filterSource);

    m_filterDest = new QLineEdit(filterBar);
    m_filterDest->setPlaceholderText("目的 IP...");
    m_filterDest->setFixedWidth(120);
    filterLayout->addWidget(m_filterDest);

    m_filterProtocol = new QLineEdit(filterBar);
    m_filterProtocol->setPlaceholderText("协议 (如 RTP)...");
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
    m_packetTableView->setSelectionMode(QAbstractItemView::ExtendedSelection); // 开启多选
    m_packetTableView->setAlternatingRowColors(true);
    m_packetTableView->setWordWrap(false);
    
    // 安装事件过滤器以拦截 Ctrl+C
    m_packetTableView->installEventFilter(this);
    m_packetTableView->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_packetTableView->setItemDelegateForColumn(6, new NoElideDelegate(m_packetTableView));
    
    m_packetTableView->verticalHeader()->setVisible(false);
    m_packetTableView->verticalHeader()->setDefaultSectionSize(26);
    m_packetTableView->setStyleSheet("QTableView { border: none; font-size: 13px; gridline-color: #f0f0f0; } QHeaderView::section { background-color: #3d4449; color: white; padding: 6px; font-weight: bold; border: 1px solid #2b2e32; }");

    vSplitter->addWidget(m_packetTableView);

    // 协议层级解析区（带物理标题）
    QWidget* treeContainer = new QWidget(this);
    QVBoxLayout* treeLayout = new QVBoxLayout(treeContainer);
    treeLayout->setContentsMargins(0, 0, 0, 0);
    treeLayout->setSpacing(0);
    m_treeTitle = new QLabel(" [ 协议层级详细解析 ]", treeContainer);
    m_treeTitle->setStyleSheet("background: #f0f0f0; border-top: 1px solid #ccc; font-weight: bold; padding: 4px; color: #333;");
    treeLayout->addWidget(m_treeTitle);
    
    m_protocolTree = new QTreeWidget(treeContainer);
    m_protocolTree->setHeaderHidden(true);
    m_protocolTree->setStyleSheet("QTreeWidget { border: none; background: white; font-family: 'Consolas', 'Microsoft YaHei'; }");
    m_protocolTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    treeLayout->addWidget(m_protocolTree);
    vSplitter->addWidget(treeContainer);

    // 原始字节区（带物理标题）
    QWidget* hexContainer = new QWidget(this);
    QVBoxLayout* hexLayout = new QVBoxLayout(hexContainer);
    hexLayout->setContentsMargins(0, 0, 0, 0);
    hexLayout->setSpacing(0);
    m_hexTitle = new QLabel(" [ 原始字节数据 (HEX) ]", hexContainer);
    m_hexTitle->setStyleSheet("background: #f0f0f0; border-top: 1px solid #ccc; font-weight: bold; padding: 4px; color: #333;");
    hexLayout->addWidget(m_hexTitle);

    m_hexView = new QTextEdit(hexContainer);
    m_hexView->setReadOnly(true);
    m_hexView->setFont(QFont("Consolas", 10));
    m_hexView->setStyleSheet("QTextEdit { border: none; background: #fdfdfd; }");
    m_hexView->setPlaceholderText("原始字节视图 (Hex View)");
    hexLayout->addWidget(m_hexView);
    vSplitter->addWidget(hexContainer);

    vSplitter->setStretchFactor(0, 3);
    vSplitter->setStretchFactor(1, 4);
    vSplitter->setStretchFactor(2, 2);
    leftLayout->addWidget(vSplitter);

    mainHSplitter->addWidget(leftWidget);

    // --- 右侧：协议分布饼图 ---
    QWidget* rightWidget = new QWidget(this);
    rightWidget->setMinimumWidth(200);
    rightWidget->setStyleSheet("background: #fdfdfd; border-left: 1px solid #dee2e6;");
    QVBoxLayout* rightLayout = new QVBoxLayout(rightWidget);
    rightLayout->setContentsMargins(10, 15, 10, 10);
    rightLayout->setSpacing(10);

    QLabel* pieTitle = new QLabel("实时协议分布", rightWidget);
    pieTitle->setAlignment(Qt::AlignCenter);
    pieTitle->setStyleSheet("font-size: 15px; font-weight: bold; color: #333; padding: 5px;");
    rightLayout->addWidget(pieTitle);

    m_protocolPieWidget = new ProtocolPieWidget(rightWidget);
    rightLayout->addWidget(m_protocolPieWidget, 1);

    mainHSplitter->addWidget(rightWidget);
    mainHSplitter->setStretchFactor(0, 4); // 让左侧占据主要空间
    mainHSplitter->setStretchFactor(1, 1); // 右侧初始较窄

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
        QAction* actCopySel = menu.addAction("复制选中");
        QAction* actCopyAll = menu.addAction("复制全部");
        connect(actCopySel, &QAction::triggered, this, copySelected);
        connect(actCopyAll, &QAction::triggered, this, copyAll);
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

void RTSPAnalysisPage::onProbeLogMessage(const QString& msg, const QString& type)
{
    if (!m_probeLogView || !m_backendLogView) return;

    QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss.zzz");
    QString formatted = QString("[%1] [%2] %3").arg(timestamp, type, msg);

    // Triple-View Routing:
    // Left: Front-end business flow (CMD, INFO, WARN)
    // Right: Backend real-time stream (SYS, DEBUG, ERROR)
    if (type == "SYS" || type == "DEBUG" || type == "ERROR") {
        m_backendLogView->append(formatted);
        // Auto-scroll backend view
        m_backendLogView->verticalScrollBar()->setValue(m_backendLogView->verticalScrollBar()->maximum());
    } else {
        m_probeLogView->append(formatted);
        // Auto-scroll frontend view
        m_probeLogView->verticalScrollBar()->setValue(m_probeLogView->verticalScrollBar()->maximum());
    }
}

void RTSPAnalysisPage::onProbeSummaryReceived(const nccs::ProbeSummary& summary)
{
    // [Dual-Track Architecture]
    // If we receive a summary from backend, we potentially switch to Backend Truth
    m_useBackendTruth = true;
    m_lastBackendDataTime = QDateTime::currentMSecsSinceEpoch();

    // KPI 标签更新 (物理真值)
    if (m_ppsValLabel)     m_ppsValLabel->setText(QString::number(summary.pps, 'f', 0));
    if (m_bitrateValLabel) m_bitrateValLabel->setText(QString::number(summary.bitrateKbps, 'f', 1));
    if (m_lossValLabel)    m_lossValLabel->setText(QString::number(summary.packetLossRate, 'f', 2));
    if (m_jitterValLabel)  m_jitterValLabel->setText(QString::number(summary.jitterMs, 'f', 2));

    // 更新状态栏
    QString qosStatus = QString("探针真值 | 码率: %1 Kbps | 丢包: %2% | 抖动: %3ms")
        .arg(QString::number(summary.bitrateKbps, 'f', 1))
        .arg(QString::number(summary.packetLossRate, 'f', 2))
        .arg(QString::number(summary.jitterMs, 'f', 1));
    m_statusLabel->setText(qosStatus);

    // 更新图表 (物理对齐)
    static qint64 startTime = QDateTime::currentMSecsSinceEpoch();
    double currentTime = (QDateTime::currentMSecsSinceEpoch() - startTime) / 1000.0;
    
    if (m_lossGraph) m_lossGraph->addData(currentTime, summary.packetLossRate);
    if (m_bitrateGraph) m_bitrateGraph->addData(currentTime, summary.bitrateKbps);
    if (m_jitterGraph) m_jitterGraph->addData(currentTime, summary.jitterMs);

    // 饼图驱动逻辑已在 reconnectProbeSignals 中处理
}

void RTSPAnalysisPage::onProbeConnectionChanged(bool connected)
{
    if (connected) {
        m_probeConnectionStatus->setText("已连接");
        m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #32D74B;");
        m_probeLogView->append("[SYS] Probe 连接成功，正在订阅深度诊断...");
        
        if (m_probeClient) {
            m_probeClient->sendSubscribeDiagnosis();
            
            // If already analyzing, auto-trigger START_CAPTURE so probe begins capturing
            if (m_isAnalyzing && m_urlInput && !m_urlInput->text().isEmpty()) {
                QString url = m_urlInput->text();
                m_probeClient->sendStartCapture(url);
                m_probeLogView->append(QString("[AUTO] 已自动触发探针抓包: %1").arg(url));
            }
        }
    } else {
        m_probeConnectionStatus->setText("连接中断 (自动重连中)");
        m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #FF9500;");
        
        if (!m_shouldBeConnected) {
            m_probeConnectionStatus->setText("未连接");
            m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #86868B;");
        }
    }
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
    QString category = "需改进";
    if (overallScore >= 90) {
        color = "#107C10"; // Green
        category = "优秀";
    } else if (overallScore >= 75) {
        color = "#D97706"; // Yellow/Orange
        category = "良好";
    } else if (overallScore >= 60) {
        color = "#D97706"; // Yellow/Orange
        category = "及格";
    }
    
    m_overallScoreLabel->setStyleSheet(
        QString("font-size: 48px; font-weight: bold; color: %1; background: #F0F8FF; "
        "border-radius: 10px; padding: 20px; min-width: 120px;").arg(color)
    );
    m_scoreCategoryLabel->setText(category);

    // Update Compliance UI
    m_complianceScoreLabel->setText(QString("RFC合规: %1 | SDP标准: %2 | 协议异常惩罚: %3 | 时序: %4 | 错误处理: %5")
        .arg(QString::number(compliance.rfcCompliance, 'f', 0))
        .arg(QString::number(compliance.sdpStandard, 'f', 0))
        .arg(QString::number(compliance.rtpCompliance, 'f', 0))
        .arg(QString::number(compliance.timingCorrectness, 'f', 0))
        .arg(QString::number(compliance.errorHandling, 'f', 0)));

    QString deductions;
    if (compliance.deductionDetails.isEmpty()) {
        deductions = "扣分明细: 暂无扣分 (完美合规)";
    } else {
        deductions = "扣分明细: ";
        for (auto it = compliance.deductionDetails.begin(); it != compliance.deductionDetails.end(); ++it) {
            deductions += QString("\n• %1 (%2)").arg(it.key(), it.value());
        }
    }
    m_complianceDeductionLabel->setText(deductions);

    // Update Transport UI
    m_transportScoreLabel->setText(QString("平滑度: %1 | 丢包率: %2% | 抖动: %3ms | RTT: %4ms")
        .arg(QString::number(transport.smoothnessIndex, 'f', 0))
        .arg(QString::number(transport.packetLossRate, 'f', 2))
        .arg(QString::number(transport.jitterMs, 'f', 1))
        .arg(QString::number(transport.rttMs, 'f', 0)));

    QString confidenceStr = "置信度: ";
    switch (transport.confidence) {
        case ConfidenceLevel::LevelA: confidenceStr += "Level A (高 - 数据充足)"; break;
        case ConfidenceLevel::LevelB: confidenceStr += "Level B (中 - 数据一般)"; break;
        case ConfidenceLevel::LevelC: confidenceStr += "Level C (低 - 数据不足)"; break;
    }
    m_transportConfidenceLabel->setText(confidenceStr);

    // Codec UI
    if (m_codecScoreLabel) {
        m_codecScoreLabel->setText(QString("GOP稳定: %1 | I/P比例: %2")
            .arg(QString::number(codec.gopStability, 'f', 0))
            .arg(QString::number(codec.iFrameRatioScore, 'f', 0)));
        
        if (m_codecScoreLabel2) {
            m_codecScoreLabel2->setText(QString("NALU合规: %1 | 时序: %2")
                .arg(QString::number(codec.naluCompliance, 'f', 0))
                .arg(QString::number(codec.timingSmoothness, 'f', 0)));
        }

        QString modeStr;
        switch (codec.transmissionMode) {
            case ParameterSetMode::InBand: modeStr = "带内 (In-Band)"; break;
            case ParameterSetMode::OutOfBand: modeStr = "带外 (Out-of-Band/SDP)"; break;
            case ParameterSetMode::Hybrid: modeStr = "混合 (Hybrid)"; break;
            default: modeStr = "未知 (Unknown)"; break;
        }

        m_codecDetailsLabel->setText(QString("详情:模式 %1 | 平均GOP %2ms | I/P比 %3x | 缺失SPS/PPS: %4")
            .arg(modeStr)
            .arg(QString::number(codec.avgGopSize, 'f', 0))
            .arg(QString::number(codec.iToPRatio, 'f', 1))
            .arg(codec.missingSpsPpsCount));
    }
}

bool RTSPAnalysisPage::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
        if (keyEvent->modifiers() & Qt::ControlModifier) {
            // A. 处理专家表格 (QTableView)
            if (watched == m_packetTableView) {
                if (keyEvent->key() == Qt::Key_C) {
                    QModelIndexList selectedRows = m_packetTableView->selectionModel()->selectedRows();
                    if (selectedRows.isEmpty()) return false;
                    
                    std::sort(selectedRows.begin(), selectedRows.end(), [](const QModelIndex& a, const QModelIndex& b) {
                        return a.row() < b.row();
                    });

                    QStringList fullText;
                    fullText << "No.\tTime\tSource\tDestination\tProtocol\tLength\tInfo";
                    for (const QModelIndex& index : selectedRows) {
                        if (m_expertModel) {
                            QString rowContent = m_expertModel->getRowText(index.row());
                            if (!rowContent.isEmpty()) fullText << rowContent;
                        }
                    }
                    QGuiApplication::clipboard()->setText(fullText.join("\n"));
                    return true;
                } else if (keyEvent->key() == Qt::Key_A) {
                    m_packetTableView->selectAll();
                    return true;
                }
            }
            
            // B. 处理信令/NALU 表格 (QTableWidget)
            QTableWidget* table = qobject_cast<QTableWidget*>(watched);
            if (table) {
                if (keyEvent->key() == Qt::Key_C) {
                    QList<QTableWidgetItem*> selectedItems = table->selectedItems();
                    if (selectedItems.isEmpty()) return false;
                    QMap<int, QStringList> rowData;
                    for (auto* item : selectedItems) rowData[item->row()].append(item->text());
                    QStringList lines;
                    QList<int> keys = rowData.keys();
                    std::sort(keys.begin(), keys.end());
                    for (int row : keys) lines << rowData[row].join("\t");
                    QGuiApplication::clipboard()->setText(lines.join("\n"));
                    return true;
                } else if (keyEvent->key() == Qt::Key_A) {
                    table->selectAll();
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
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

void RTSPAnalysisPage::applyModernStyle()
{
    this->setStyleSheet(R"(
        QWidget {
            background-color: #F5F5F7;
            font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif;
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

} // namespace nccs
