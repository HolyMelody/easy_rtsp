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
#include <QListWidget>
#include <QScrollArea>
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
#include <QNetworkInterface>
#include <QNetworkAddressEntry>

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
    qDebug() << "[RTSPAnalysisPage] startWithUrl:" << url;

    // Step 4 Preparation: Clear shadow logs for new session
    m_signalingShadowLog.clear();
    m_anomalySnapshots.clear();

    if (m_urlInput) {
        m_urlInput->setText(url);
    }
    onPlayClicked();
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
    , m_dashboardWidget(nullptr)
    , m_signalingTable(nullptr)
    , m_sdpTranslationText(nullptr)
    , m_lossChart(nullptr)
    , m_bitrateChart(nullptr)
    , m_jitterChart(nullptr)
    , m_lossGraph(nullptr)
    , m_bitrateGraph(nullptr)
    , m_jitterGraph(nullptr)
    , m_jitterWaterLevel(nullptr)
    , m_urlInput(nullptr)
    , m_playButton(nullptr)
    , m_pauseButton(nullptr)
    , m_exportJsonButton(nullptr)
    , m_exportMarkdownButton(nullptr)
    , m_statusLabel(nullptr)
    , m_overallScoreLabel(nullptr)
    , m_scoreCategoryLabel(nullptr)
    , m_complianceScoreLabel(nullptr)
    , m_deductionList(nullptr)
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
    // setupUi(); // [REMOVE] setupUi called twice: here and in child class or just redundant
    // applyModernStyle();
    
    // Physical check if setupUi was called before
    if (layout()) {
        qDebug() << "[RTSPAnalysisPage] Layout already exists, skipping re-init";
    } else {
        setupUi();
        applyModernStyle();
    }

    qDebug() << "[RTSPAnalysisPage] Creating analyzer thread";
    m_analyzer = new RTSPAnalyzerThread(this);
    qDebug() << "[RTSPAnalysisPage] Analyzer created:" << m_analyzer;

    m_complianceScorer = new ComplianceScorer();
    m_transportScorer = new TransportHealthScorer();
    m_codecScorer = new CodecScorer();

    m_packetManager = new PacketIndexManager(5000, this);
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
                    m_hexView->setPlaceholderText("Loading packet data from backend...");
                    m_lastRequestedDetailFrame = frameId; 
                    if (m_probeClient && m_probeClient->isConnected()) {
                        m_probeClient->requestPacketDetail(frameId);

                        // 如果探针迟迟不返回，给出明确提示，避免 UI 一直停留在“请求中”
                        QTimer::singleShot(1500, this, [this, frameId]() {
                            if (!m_protocolTree) return;
                            if (m_lastRequestedDetailFrame != frameId) return;
                            if (m_tsharkDetailCache.contains(frameId)) return;
                            m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): ⚠️ 探针未返回详情 (检查网卡/权限/抓包真值)").arg(frameId));
                        });
                    } else {
                        m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): ❌ 探针未连接").arg(frameId));
                    }
                }
            });
        }

        // packetsUpdated -> 冻结/滚动/饼图/抖动
        connect(m_expertModel, &ExpertTableModel::packetsUpdated, this, [this]() {
            if (!m_packetManager || !m_packetCountLabel) return;
            
            // 当前窗口可见总数 (受容量限制，如 5000)
            int currentVisible = m_packetManager->count();
            
            // 全量累计总数 (自分析开始)
            // PacketIndexManager 内部有一个递增的 m_globalSequence
            uint64_t totalGlobal = m_packetManager->getNextSequence() - 1; // getNextSequence 会自增，所以减1
            
            m_packetCountLabel->setText(QString("窗口报文: %1").arg(currentVisible));
            if (m_totalGlobalCountLabel) {
                m_totalGlobalCountLabel->setText(QString("累计总数: %1").arg(totalGlobal));
            }

            // 冻结：停止一切 UI 刷新（不受降频影响，立即生效）
            if (m_freezeBtn && m_freezeBtn->isChecked()) return;

            m_batchElapsedTimer.restart();

            // 自动滚动（每次都执行，不受降频影响）
            if (m_autoScrollBtn && m_autoScrollBtn->isChecked()) {
                QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
            }

            // 降频 1000ms（只影响统计计算，不影响滚动和冻结）
            if (!m_lastStatTimer.isValid()) m_lastStatTimer.start();
            if (m_lastStatTimer.elapsed() < 1000) return;
            m_lastStatTimer.restart();

            // 核心修复：协议统计永远采用“所见即所得”方案，基于 Model 可见行驱动
            if (m_expertModel && m_protocolPieWidget) {
                QMap<QString, double> stats;
                int rowCount = m_expertModel->rowCount();
                
                // 进一步限制采样数量以提升性能
                int startRow = qMax(0, rowCount - 2000); 
                for (int i = startRow; i < rowCount; ++i) {
                    QString proto = m_expertModel->data(m_expertModel->index(i, 4)).toString();
                    if (!proto.isEmpty()) {
                        stats[proto] = stats.value(proto, 0.0) + 1.0;
                    }
                }
                
                m_protocolPieWidget->setData(stats);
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
                    if (m_expertModel && m_protocolPieWidget) {
                        QMap<QString, double> stats;
                        int rowCount = m_expertModel->rowCount();
                        int start = qMax(0, rowCount - 2000); // 同步采样限制
                        for (int i = start; i < rowCount; ++i) {
                            QString proto = m_expertModel->data(m_expertModel->index(i, 4)).toString();
                            if (!proto.isEmpty()) {
                                stats[proto] = stats.value(proto, 0.0) + 1.0;
                            }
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

    // 日志文件追踪器：定期读取 debug log 文件新内容 → m_backendLogView
    // 根因：m_backendLogView 从未被写入任何内容，右侧日志一直是空的
    m_logFileTailer = new QTimer(this);
    m_logFilePos = 0;
    {
        QFile initFile("rtsp_analyzer_debug.log");
        if (initFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            m_logFilePos = initFile.size();
            initFile.close();
        }
    }
    connect(m_logFileTailer, &QTimer::timeout, this, [this]() {
        QFile file("rtsp_analyzer_debug.log");
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return;
        file.seek(m_logFilePos);
        QTextStream in(&file);
        QString newContent;
        while (!in.atEnd()) {
            QString line = in.readLine();
            if (line.contains("[ProbeClient] RECV FrameHeader")) continue;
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
    });
    m_logFileTailer->start(500);
}

RTSPAnalysisPage::~RTSPAnalysisPage()
{
    qDebug() << "[RTSPAnalysisPage] Destructor called, cleaning up threads...";
    
    // 断开所有信号连接，防止异步回调访问已销毁的对象 (修复 Debug Error)
    if (m_analyzer) {
        disconnect(m_analyzer, nullptr, this, nullptr);
    }
    if (m_videoWidget) {
        disconnect(m_videoWidget, nullptr, this, nullptr);
    }
    if (m_expertModel) {
        disconnect(m_expertModel, nullptr, this, nullptr);
    }
    if (m_packetManager) {
        disconnect(m_packetManager, nullptr, this, nullptr);
    }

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

void JitterWaterLevelWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // 调整边距以适应 QGroupBox 内部
    QRect r = rect().adjusted(5, 5, -5, -5);
    
    // Draw Background Tube
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#F5F5F7"));
    painter.drawRoundedRect(r, 8, 8);

    // Draw Water/Buffer
    if (r.width() > 10) {
        QLinearGradient grad(r.topLeft(), r.topRight());
        if (m_level > 0.6) {
            grad.setColorAt(0, QColor("#34C759")); // Green
            grad.setColorAt(1, QColor("#30D158"));
        } else if (m_level > 0.3) {
            grad.setColorAt(0, QColor("#FF9500")); // Orange
            grad.setColorAt(1, QColor("#FFCC00"));
        } else {
            grad.setColorAt(0, QColor("#FF3B30")); // Red
            grad.setColorAt(1, QColor("#FF453A"));
        }

        int waterWidth = static_cast<int>(r.width() * m_level);
        if (waterWidth > 0) {
            QRect waterRect = r.adjusted(0, 0, -(r.width() - waterWidth), 0);
            painter.setBrush(grad);
            painter.drawRoundedRect(waterRect, 8, 8);
        }
    }

    // Draw Threshold Line (e.g., 200ms marker)
    if (m_maxBufferMs > 0) {
        double threshold = 200.0 / m_maxBufferMs;
        int thresholdX = r.left() + static_cast<int>(r.width() * (1.0 - threshold));
        painter.setPen(QPen(QColor("#FF3B30"), 2, Qt::DashLine));
        painter.drawLine(thresholdX, r.top() - 2, thresholdX, r.bottom() + 2);
    }

    // Draw Labels (Centered with shadow-like contrast)
    painter.setPen(QColor("#1D1D1F"));
    painter.setFont(QFont("Segoe UI", 10, QFont::Bold));
    painter.drawText(r, Qt::AlignCenter, QString("抖动: %1ms | 缓冲剩余: %2ms").arg(m_jitterMs, 0, 'f', 1).arg(m_maxBufferMs - m_jitterMs, 0, 'f', 1));
    
    if (m_level < 0.2) {
        painter.setPen(QColor("#FF3B30"));
        painter.drawText(r.adjusted(0, 40, 0, 0), Qt::AlignCenter, "⚠️ 缓冲区水位极低");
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
        
        // [NEW] 获取首页选中的网卡
        QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : "AUTO";

        // 1. 禁用按钮，防止连点导致信号重入
        m_playButton->setEnabled(false);
        m_playButton->setText("正在重置...");

        // 2. 核心加固：立即断开所有可能引起 UI 模型崩溃的异步数据信号
        if (m_probeClient) {
            disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, this, nullptr);
            disconnect(m_probeClient, &ProbeClient::packetDetailReceived, this, nullptr);
            disconnect(m_probeClient, &ProbeClient::summaryReceived, this, nullptr);
        }

        // 3. 停止本地分析和视频组件
        if (m_analyzer) m_analyzer->stopAnalysis();
        if (m_videoWidget) m_videoWidget->stop();

        // 4. 发送强制重置指令
        if (m_probeClient && m_probeClient->isConnected()) {
            m_probeClient->sendResetCapture();
        }

        // 延迟 500ms 等待后端清理完成并清空本地模型，再恢复信号连接
        QTimer::singleShot(500, this, [this, url, iface]() {
            // 彻底清空旧模型数据，防止索引错位
            if (m_packetManager) m_packetManager->clear();
            m_tsharkDetailCache.clear(); // 物理重置详情缓存
            if (m_expertModel) {
                m_expertModel->setFilter("", "", ""); 
            }
            
            // 重新绑定信号（此时环境已洁净）
            reconnectProbeSignals();
            
            // 序号对齐：当重新开始分析时，确保重置全局序号，并开启强制重写
            if (m_packetManager) {
                m_packetManager->resetSequence(0);
                // IMPORTANT: 不要强制覆盖 frameNumber。
                // Probe 的 GET_DETAIL 使用其内部 frameNumber 作为索引。
                // 若前端覆盖了 frameNumber，会导致所有详情请求都无法命中。
                m_packetManager->setForceOverwriteSequence(false);
            }
            
            // 继续执行正常的播放流程
            proceedWithPlay(url, iface);
        });
        return;
    }

    // [NEW] 获取首页选中的网卡
    QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : "AUTO";
    proceedWithPlay(url, iface);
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
        m_protocolTree->setHeaderLabel(QString(" 协议详情 (Frame %1): ⚠️ 数据解析失败").arg(frameId));
        m_protocolTree->clear();
        QTreeWidgetItem* item = new QTreeWidgetItem(m_protocolTree);
        item->setText(0, "Error: JSON parsing failed. The packet detail might be too large or malformed.");
        item->setForeground(0, Qt::red);
        
        // 如果损坏了，至少把原始 JSON 塞进 HEX 视图，方便调试
        m_hexView->setPlainText(json);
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
    if (!m_probeClient) return;

    // 1. 彻底断开所有旧的数据信号连接
    disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, this, nullptr);
    disconnect(m_probeClient, &ProbeClient::packetDetailReceived, this, nullptr);
    disconnect(m_probeClient, &ProbeClient::summaryReceived, this, nullptr);

    // 2. 重新建立数据链路信号
    connect(m_probeClient, &ProbeClient::packetSummaryReceived, this, [this](nccs::PacketSummary pkt) {
        if (!m_packetManager) return;
        
        m_useBackendTruth = true;
        m_lastBackendDataTime = QDateTime::currentMSecsSinceEpoch();
        if (pkt.frameNumber == 0) pkt.frameNumber = m_packetManager->getNextSequence();
        m_lastRealPacketTimestamp = pkt.timestamp;

        // Backend truth: highest authority
        pkt.truthSource = nccs::PacketSummary::PROBE;

        // --- 核心修复：建立报文与视频帧的关联 (Sprint 4) ---
        // 后端发送的 PACKET_INDEX 含有 videoFrameNo 字段
        // 如果 videoFrameNo 为 0，尝试根据时间戳在本地 NALU 队列中寻找匹配的帧
        if (pkt.videoFrameNo == 0 && !m_gopHistory.isEmpty()) {
            // 寻找时间戳最接近且在该包之前的 NALU 帧
            for (int i = m_gopHistory.size() - 1; i >= 0; --i) {
                if (m_gopHistory[i].timestampMs / 1000.0 <= pkt.timestamp + 0.1) {
                    pkt.videoFrameNo = m_gopHistory[i].videoFrameNo;
                    break;
                }
            }
        }

        m_packetManager->addPacket(pkt);
        m_discoveredProtocols.insert(pkt.protocol);

        // Shadow Signal Upgrade: Probe 包到达后触发 GOP Bar 重绘
        // Probe 可能更新了某帧的 healthStatus（如检测到丢包），需要刷新颜色
        if (pkt.healthStatus != nccs::PacketSummary::HEALTHY) {
            if (m_probeLogView) {
                QString sourceStr = (pkt.truthSource == nccs::PacketSummary::PROBE) ? "Probe" : "Truth";
                QString healthStr = (pkt.healthStatus == nccs::PacketSummary::CRITICAL) ? "CRITICAL (花屏风险)" : "DAMAGED (马赛克风险)";
                m_probeLogView->append(QString("<font color='#D13438'>[诊断自证] 帧#%1 来自 %2: %3, seq=%4</font>")
                    .arg(pkt.videoFrameNo).arg(sourceStr).arg(healthStr).arg(pkt.rtpSeq));
            }
            updateGopBar();
        }
    });

    connect(m_probeClient, &ProbeClient::packetDetailReceived, this, [this](uint64_t frameId, const QString& json) {
        // 缓存后端返回的协议详情，避免重复请求
        if (!json.isEmpty() && json != "{}") {
            QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
            if (!doc.isNull() && doc.isObject()) {
                if (m_tsharkDetailCache.size() > 5000) m_tsharkDetailCache.remove(m_tsharkDetailCache.firstKey());
                m_tsharkDetailCache.insert(frameId, doc.object());
            }
        }
        if (frameId == m_lastRequestedDetailFrame) renderDetailTree(frameId, json);
    });

    connect(m_probeClient, &ProbeClient::summaryReceived, this, [this](const nccs::ProbeSummary& summary) {
        onProbeSummaryReceived(summary);
    });

    if (m_tshark) {
        disconnect(m_tshark, &TSharkProcess::packetsReceivedBatch, nullptr, nullptr);
        connect(m_tshark, &TSharkProcess::packetsReceivedBatch, this, [this](const QVector<nccs::TSharkPacket>& packets) {
            if (!m_packetManager) return;
            for (const auto& pkt : packets) {
                nccs::PacketSummary summary;
                summary.frameNumber = m_packetManager->getNextSequence();
                summary.timestamp = pkt.relativeTime;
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

                // Shadow Signal Upgrade: 传递 TShark RTP 诊断数据
                // 这是本地 RTP 层真值，不依赖后端 Probe
                if (pkt.hasRtp) {
                    summary.rtpSeq = static_cast<uint16_t>(pkt.rtpSeq);
                    summary.truthSource = nccs::PacketSummary::TSHARK;
                    if (pkt.isLoss) {
                        summary.healthStatus = nccs::PacketSummary::CRITICAL;
                        summary.hasSeqGap = true;
                        summary.lossCount = 1;
                    } else if (pkt.isDisorder) {
                        summary.healthStatus = nccs::PacketSummary::DAMAGED;
                        summary.hasSeqGap = true;
                    }
                    // 诊断日志：前 10 个 RTP 包
                    static int s_tsharkRtpLogCount = 0;
                    if (++s_tsharkRtpLogCount <= 10) {
                        qDebug() << "[TShark→Shadow] seq=" << pkt.rtpSeq
                                 << "isLoss=" << pkt.isLoss << "isDisorder=" << pkt.isDisorder
                                 << "=> health=" << summary.healthStatus;
                    }
                }

                // TShark 包的 videoFrameNo 映射 (与 Probe 相同逻辑)
                if (summary.videoFrameNo == 0 && !m_gopHistory.isEmpty()) {
                    for (int i = m_gopHistory.size() - 1; i >= 0; --i) {
                        if (m_gopHistory[i].timestampMs / 1000.0 <= summary.timestamp + 0.1) {
                            summary.videoFrameNo = m_gopHistory[i].videoFrameNo;
                            break;
                        }
                    }
                }

                if (m_tsharkDetailCache.size() > 5000) m_tsharkDetailCache.remove(m_tsharkDetailCache.firstKey());
                m_tsharkDetailCache.insert(summary.frameNumber, pkt.rawDetails);
                m_packetManager->addPacket(summary);
                m_discoveredProtocols.insert(summary.protocol);

                // TShark 发现丢包/乱序 → 触发 GOP Bar 重绘
                if (summary.healthStatus != nccs::PacketSummary::HEALTHY) {
                    if (m_probeLogView) {
                        QString healthStr = (summary.healthStatus == nccs::PacketSummary::CRITICAL) ? "CRITICAL (丢包)" : "DAMAGED (乱序)";
                        m_probeLogView->append(QString("<font color='#E67E22'>[诊断自证] 帧#%1 来自 TShark: %2, seq=%3</font>")
                            .arg(summary.videoFrameNo).arg(healthStr).arg(summary.rtpSeq));
                    }
                    updateGopBar();
                }
            }
        });
    }

    connect(m_analyzer, &RTSPAnalyzerThread::shadowPacketReceived, this, [this](nccs::PacketSummary pkt) {
        if (m_packetManager) {
            pkt.frameNumber = m_packetManager->getNextSequence();
            qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (m_lastRealPacketTimestamp > 0.001) {
                double offset = static_cast<double>(now - m_lastBackendDataTime) / 1000.0;
                pkt.timestamp = m_lastRealPacketTimestamp + offset;
            } else {
                pkt.timestamp = static_cast<double>(now - m_sessionStartTimeMs) / 1000.0;
            }

            if (pkt.healthStatus != nccs::PacketSummary::HEALTHY && m_probeLogView) {
                 QString healthStr = (pkt.healthStatus == nccs::PacketSummary::CRITICAL) ? "CRITICAL (解码/合规异常)" : "DAMAGED (到达抖动/解码警告)";
                 m_probeLogView->append(QString("<font color='#8E8E93'>[诊断自证] 帧#%1 来自 Shadow: %2, seq=%3</font>")
                    .arg(pkt.videoFrameNo).arg(healthStr).arg(pkt.rtpSeq));
            }

            m_packetManager->addPacket(pkt);
        }
    });
}

void RTSPAnalysisPage::onProbeSummaryReceived(const nccs::ProbeSummary& summary)
{
    if (m_ppsValLabel)     m_ppsValLabel->setText(QString::number(summary.pps, 'f', 0));
    if (m_bitrateValLabel) m_bitrateValLabel->setText(QString::number(summary.bitrateKbps, 'f', 1));
    if (m_lossValLabel)    m_lossValLabel->setText(QString::number(summary.packetLossRate, 'f', 2));
    if (m_jitterValLabel)  m_jitterValLabel->setText(QString::number(summary.jitterMs, 'f', 2));

    m_useBackendTruth = true;
    m_lastBackendDataTime = QDateTime::currentMSecsSinceEpoch();

    // [New] Forward probe data to charts and water level
    nccs::RTPStats probeStats;
    probeStats.bitrateKbps = summary.bitrateKbps;
    probeStats.jitterMs = summary.jitterMs;
    // Standardize loss: summary already provides it as percentage
    
    updateQoSDisplay(probeStats);
}

void RTSPAnalysisPage::onProbeConnectionChanged(bool connected)
{
    if (connected) {
        m_probeConnectionStatus->setText("已连接");
        m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #32D74B;");
        
        // --- 核心修复：连接成功后重新检查环境 ---
        // 后端提权启动需要时间，连接成功说明后端已就绪，此时重新检查权限状态
        updateEnvironmentStatus(); 

        if (m_probeClient) {
            m_probeClient->sendSubscribeDiagnosis();
            if (m_isAnalyzing && m_urlInput && !m_urlInput->text().isEmpty()) {
                m_probeClient->sendStartCapture(m_urlInput->text());
            }
        }
    } else {
        m_probeConnectionStatus->setText("连接中断");
        m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #FF9500;");
        m_useBackendTruth = false;
    }
}

void RTSPAnalysisPage::proceedWithPlay(const QString& url, const QString& selectedIface)
{
    if (m_probeLogView) m_probeLogView->append(QString("[INFO] 正在准备播放环境: %1").arg(url));
    // 恢复按钮状态
    m_playButton->setEnabled(true);
    m_playButton->setText("开始分析");

    // Reset UI
    qDebug() << "[RTSPAnalysisPage] Proceeding with play for:" << url << "on" << selectedIface;
    m_signalingTable->setRowCount(0);
    m_sdpTranslationText->clear();
    m_lastSdpInfo = SDPInfo();
    m_statusLabel->setText(QString("Connecting to: %1").arg(url));

    // Start analysis
    m_analyzer->startAnalysis(url);

    // [NEW] Dynamic RTP Port Discovery & TShark Injection
    // Gate Control: 仅对前端本地抓包做环境检查，不影响视频播放
    // 重要：当 Probe 联动开启时，抓包由后端（管理员权限）执行，前端无需管理员权限
    // 使用 m_shouldBeConnected 而非 isConnected()，避免后端启动中的时序问题
    auto envStatus = EnvironmentChecker::checkAll();
    bool probeCaptureActive = m_shouldBeConnected;
    bool captureReady = probeCaptureActive || (envStatus.isAdmin && envStatus.tsharkAvailable && envStatus.npcapAvailable);
    if (!captureReady && m_probeLogView) {
        QStringList gateWarnings;
        if (!envStatus.isAdmin) gateWarnings << "非管理员权限";
        if (!envStatus.tsharkAvailable) gateWarnings << "TShark 未安装";
        if (!envStatus.npcapAvailable) gateWarnings << "Npcap 未安装";
        m_probeLogView->append(QString("[SYS] 抓包环境不完整（%1），视频播放正常但深度抓包不可用").arg(gateWarnings.join("、")));
    } else if (probeCaptureActive && m_probeLogView) {
        m_probeLogView->append("[SYS] 后端 Probe 已接管抓包（管理员权限），深度诊断可用");
    }

    int targetRtpPort = 0;
    connect(m_analyzer, &RTSPAnalyzerThread::rtpPortDiscovered, this, [this, url, captureReady](int port) {
        if (!captureReady) return; // 抓包环境不满足，跳过 TShark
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
        QString iface = selectedIface;
        if (iface == "AUTO") iface = ""; 
        
        // 兜底：如果选的是 AUTO 且 tshark 可用，尝试帮探针建议一个
        if (iface.isEmpty() && m_tshark) {
            QString host = QUrl(url).host();
            m_tshark->cacheInterfaceList();
            iface = m_tshark->detectInterfaceForHost(host);
        }

        if (m_probeLogView) {
            m_probeLogView->append(QString("[CMD] 探针抓包启动: 网卡=%1").arg(iface.isEmpty() ? "AUTO" : iface));
        }
        m_probeClient->sendStartCapture(url, iface);
    }

    // 序号对齐：当重新开始分析时，确保重置全局序号，并开启强制重写
    if (m_packetManager) {
        m_packetManager->resetSequence(0);
        // 同上：保持 Probe 的 frameNumber 不被覆盖，否则 PACKET_DETAIL 无法返回
        m_packetManager->setForceOverwriteSequence(false);
    }
    
    // 清空详情缓存和 UI
    m_tsharkDetailCache.clear();
    if (m_protocolTree) m_protocolTree->clear();
    if (m_hexView) m_hexView->clear();
    if (m_protocolPieWidget) m_protocolPieWidget->clear();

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
}

void RTSPAnalysisPage::onSignalingRecordCaptured(const SignalingRecord& record)
{
    // 节能模式：仅在信令 Tab 开启时才更新 UI
    bool uiEnabled = (m_enableSignalingCheck && m_enableSignalingCheck->isChecked());
    
    // Step 2: Shadow Logging - Append to shadow log before UI logic (Always keep shadow for reporting)
    QString shadowEntry = QString("[%1] %2 %3\n")
        .arg(record.timestampMs)
        .arg(record.direction)
        .arg(record.method);
    
    if (!record.method.isEmpty()) {
        shadowEntry += record.method + "\n";
    } else if (record.statusCode > 0) {
        shadowEntry += QString("%1 %2\n").arg(QString::number(record.statusCode), record.statusText);
    }
    
    // Append headers
    for (auto it = record.headers.begin(); it != record.headers.end(); ++it) {
        shadowEntry += it.key() + ": " + it.value() + "\n";
    }
    
    if (!record.rawBody.isEmpty()) {
        shadowEntry += "\n" + QString::fromUtf8(record.rawBody) + "\n";
    }
    shadowEntry += "----------------------------------------\n";
    m_signalingShadowLog.append(shadowEntry);

    if (uiEnabled && m_signalingTable) {
        addSignalingToTable(record);
    }
    
    // Update Sequence Diagram if its checkbox is enabled
    if (m_enablePerformanceCheck && m_enablePerformanceCheck->isChecked()) {
        updateSequenceDiagram();
    }
}

void RTSPAnalysisPage::onAnomalyDetected(const QString& type, const QString& description)
{
    // Step 3: Anomaly Snapshot
    QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString snapshot = QString("### [异常快照] %1\n- **类型**: %2\n- **描述**: %3\n- **最近报文切片 (Expert Logic)**:\n").arg(timestamp, type, description);
    
    if (m_expertModel && m_packetManager) {
        int total = m_expertModel->rowCount();
        int count = 0;
        // 抓取最后 5 条报文摘要
        for (int i = total - 1; i >= 0 && count < 5; --i) {
            snapshot += QString("  - Frame %1\n").arg(m_expertModel->getRowText(i));
            count++;
        }
    }
    snapshot += "\n";
    m_anomalySnapshots.append(snapshot);
    
    // 如果快照过多，保留最近 20 条
    if (m_anomalySnapshots.size() > 20) {
        m_anomalySnapshots.removeFirst();
    }

    // 原有逻辑：显示在状态栏
    m_statusLabel->setText(QString("⚠️ %1: %2").arg(type, description));
}

void RTSPAnalysisPage::onRtpStatsUpdated(const RTPStats& stats)
{
    // [Dual-Track Architecture: Shadow Signal]
    // 1. Check if Backend Truth is active and healthy
    const bool backendConnected = m_probeClient && m_probeClient->isConnected();
    bool backendHealthy = m_useBackendTruth && backendConnected;
    
    // Auto-fallback if backend data is stale (> 3s)
    if (backendHealthy && m_lastBackendDataTime > 0) {
        if (QDateTime::currentMSecsSinceEpoch() - m_lastBackendDataTime > 3000) {
            backendHealthy = false;
            // 断流时应立即关闭真值标志，避免后续每个 tick 都刷屏 warn
            m_useBackendTruth = false;
            static qint64 s_lastTimeoutWarnMs = 0;
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            if (m_probeLogView && (nowMs - s_lastTimeoutWarnMs) > 2000) {
                m_probeLogView->append("[WARN] 探针数据超时，自动回退到影子信号 (Shadow Signal)");
                s_lastTimeoutWarnMs = nowMs;
            }
            qDebug() << "[RTSPAnalysisPage] Backend stale, falling back to Shadow Signal. Last data was at:" << m_lastBackendDataTime;
        }
    }

    if (backendHealthy) {
        // Validation: If FFmpeg sees data but Backend is 0, log potential protocol desync
        if (stats.bitrateKbps > 10 && m_ppsValLabel && (m_ppsValLabel->text() == "0" || m_ppsValLabel->text().isEmpty())) {
            static qint64 lastLogTime = 0;
            qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - lastLogTime > 5000) { // Limit logging frequency
                if (m_probeLogView) m_probeLogView->append("[⚠️ 协议失焦] 检测到视频流，但网络引擎未能识别出 RTP 包 (Check Interface/Protocol)");
                lastLogTime = now;
            }
        }
        // IMPORTANT: Even if backend truth is healthy, still drive QoS charts / De-jitter UI from the
        // realtime stats signal. Loss truth is handled separately via ProbeSummary.
        updateQoSDisplay(stats);
        return; // Prioritize Backend Truth for other logic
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
        .arg(displayCount).arg(displayDuration)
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

    // --- Linkage Fix: Inject extradata (SPS/PPS) into analyzer ---
    if (!metadata.extradata.isEmpty()) {
        bool updated = false;
        for (auto& stream : m_lastSdpInfo.mediaStreams) {
            if (stream.mediaType == "video") {
                QString newSprop = metadata.extradata.toBase64();
                if (stream.spropParameterSets.isEmpty() || !stream.spropParameterSets.contains(newSprop)) {
                    if (!stream.spropParameterSets.isEmpty()) stream.spropParameterSets += ",";
                    stream.spropParameterSets += newSprop;
                    updated = true;
                }
            }
        }

        if (updated && m_analyzer) {
            qDebug() << "[RTSPAnalysisPage] In-streaming parameters detected, linking to analyzer engine";
            m_analyzer->updateSDPInfo(m_lastSdpInfo);
            updateSDPTranslation(m_lastSdpInfo);
        }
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
    // [Fix] Remove magic number 20 and use real stats
    double lossRate = 0.0;
    if (m_useBackendTruth) {
        // If coming from ProbeSummary via onProbeSummaryReceived
        lossRate = stats.bitrateKbps > 0 ? (m_lossValLabel ? m_lossValLabel->text().toDouble() : 0.0) : 0.0;
        // Optimization: Use values stored in RTPStats if we update it in summaryReceived
    } else {
        lossRate = (stats.totalPackets > 0) ? (stats.lostPackets * 100.0 / (stats.totalPackets + stats.lostPackets)) : 0.0;
    }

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

    // [New] Update De-jitter Water Level Widget
    if (m_jitterWaterLevel) {
        m_jitterWaterLevel->updateLevel(stats.jitterMs);
    }
}

void RTSPAnalysisPage::updateSequenceDiagram()
{
    if (!m_analyzer) return;

    QVector<SignalingRecord> records = m_analyzer->getSignalingRecords();
    
    if (m_nativeFlowWidget) {
        m_nativeFlowWidget->setRecords(records);
    }

    if (m_sequenceDiagramWidget) {
        auto* seq = qobject_cast<SequenceDiagramWidget*>(m_sequenceDiagramWidget);
        if (!seq) seq = m_sequenceDiagramWidget->findChild<SequenceDiagramWidget*>();
        if (seq) seq->setRecords(records);
    }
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
    // If the score dashboard is currently visible, offer to export the assessment report
    if (m_analysisTabs->currentWidget() == m_scoreDashboardWidget) {
        exportDashboardMarkdown();
        return;
    }

    // Default to the original full analysis report
    QString filePath = QFileDialog::getSaveFileName(this, "导出分析报告", 
        QString("rtsp_analysis_%1.md").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "Markdown Files (*.md)");
    
    if (filePath.isEmpty()) return;

    // Use existing exporter logic (Summary sampling + Backend truth)
    ReportExporterMd exporter;
    QVector<nccs::PacketSummary> expertPackets;
    if (m_packetManager) {
        size_t count = m_packetManager->count();
        expertPackets.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            expertPackets.append(m_packetManager->getAt(i));
        }
    }
    
    // Sampling logic for large captures
    if (expertPackets.size() > 5000) {
        QVector<nccs::PacketSummary> sampled;
        sampled.reserve(1000);
        int step = expertPackets.size() / 1000;
        for (int i = 0; i < expertPackets.size(); i += step) sampled.append(expertPackets[i]);
        expertPackets = sampled;
    }

    QMap<QString, double> protocolDistribution;
    for (const auto& p : expertPackets) {
        QString proto = p.protocol.toUpper();
        if (proto.contains("RTSP") || proto.contains("RTCP") || proto.contains("SDP") || 
            proto == "TCP" || proto == "UDP" || proto.contains("HTTP") || proto.contains("DNS")) {
            protocolDistribution[proto] = protocolDistribution.value(proto, 0.0) + 1.0;
        }
    }

    CodecScore currentCodecScore;
    if (m_codecScorer) {
        currentCodecScore = m_codecScorer->calculateScore(m_gopHistory, m_analyzer ? m_analyzer->getGopMetrics() : nccs::GOPMetrics(), m_analyzer ? m_analyzer->getSDPInfo() : SDPInfo());
    }

    QString mdContent = exporter.exportReport(
        m_urlInput->text(),
        m_analyzer ? m_analyzer->getSignalingRecords() : QVector<SignalingRecord>(),
        m_analyzer ? m_analyzer->getSDPInfo() : SDPInfo(),
        m_qosSamples,
        m_analyzer ? m_analyzer->getAnomalies() : QVector<Anomaly>(),
        ComplianceScore(), 
        TransportHealthScore(),
        m_analyzer ? m_analyzer->getNaluRecords() : QVector<NALUInfo>(),
        protocolDistribution,
        currentCodecScore,
        expertPackets
    );

    // [Step 4] 追加影子报告集成数据 (信令全量 + 异常快照)
    mdContent += "\n\n## --- 影子报告 (Shadow Diagnostic Evidence) ---\n";
    mdContent += "> 此章节包含未经过滤的底层证据，用于深度回溯分析。\n\n";

    if (!m_signalingShadowLog.isEmpty()) {
        mdContent += "### 1. 全量信令影子日志 (RAW Signaling Log)\n";
        mdContent += "```text\n" + m_signalingShadowLog + "```\n\n";
    }

    if (!m_anomalySnapshots.isEmpty()) {
        mdContent += "### 2. 异常现场快照 (Anomaly Snapshots)\n";
        for (const QString& snapshot : m_anomalySnapshots) {
            mdContent += snapshot;
        }
    }

    QFile file(filePath);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        file.write(mdContent.toUtf8());
        file.close();
        ModernMessageDialog::showInfo(this, "导出成功", "分析报告已保存至:\n" + filePath + "\n\n已集成影子诊断证据。");
    }
}

void RTSPAnalysisPage::setupUi()
{
    qDebug() << "[RTSPAnalysisPage] Setting up UI - Performing Physical Cleanup";
    
    // 物理级强力清扫：彻底销毁所有已有的子控件，防止旧版本的幽灵组件残留
    QList<QWidget*> legacyWidgets = findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget* w : legacyWidgets) {
        // [MOD] Special handling for m_controlPanel which is now inserted at index 0
        if (m_controlPanel && w == m_controlPanel) continue; 
        w->setParent(nullptr);
        w->deleteLater();
    }
    
    // Explicitly handle control panel separately to be 100% sure
    if (m_controlPanel) {
        qDebug() << "[RTSPAnalysisPage] Physically deleting existing control panel";
        // Force delete immediately instead of deleteLater to avoid overlap in same event loop
        delete m_controlPanel; 
        m_controlPanel = nullptr;
    }
    
    if (layout()) {
        delete layout();
    }
    
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // setupControlBar(); // [REMOVE] Moved to ensure no duplicate creation
    // mainLayout->addWidget(m_controlPanel);
    
    // Main splitter: video (left) + analysis (right)
    m_mainSplitter = new QSplitter(Qt::Horizontal, this);
    qDebug() << "[RTSPAnalysisPage] Main splitter created";

    setupVideoArea();
    setupAnalysisArea();

    // Now call setupControlBar and add it to the TOP of the mainLayout
    setupControlBar();
    mainLayout->insertWidget(0, m_controlPanel);
    qDebug() << "[RTSPAnalysisPage] Control panel added to layout";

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

    // --- Tab Registry & Initialization (Requirement 6.3) ---
    m_tabRegistry = {
        { m_dashboardWidget,       "首页仪表盘",  1, nullptr, true },
        { m_scoreDashboardWidget,  "评估仪表盘",  2, nullptr, true },
        { m_naluTimelineWidget,    "GOP深度诊断", 3, m_enableGopCheck },
        { m_deepDiagnosisWidget,   "深度诊断",    4, m_enableExpertCheck },
        { m_sequenceDiagramWidget, "序列图",      5, m_enablePerformanceCheck },
        { m_signalingViewWidget,   "信令记录",    6, m_enableSignalingCheck },
        { m_qosChartsWidget,       "QoS图表",    7, m_enableQosCheck },
        { m_sdpTranslationWidget,  "SDP翻译",     8, m_enableSdpCheck }
    };

    // Initial population of static tabs
    m_analysisTabs->clear();
    updateTabVisibility();

    // 设置 Tab 图标 (Index 0 Dashboard)
    m_analysisTabs->setTabIcon(0, QIcon(":/icons/dashboard.png")); 
    m_analysisTabs->setTabIcon(1, QIcon(":/icons/assessment.png")); 
    
    // Remaining Setup
    // setupControlBar(); // [REMOVE] Avoid double initialization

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

    // Linkage: Sequence Diagram -> Expert Table (Requirement 2C)
    auto* seq = qobject_cast<SequenceDiagramWidget*>(m_sequenceDiagramWidget);
    if (!seq) {
        // Fallback: Check if NativeFlowWidget is used or if SequenceDiagramWidget is a child
        seq = m_sequenceDiagramWidget->findChild<SequenceDiagramWidget*>();
    }
    if (seq) {
        connect(seq, &SequenceDiagramWidget::recordSelected, this, &RTSPAnalysisPage::onSignalingRecordSelected);
    }

    qDebug() << "[RTSPAnalysisPage] Sequence diagram area setup complete";
}

void RTSPAnalysisPage::onSignalingRecordSelected(const SignalingRecord& record)
{
    if (!m_packetManager || !m_expertModel || !m_packetTableView) return;

    // Search for matching RTSP packet in manager
    // Criteria: Protocol == RTSP, and info contains method/status
    size_t count = m_packetManager->count();
    uint64_t targetFrameId = 0;
    double targetRelTime = record.timestampMs / 1000.0;

    for (size_t i = 0; i < count; ++i) {
        PacketSummary pkt = m_packetManager->getAt(i);
        if (pkt.protocol != "RTSP") continue;

        // Check timestamp proximity (within 500ms)
        double pktRelTime = pkt.timestamp; // Assuming shadow timestamps are relative to session
        if (qAbs(pktRelTime - targetRelTime) > 0.5) continue;

        // Check if info matches method or status code
        bool match = false;
        if (record.statusCode > 0) {
            if (pkt.info.contains(QString::number(record.statusCode))) match = true;
        } else {
            if (pkt.info.contains(record.method, Qt::CaseInsensitive)) match = true;
        }

        if (match) {
            targetFrameId = pkt.frameNumber;
            break;
        }
    }

    if (targetFrameId > 0) {
        // Switch to Expert Tab if not already there
        int expertIdx = -1;
        for (int i = 0; i < m_analysisTabs->count(); ++i) {
            if (m_analysisTabs->tabText(i) == "深度诊断") {
                expertIdx = i;
                break;
            }
        }
        
        if (expertIdx != -1) {
            m_analysisTabs->setCurrentIndex(expertIdx);
            
            // Highlight in table
            int row = -1;
            // Need to find which row in the model corresponds to this frameId
            // If frozen, look in frozen cache; if filtering, look in filteredIndices
            for (int i = 0; i < m_expertModel->rowCount(); ++i) {
                if (m_expertModel->getPacket(i).frameNumber == targetFrameId) {
                    row = i;
                    break;
                }
            }
            
            if (row != -1) {
                QModelIndex idx = m_expertModel->index(row, 0);
                m_packetTableView->scrollTo(idx, QAbstractItemView::PositionAtCenter);
                m_packetTableView->selectRow(row);
                m_packetTableView->setFocus();
            }
        }
    }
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
    // 1. Create the scroll area
    QScrollArea* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setStyleSheet("background: transparent;");

    // 2. Create the container widget that will be scrolled
    m_qosChartsWidget = new QWidget(scrollArea);
    auto* layout = new QVBoxLayout(m_qosChartsWidget);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(15);
    
    auto createChart = [this](const QString& title, const QString& yAxisLabel, QColor color) {
        auto* container = new QGroupBox(title, this);
        container->setMinimumHeight(250); // Give charts a reasonable minimum height for scrolling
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
    
    // [Mode A] Add De-jitter Water Level Widget at TOP
    auto* levelContainer = new QGroupBox("De-jitter 虚拟水位诊断", m_qosChartsWidget);
    levelContainer->setMinimumHeight(180);
    auto* levelLayout = new QVBoxLayout(levelContainer);
    m_jitterWaterLevel = new JitterWaterLevelWidget(levelContainer);
    m_jitterWaterLevel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    levelLayout->addWidget(m_jitterWaterLevel);
    layout->addWidget(levelContainer);

    auto bitrateResult = createChart("码率波动 (kbps)", "比特率", QColor(13, 110, 253));
    m_bitrateChart = bitrateResult.first;
    m_bitrateGraph = bitrateResult.second;
    layout->addWidget(m_bitrateChart->parentWidget());
    
    auto jitterResult = createChart("抖动分析 (ms)", "抖动", QColor(255, 193, 7));
    m_jitterChart = jitterResult.first;
    m_jitterGraph = jitterResult.second;
    layout->addWidget(m_jitterChart->parentWidget());

    auto lossResult = createChart("应用层丢包率 (%)", "丢包率", QColor(220, 53, 69));
    m_lossChart = lossResult.first;
    m_lossGraph = lossResult.second;
    layout->addWidget(m_lossChart->parentWidget());

    // Add a spacer at the bottom to push everything up if the area is larger than charts
    layout->addStretch();

    // 3. Finalize scroll area setup
    scrollArea->setWidget(m_qosChartsWidget);
    
    // IMPORTANT: m_qosChartsWidget should point to the scroll area for tab insertion
    m_qosChartsWidget = scrollArea; 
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
    
    m_complianceScoreLabel = new QLabel("RFC: -- | SDP: -- | RTP: -- | 时序: -- | 异常: --", complianceGroup);
    m_complianceScoreLabel->setStyleSheet("font-size: 13px; color: #333333; padding: 5px; font-weight: bold;");
    m_complianceScoreLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    complianceLayout->addWidget(m_complianceScoreLabel);
    
    QLabel* deductionTitle = new QLabel("⚠ 扣分明细与专家修复建议", complianceGroup);
    deductionTitle->setStyleSheet("font-size: 11px; color: #D13438; font-weight: bold; margin-top: 5px;");
    complianceLayout->addWidget(deductionTitle);

    m_deductionList = new QListWidget(complianceGroup);
    m_deductionList->setMaximumHeight(120);
    m_deductionList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_deductionList, &QListWidget::customContextMenuRequested, this, &RTSPAnalysisPage::setupDeductionContextMenu);
    m_deductionList->setStyleSheet(
        "QListWidget { border: 1px solid #FFD8D8; background: #FFF4F4; border-radius: 4px; padding: 2px; font-size: 11px; color: #D13438; }"
        "QListWidget::item { padding: 4px; border-bottom: 1px solid #FFE8E8; }"
    );
    complianceLayout->addWidget(m_deductionList);
    
    layout->addWidget(complianceGroup);
    
    // [NEW] Export Button for Dashboard
    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    
    QPushButton* copyBtn = new QPushButton("📋 复制扣分建议", m_scoreDashboardWidget);
    copyBtn->setStyleSheet("padding: 8px 15px; background: #f5f5f7; border: 1px solid #ccc; border-radius: 4px;");
    connect(copyBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::copyDeductionsToClipboard);
    btnRow->addWidget(copyBtn);

    QPushButton* exportBtn = new QPushButton("📄 导出报告 (.md)", m_scoreDashboardWidget);
    exportBtn->setStyleSheet("padding: 8px 15px; background: #0078D4; color: white; border: none; border-radius: 4px; font-weight: bold;");
    connect(exportBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::exportDashboardMarkdown);
    btnRow->addWidget(exportBtn);
    
    layout->addLayout(btnRow);
    
    // Scoring criteria section (scrollable)
    auto* criteriaGroup = new QGroupBox("📊 评分体系与权重说明", m_scoreDashboardWidget);
    auto* criteriaLayout = new QVBoxLayout(criteriaGroup);
    
    auto* criteriaScroll = new QScrollArea(criteriaGroup);
    criteriaScroll->setWidgetResizable(true);
    criteriaScroll->setMaximumHeight(150); 
    criteriaScroll->setStyleSheet("QScrollArea { border: none; background: transparent; }");
    
    QWidget* criteriaContent = new QWidget();
    auto* contentLayout = new QVBoxLayout(criteriaContent);
    QLabel* criteriaText = new QLabel(
        "<b>1. 传输健康度 (35%)</b>: 基于应用层丢包率、抖动、平滑度计算。<br>"
        "<b>2. 码流合规性 (35%)</b>: 评估 GOP 稳定性、I/P 帧比例及 SPS/PPS 传输模式。<br>"
        "<b>3. 协议标准度 (30%)</b>: 严格对比 RFC 2326/SDP/RTP 标准，检测字段缺失或异常响应。<br>"
        "<font color='#666'>* 综合评分低于 60 分可能导致播放器黑屏、频繁重连或严重的音视频不同步。</font>",
        criteriaContent
    );
    criteriaText->setWordWrap(true);
    criteriaText->setStyleSheet("font-size: 11px; color: #444; line-height: 1.4;");
    contentLayout->addWidget(criteriaText);
    criteriaScroll->setWidget(criteriaContent);
    criteriaLayout->addWidget(criteriaScroll);
    
    layout->addWidget(criteriaGroup);
    
    layout->addStretch();
}

void RTSPAnalysisPage::onNaluCaptured(const NALUInfo& info)
{
    // GOP 节能模式: 仅在 Tab 可见时才进行数据积累和 UI 更新 (Requirement 6.4B)
    if (m_enableGopCheck && !m_enableGopCheck->isChecked()) {
        return;
    }

    // Always update GOP history for stats, but UI updates are decoupled
    m_gopHistory.append(info);
    if (m_gopHistory.size() > 1000) m_gopHistory.removeFirst(); // Increased history for better scoring accuracy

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
        QString typeStr;
        switch(info.type) {
            case NALUType::IDR: typeStr = "IDR (关键帧)"; break;
            case NALUType::SPS: typeStr = "SPS (序列参数)"; break;
            case NALUType::PPS: typeStr = "PPS (图像参数)"; break;
            case NALUType::VPS: typeStr = "VPS (视频参数)"; break;
            case NALUType::SEI: typeStr = "SEI (增强信息)"; break;
            default: typeStr = "Slice"; break;
        }
        
        if (!info.complianceValid) {
            typeStr += QString(" [❌ %1]").arg(info.complianceError);
        }

        auto* typeItem = new QTableWidgetItem(typeStr);
        auto* sizeItem = new QTableWidgetItem(QString::number(info.size));

        ptsItem->setTextAlignment(Qt::AlignCenter);
        typeItem->setTextAlignment(Qt::AlignCenter);
        sizeItem->setTextAlignment(Qt::AlignCenter);

        if (info.type == NALUType::IDR) {
            typeItem->setForeground(QColor("#D13438"));
            QFont font = typeItem->font();
            font.setBold(true);
            typeItem->setFont(font);
        } else if (info.type == NALUType::SPS || info.type == NALUType::PPS) {
            typeItem->setForeground(QColor("#107C10"));
        }

        m_naluTable->setItem(row, 0, ptsItem);
        m_naluTable->setItem(row, 1, typeItem);
        m_naluTable->setItem(row, 2, sizeItem);

        if (!info.complianceValid) {
            for (int col = 0; col < 3; ++col) {
                if (auto* it = m_naluTable->item(row, col))
                    it->setBackground(QColor("#FDE7E9")); // Light red
            }
        }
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

    // [NEW] NALU Compliance Status in NALU Tab
    m_naluComplianceLabel = new QLabel("NALU 合规性: 等待评估...", m_naluTimelineWidget);
    m_naluComplianceLabel->setStyleSheet("font-size: 12px; color: #E67E22; background: #FFF5E6; padding: 6px; border-radius: 4px; border: 1px solid #FFE0B2; margin: 2px 0;");
    layout->addWidget(m_naluComplianceLabel);

    m_lossDetailsLabel = new QLabel("传输质量: 等待分析...", m_naluTimelineWidget);
    m_lossDetailsLabel->setStyleSheet("font-size: 12px; color: #D13438; background: #FFF4F4; padding: 6px; border-radius: 4px; border: 1px solid #FFD8D8; margin: 2px 0;");
    layout->addWidget(m_lossDetailsLabel);

    // GOP color bar — each frame is a colored block
    m_gopBarWidget = new GopBarWidget(m_naluTimelineWidget);
    m_gopBarWidget->setMinimumHeight(90);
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
    // 终极防御：如果已经存在，先彻底销毁
    if (m_controlPanel) {
        qDebug() << "[RTSPAnalysisPage] setupControlBar: Physically deleting existing control panel";
        delete m_controlPanel; 
        m_controlPanel = nullptr;
    }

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
    
    // [NEW] 网卡选择标签
    QLabel* ifaceLabel = new QLabel("网卡:", groupBox);
    ifaceLabel->setStyleSheet("font-size: 13px; color: #86868B; font-weight: 600;");

    m_interfaceCombo = new QComboBox(groupBox);
    m_interfaceCombo->addItem("AUTO (自动探测)", "AUTO");
    
    // [NEW] 前端主动枚举本地网卡，不再干等探针
    QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& iface : interfaces) {
        // Windows 下 IsUp/IsRunning 有时不可靠；这里仅过滤回环口
        if (iface.flags().testFlag(QNetworkInterface::IsLoopBack)) continue;

        QString displayName = iface.humanReadableName();
        if (displayName.isEmpty()) displayName = iface.name();

        // 优先展示 IPv4，若没有也允许加入（至少可以让用户尝试切换）
        QString ipStr;
        const QList<QNetworkAddressEntry> entries = iface.addressEntries();
        for (const auto& entry : entries) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol) {
                const QString ip = entry.ip().toString();
                if (!ip.startsWith("169.254.")) { // 过滤 APIPA
                    ipStr = ip;
                    break;
                }
            }
        }

        const QString text = ipStr.isEmpty() ? displayName : QString("%1 (%2)").arg(displayName, ipStr);
        m_interfaceCombo->addItem(text, iface.name());
    }
    
    m_interfaceCombo->setFixedWidth(220); // 稍微加宽以显示 IP
    m_interfaceCombo->setStyleSheet(R"(
        QComboBox { 
            padding: 5px 10px; border: 1px solid #D2D2D7; border-radius: 6px; 
            background: #FFFFFF; font-size: 12px; color: #1D1D1F;
        }
        QComboBox::drop-down { border: none; }
        QComboBox QAbstractItemView { border: 1px solid #D2D2D7; selection-background-color: #007AFF; }
    )");
    m_interfaceCombo->setToolTip("如果报 TIMEOUT，请尝试切换到真实的物理网卡。");
    
    // 暂停按钮
    m_pauseButton = new QPushButton("⏸ 暂停", groupBox);
    m_pauseButton->setFixedSize(90, 36);
    m_pauseButton->setStyleSheet("QPushButton { background-color: #8E8E93; color: white; border: none; border-radius: 8px; font-weight: 600; }");
    
    // 状态
    m_statusLabel = new QLabel("就绪", groupBox);
    m_statusLabel->setStyleSheet("font-size: 13px; color: #86868B; font-weight: 500; margin-left: 10px; background: transparent;");
    
    // 全局导出按钮 (Markdown)
    QPushButton* globalExportBtn = new QPushButton("📂 全局 MD 导出", groupBox);
    globalExportBtn->setFixedSize(140, 36);
    globalExportBtn->setStyleSheet(R"(
        QPushButton {
            background-color: #28a745; color: white; border: none; border-radius: 8px; font-weight: 600;
        }
        QPushButton:hover { background-color: #218838; }
    )");
    connect(globalExportBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onExportMarkdown);

    controlLayout->addWidget(urlLabel);
    controlLayout->addWidget(m_urlInput);
    controlLayout->addWidget(m_playButton);
    controlLayout->addWidget(ifaceLabel); // 添加标签
    controlLayout->addWidget(m_interfaceCombo); // 添加下拉框
    controlLayout->addWidget(m_pauseButton);
    controlLayout->addWidget(globalExportBtn);
    controlLayout->addWidget(m_statusLabel);
    controlLayout->addStretch();
    
    rootLayout->addWidget(groupBox);

    connect(m_playButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPlayClicked);
    connect(m_pauseButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPauseClicked);
}

void RTSPAnalysisPage::setupDashboardPage()
{
    // 内容容器（放在 QScrollArea 内，支持上下滚动）
    auto* contentWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(contentWidget);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(20);

    // Section 1: 环境诊断 (Environment)
    auto* envGroup = new QGroupBox("系统环境诊断 (Environment Diagnosis)", contentWidget);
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

    // Section 2: 分析引擎控制 (Engine Control) — 放在日志上面
    auto* controlGroup = new QGroupBox("分析引擎控制 (Engine Control)", contentWidget);
    auto* controlLayout = new QVBoxLayout(controlGroup);
    controlLayout->setContentsMargins(15, 20, 15, 15);

    m_enableSignalingCheck = new QCheckBox("启用信令记录", controlGroup);
    m_enableExpertCheck = new QCheckBox("启用深度诊断 (专家报文)", controlGroup);
    m_enablePerformanceCheck = new QCheckBox("启用序列图", controlGroup);
    m_enableGopCheck = new QCheckBox("启用 GOP 深度诊断", controlGroup);
    m_enableQosCheck = new QCheckBox("启用 QoS 图表", controlGroup);
    m_enableSdpCheck = new QCheckBox("启用 SDP 翻译", controlGroup);
    m_hideKeepAliveCheck = new QCheckBox("隐藏 RTSP 保活心跳 (GET_PARAMETER)", controlGroup);

    m_enableSignalingCheck->setChecked(false);
    m_enableExpertCheck->setChecked(false);
    m_enablePerformanceCheck->setChecked(false);
    m_enableGopCheck->setChecked(false);
    m_enableQosCheck->setChecked(false);
    m_enableSdpCheck->setChecked(false);
    m_hideKeepAliveCheck->setChecked(true);

    auto* checksLayout1 = new QHBoxLayout();
    checksLayout1->addWidget(m_enableSignalingCheck);
    checksLayout1->addWidget(m_enablePerformanceCheck);
    checksLayout1->addWidget(m_enableExpertCheck);
    checksLayout1->addStretch();
    
    auto* checksLayout2 = new QHBoxLayout();
    checksLayout2->addWidget(m_enableGopCheck);
    checksLayout2->addWidget(m_enableQosCheck);
    checksLayout2->addWidget(m_enableSdpCheck);
    checksLayout2->addStretch();
    checksLayout2->addWidget(m_hideKeepAliveCheck);

    controlLayout->addLayout(checksLayout1);
    controlLayout->addLayout(checksLayout2);

    auto* btnLayout = new QHBoxLayout();
    auto* fullModeBtn = new QPushButton("🚀 全量深度诊断", controlGroup);
    fullModeBtn->setStyleSheet("QPushButton { background: #34c759; color: white; border-radius: 6px; padding: 8px; font-weight: bold; }");
    auto* liteModeBtn = new QPushButton("🍃 极简评估模式", controlGroup);
    liteModeBtn->setStyleSheet("QPushButton { background: #8e8e93; color: white; border-radius: 6px; padding: 8px; font-weight: bold; }");

    btnLayout->addWidget(fullModeBtn);
    btnLayout->addWidget(liteModeBtn);
    btnLayout->addStretch();
    controlLayout->addLayout(btnLayout);

    layout->addWidget(controlGroup);

    // 绑定联动逻辑
    connect(m_hideKeepAliveCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_expertModel) m_expertModel->setHideKeepAlive(checked);
        if (m_sequenceDiagramWidget) {
            // Find NativeFlowWidget or SequenceDiagramWidget inside the container
            auto* flow = m_sequenceDiagramWidget->findChild<NativeFlowWidget*>();
            if (flow) {
                // NativeFlowWidget doesn't have onHideKeepAliveToggled yet, but 
                // we should also check for our custom SequenceDiagramWidget if used
            }
            // If m_sequenceDiagramWidget is our custom widget:
            auto* seq = qobject_cast<SequenceDiagramWidget*>(m_sequenceDiagramWidget);
            if (seq) seq->onHideKeepAliveToggled(checked);
        }
    });

    connect(fullModeBtn, &QPushButton::clicked, this, [this]() {
        m_enableSignalingCheck->setChecked(true);
        m_enablePerformanceCheck->setChecked(true);
        m_enableExpertCheck->setChecked(true);
        m_enableGopCheck->setChecked(true);
        m_enableQosCheck->setChecked(true);
        m_enableSdpCheck->setChecked(true);
    });

    connect(liteModeBtn, &QPushButton::clicked, this, [this]() {
        m_enableSignalingCheck->setChecked(false);
        m_enablePerformanceCheck->setChecked(false);
        m_enableExpertCheck->setChecked(false);
        m_enableGopCheck->setChecked(false);
        m_enableQosCheck->setChecked(false);
        m_enableSdpCheck->setChecked(false);
    });

    // 绑定 Tab 联动
    auto onCheckToggled = [this](bool) { 
        updateTabVisibility(); 
        // 节能模式联动 (Requirement 6.4B)
        if (m_tshark) {
            // 如果深度诊断 Tab 隐藏，将 TShark 批处理频率降为 0 (暂停解析)
            m_tshark->setBatchInterval(m_enableExpertCheck->isChecked() ? m_targetBatchInterval : 0);
        }
        
        // GOP 节能模式: 隐藏时停止 GOP Bar 渲染数据积累
        if (m_analyzer) {
            // m_analyzer is RTSPAnalyzerThread, we can potentially call a setEnableGop() there
            // For now, it's a UI-side control in onNaluCaptured
        }
    };
    connect(m_enableSignalingCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enablePerformanceCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableExpertCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableGopCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableQosCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableSdpCheck, &QCheckBox::toggled, this, onCheckToggled);

    // Section 3: 探针联动 + 日志 (Probe Linkage) — 放在引擎控制下面
    auto* probeGroup = new QGroupBox("探针联动控制 (Probe Linkage)", contentWidget);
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
    m_logSplitter->setMinimumHeight(200);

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

    // 用 QScrollArea 包裹，支持上下滚动
    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidget(contentWidget);
    m_dashboardWidget = scrollArea;
}

void RTSPAnalysisPage::updateTabVisibility()
{
    if (!m_analysisTabs) return;

    // Block signals during massive tab operations
    m_analysisTabs->blockSignals(true);

    for (const auto& info : m_tabRegistry) {
        bool shouldBeVisible = info.isStatic || (info.controller && info.controller->isChecked());
        int currentIndex = -1;
        for (int i = 0; i < m_analysisTabs->count(); ++i) {
            if (m_analysisTabs->widget(i) == info.widget) {
                currentIndex = i;
                break;
            }
        }

        if (shouldBeVisible && currentIndex == -1) {
            // Need to insert
            int targetIndex = getTabIndexByPriority(info.priority);
            m_analysisTabs->insertTab(targetIndex, info.widget, info.name);
        } else if (!shouldBeVisible && currentIndex != -1) {
            // Need to remove
            m_analysisTabs->removeTab(currentIndex);
        }
    }

    m_analysisTabs->blockSignals(false);
}

int RTSPAnalysisPage::getTabIndexByPriority(int priority)
{
    int index = 0;
    for (int i = 0; i < m_analysisTabs->count(); ++i) {
        QWidget* w = m_analysisTabs->widget(i);
        // Find priority of current widget in registry
        int currentPriority = 999;
        for (const auto& info : m_tabRegistry) {
            if (info.widget == w) {
                currentPriority = info.priority;
                break;
            }
        }
        if (priority < currentPriority) {
            return index;
        }
        index++;
    }
    return index;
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
    if (m_probeLogView) m_probeLogView->append("[CMD] 环境状态已刷新");
}

void RTSPAnalysisPage::onProbeLogMessage(const QString& msg, const QString& type)
{
    if (!m_probeLogView) return;
    
    QString color = "#333333";
    if (type == "error") color = "#FF3B30";
    else if (type == "warn") color = "#FF9500";
    else if (type == "sys") color = "#007AFF";
    else if (type == "CMD") color = "#5856D6";
    
    // 增强：如果是网卡信息 (通常包含 GUID 花括号或 "Interface" 关键字)
    QString finalMsg = msg;
    if (msg.contains("{") && msg.contains("}")) {
        color = "#004085"; // 深蓝色
        finalMsg = "<b>[NIC] " + msg + "</b>";
    }
    
    m_probeLogView->append(QString("<font color=\"%1\">%2</font>").arg(color, finalMsg));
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
    
    if (!m_isAnalyzing) {
        m_batchCountdownLabel->setText("刷新倒计时: --ms");
        m_batchCountdownLabel->setStyleSheet("color: #666; font-weight: normal;");
        return;
    }
    m_batchCountdownLabel->setText(QString("刷新倒计时: %1ms").arg(remaining));
    if (remaining < 50) m_batchCountdownLabel->setStyleSheet("color: #FF3B30; font-weight: bold;");
    else m_batchCountdownLabel->setStyleSheet("color: #007AFF; font-weight: bold;");
}

void RTSPAnalysisPage::setupDeepDiagnosisArea()
{
    m_deepDiagnosisWidget = new QWidget(this);
    QVBoxLayout* mainLayout = new QVBoxLayout(m_deepDiagnosisWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // 1. 顶部工具栏
    QWidget* toolBar = new QWidget(this);
    toolBar->setFixedHeight(50);
    toolBar->setStyleSheet("background: #f8f9fa; border-bottom: 1px solid #dee2e6;");
    QHBoxLayout* toolLayout = new QHBoxLayout(toolBar);
    toolLayout->setContentsMargins(15, 0, 15, 0);
    
    m_freezeBtn = new QPushButton("❄️ 冻结视图", this);
    m_freezeBtn->setCheckable(true);
    m_freezeBtn->setFixedWidth(110);
    m_freezeBtn->setStyleSheet("QPushButton { border: 1px solid #ccc; padding: 6px; border-radius: 4px; background: #fff; font-weight: bold; } QPushButton:checked { background: #0078d4; color: white; }");

    m_autoScrollBtn = new QPushButton("⬇️ 自动滚动", this);
    m_autoScrollBtn->setCheckable(true);
    m_autoScrollBtn->setChecked(true);
    m_autoScrollBtn->setFixedWidth(110);
    m_autoScrollBtn->setStyleSheet(m_freezeBtn->styleSheet());

    m_packetCountLabel = new QLabel("窗口报文: 0", this);
    m_packetCountLabel->setStyleSheet("font-weight: bold; color: #0078d4; font-size: 14px;");

    m_totalGlobalCountLabel = new QLabel("累计总数: 0", this);
    m_totalGlobalCountLabel->setStyleSheet("font-weight: bold; color: #2E7D32; font-size: 14px; margin-left: 10px;");

    QPushButton* exportBtn = new QPushButton("📂 导出 CSV", this);
    exportBtn->setStyleSheet("background: #6c757d; color: white; border: none; padding: 8px 18px; border-radius: 4px; font-weight: bold;");
    connect(exportBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onExportMarkdown);

    toolLayout->addWidget(m_freezeBtn);
    toolLayout->addWidget(m_autoScrollBtn);
    toolLayout->addWidget(m_packetCountLabel);
    toolLayout->addWidget(m_totalGlobalCountLabel);
    toolLayout->addStretch();
    toolLayout->addWidget(exportBtn);
    mainLayout->addWidget(toolBar);

    // 2. 主 HSplitter (左侧详细信息 | 右侧饼图)
    QSplitter* mainHSplitter = new QSplitter(Qt::Horizontal, this);
    
    // --- 左侧模块：筛选栏 + VSplitter(列表/树/Hex) ---
    QWidget* leftWidget = new QWidget(this);
    QVBoxLayout* leftLayout = new QVBoxLayout(leftWidget);
    leftLayout->setContentsMargins(0, 0, 0, 0);

    // 筛选工具栏
    QWidget* filterBar = new QWidget(this);
    filterBar->setStyleSheet("background: #f8f9fa; border-bottom: 1px solid #dee2e6;");
    QHBoxLayout* filterLayout = new QHBoxLayout(filterBar);
    filterLayout->setContentsMargins(10, 5, 10, 5);
    filterLayout->addWidget(new QLabel("🔍 筛选:", filterBar));
    m_filterSource = new QLineEdit(filterBar); m_filterSource->setPlaceholderText("源IP..."); m_filterSource->setFixedWidth(120);
    m_filterDest = new QLineEdit(filterBar); m_filterDest->setPlaceholderText("目的IP..."); m_filterDest->setFixedWidth(120);
    m_filterProtocol = new QLineEdit(filterBar); m_filterProtocol->setPlaceholderText("协议..."); m_filterProtocol->setFixedWidth(120);
    filterLayout->addWidget(m_filterSource);
    filterLayout->addWidget(m_filterDest);
    filterLayout->addWidget(m_filterProtocol);
    filterLayout->addStretch();
    leftLayout->addWidget(filterBar);

    QSplitter* vSplitter = new QSplitter(Qt::Vertical, this);
    
    // 专家列表
    m_packetTableView = new QTableView(this);
    m_packetTableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_packetTableView->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_packetTableView->setAlternatingRowColors(true);
    m_packetTableView->installEventFilter(this);
    vSplitter->addWidget(m_packetTableView);

    // 协议层级树
    m_protocolTree = new QTreeWidget(this);
    m_protocolTree->setHeaderLabel("协议层级详细解析");
    m_protocolTree->setStyleSheet("QTreeWidget { background: white; font-family: 'Consolas'; }");
    m_protocolTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_protocolTree->setSelectionMode(QAbstractItemView::ExtendedSelection); // 启用多选
    m_protocolTree->installEventFilter(this); // 安装过滤器以捕获 Ctrl+C
    vSplitter->addWidget(m_protocolTree);

    // HEX 视图
    m_hexView = new QTextEdit(this);
    m_hexView->setReadOnly(true);
    m_hexView->setFont(QFont("Consolas", 10));
    m_hexView->setPlaceholderText("原始字节视图 (HEX)");
    vSplitter->addWidget(m_hexView);

    vSplitter->setStretchFactor(0, 3);
    vSplitter->setStretchFactor(1, 4);
    vSplitter->setStretchFactor(2, 2);
    leftLayout->addWidget(vSplitter);
    mainHSplitter->addWidget(leftWidget);

    // --- 右侧模块：实时饼图 ---
    QWidget* rightWidget = new QWidget(this);
    rightWidget->setMinimumWidth(240);
    QVBoxLayout* rightLayout = new QVBoxLayout(rightWidget);
    m_protocolPieWidget = new ProtocolPieWidget(rightWidget);
    rightLayout->addWidget(new QLabel("实时协议分布", rightWidget), 0, Qt::AlignCenter);
    rightLayout->addWidget(m_protocolPieWidget, 1);
    mainHSplitter->addWidget(rightWidget);

    mainHSplitter->setStretchFactor(0, 4);
    mainHSplitter->setStretchFactor(1, 1);
    mainLayout->addWidget(mainHSplitter);

    // --- 信号连接核心块 ---
    // 1. 筛选联动
    auto onFilterChanged = [this]() {
        if (m_expertModel) {
            m_expertModel->setFilter(m_filterSource->text(), m_filterDest->text(), m_filterProtocol->text());
            m_packetTableView->viewport()->update();
            
            // 实时更新饼图统计 (所见即所得)
            QMap<QString, double> stats;
            int rowCount = m_expertModel->rowCount();
            // 采样最近 5000 条，兼顾性能与准确度
            int startRow = qMax(0, rowCount - 5000);
            for (int i = startRow; i < rowCount; ++i) {
                QString p = m_expertModel->data(m_expertModel->index(i, 4)).toString();
                if (!p.isEmpty()) stats[p] = stats.value(p, 0.0) + 1.0;
            }
            if (m_protocolPieWidget) m_protocolPieWidget->setData(stats);
        }
    };

    connect(m_filterSource, &QLineEdit::textChanged, this, onFilterChanged);
    connect(m_filterDest, &QLineEdit::textChanged, this, onFilterChanged);
    connect(m_filterProtocol, &QLineEdit::textChanged, this, onFilterChanged);

    // 2. 专家表点击 -> 详情展示 (核心恢复)
    if (m_packetTableView->selectionModel()) {
        connect(m_packetTableView->selectionModel(), &QItemSelectionModel::currentRowChanged,
                this, [this](const QModelIndex& current, const QModelIndex&) {
            if (current.isValid() && m_expertModel) {
                // 极致加固：直接从表格的第一列读取显示的 FrameNumber 文本
                bool ok;
                uint64_t frameId = m_expertModel->data(m_expertModel->index(current.row(), 0)).toULongLong(&ok);
                if (!ok || frameId == 0) return;

                s_lastSelectedFrameForInfo = frameId;
                
                // 1. 同步清理旧视图
                m_protocolTree->clear();
                m_hexView->clear();
                
                // 2. 详情请求逻辑
                if (m_tsharkDetailCache.contains(frameId)) {
                    m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): 来自本地实时引擎").arg(frameId));
                    QJsonDocument doc(m_tsharkDetailCache.value(frameId));
                    renderDetailTree(frameId, doc.toJson(QJsonDocument::Indented));
                } else {
                    m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): 正在向后端请求详情...").arg(frameId));
                    m_hexView->setPlaceholderText("Loading packet data from backend...");
                    m_lastRequestedDetailFrame = frameId; // [FIX] 必须更新最后请求的 ID，否则响应会被忽略
                    if (m_probeClient && m_probeClient->isConnected()) {
                        m_probeClient->requestPacketDetail(frameId);

                        // 如果探针迟迟不返回，给出明确提示，避免 UI 一直停留在“请求中”
                        QTimer::singleShot(1500, this, [this, frameId]() {
                            if (!m_protocolTree) return;
                            if (m_lastRequestedDetailFrame != frameId) return;
                            if (m_tsharkDetailCache.contains(frameId)) return;
                            m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): ⚠️ 探针未返回详情 (检查网卡/权限/抓包真值)").arg(frameId));
                        });
                    } else {
                        m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): ❌ 探针未连接").arg(frameId));
                    }
                }
            }
        });
    }

    // 协议树复制功能
    auto treeItemDepth = [](QTreeWidgetItem* item) -> int {
        int d = 0; while (item && item->parent()) { ++d; item = item->parent(); } return d;
    };
    auto itemTextLine = [&](QTreeWidgetItem* item) -> QString {
        return QString(treeItemDepth(item) * 2, ' ') + item->text(0);
    };
    auto copySelected = [this, itemTextLine]() {
        if (!m_protocolTree) return;
        QStringList lines;
        // 获取所有选中的条目
        QList<QTreeWidgetItem*> selected = m_protocolTree->selectedItems();
        if (selected.isEmpty()) return;

        // 按照树中的视觉顺序排序（可选，但对复制逻辑更友好）
        // 这里简单处理：直接按选中列表生成
        for (auto* it : selected) {
            if (it) lines << itemTextLine(it);
        }
        QGuiApplication::clipboard()->setText(lines.join("\n"));
    };

    auto copyAll = [this, itemTextLine]() {
        if (!m_protocolTree) return;
        QStringList lines;
        
        // 递归函数遍历整棵树
        std::function<void(QTreeWidgetItem*)> traverse = [&](QTreeWidgetItem* item) {
            if (!item) return;
            lines << itemTextLine(item);
            for (int i = 0; i < item->childCount(); ++i) {
                traverse(item->child(i));
            }
        };

        for (int i = 0; i < m_protocolTree->topLevelItemCount(); ++i) {
            traverse(m_protocolTree->topLevelItem(i));
        }
        
        if (!lines.isEmpty()) {
            QGuiApplication::clipboard()->setText(lines.join("\n"));
        }
    };

    connect(m_protocolTree, &QWidget::customContextMenuRequested, this, [this, copySelected, copyAll](const QPoint& pos) {
        QMenu menu(m_protocolTree);
        QAction* actCopy = menu.addAction("复制选中行");
        QAction* actCopyAll = menu.addAction("全选并复制全部");
        
        connect(actCopy, &QAction::triggered, copySelected);
        connect(actCopyAll, &QAction::triggered, copyAll);
        
        menu.exec(m_protocolTree->mapToGlobal(pos));
    });

    if (m_freezeBtn) {
        connect(m_freezeBtn, &QPushButton::toggled, this, [this](bool checked) {
            if (m_expertModel) m_expertModel->setFrozen(checked);
            if (!checked) {
                if (m_expertModel) m_expertModel->forceRefresh();
                QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
            }
        });
    }
}

void RTSPAnalysisPage::updateScores()
{
    if (!m_analyzer || !m_complianceScorer || !m_transportScorer || !m_codecScorer) return;
    QVector<SignalingRecord> signalingRecords = m_analyzer->getSignalingRecords();
    SDPInfo sdpInfo = m_analyzer->getSDPInfo();
    QVector<Anomaly> anomalies = m_analyzer->getAnomalies();
    ComplianceScore compliance = m_complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies);
    TransportHealthScore transport = m_transportScorer->calculateScore(m_qosSamples);
    CodecScore codec = m_codecScorer->calculateScore(m_gopHistory, m_analyzer->getGopMetrics(), sdpInfo);
    double overallScore = (compliance.overallScore + transport.overallScore + codec.overallScore) / 3.0;
    m_overallScoreLabel->setText(QString::number(overallScore, 'f', 1));
    QString color = "#D13438"; QString category = "需改进";
    if (overallScore >= 90) { color = "#107C10"; category = "优秀"; }
    else if (overallScore >= 75) { color = "#D97706"; category = "良好"; }
    else if (overallScore >= 60) { color = "#D97706"; category = "及格"; }
    m_overallScoreLabel->setStyleSheet(QString("font-size: 48px; font-weight: bold; color: %1; background: #F0F8FF; border-radius: 10px; padding: 20px;").arg(color));
    m_scoreCategoryLabel->setText(category);

    // [NEW] Update NALU Tab Compliance Label
    if (m_naluComplianceLabel) {
        QString naluText = QString("NALU 合规性: %1分").arg(codec.naluCompliance, 0, 'f', 1);
        if (codec.naluCompliance >= 90) naluText += " (✅ 正常)";
        else if (codec.naluCompliance >= 60) naluText += " (⚠️ 存在缺失)";
        else naluText += " (❌ 严重违规)";
        m_naluComplianceLabel->setText(naluText);
    }

    // [NEW] Update Sub-labels (Incomplete Data Fix)
    if (m_transportScoreLabel) {
        m_transportScoreLabel->setText(QString("平滑度: %1 | 丢包率: %2% | 抖动: %3ms | RTT: %4ms")
            .arg(transport.smoothnessIndex, 0, 'f', 1)
            .arg(transport.packetLossRate, 0, 'f', 2)
            .arg(transport.jitterMs, 0, 'f', 1)
            .arg(transport.rttMs, 0, 'f', 0));
    }
    if (m_transportConfidenceLabel) {
        QString confStr = (transport.confidence == ConfidenceLevel::LevelA) ? "A" :
                         (transport.confidence == ConfidenceLevel::LevelB) ? "B" : "C";
        m_transportConfidenceLabel->setText(QString("传输综合评分: %1 (置信度: Level %2)")
            .arg(transport.overallScore, 0, 'f', 1)
            .arg(confStr));
    }
    if (m_codecScoreLabel) {
        m_codecScoreLabel->setText(QString("GOP稳定: %1 | I/P比例评分: %2")
            .arg(codec.gopStability, 0, 'f', 1)
            .arg(codec.iFrameRatioScore, 0, 'f', 1));
    }
    if (m_codecScoreLabel2) {
        m_codecScoreLabel2->setText(QString("NALU合规: %1 | 时序评分: %2")
            .arg(codec.naluCompliance, 0, 'f', 1)
            .arg(codec.timingSmoothness, 0, 'f', 1));
    }
    if (m_codecDetailsLabel) {
        QString modeStr = (codec.transmissionMode == ParameterSetMode::InBand) ? "带内 (In-Band)" :
                         (codec.transmissionMode == ParameterSetMode::OutOfBand) ? "带外 (SDP)" : "未知";
        m_codecDetailsLabel->setText(QString("码流综评: %1 | 传输模式: %2")
            .arg(codec.overallScore, 0, 'f', 1)
            .arg(modeStr));
    }
    if (m_complianceScoreLabel) {
        m_complianceScoreLabel->setText(QString("RFC: %1 | SDP: %2 | RTP: %3 | 时序: %4 | 异常: %5")
            .arg(compliance.rfcCompliance, 0, 'f', 1)
            .arg(compliance.sdpStandard, 0, 'f', 1)
            .arg(compliance.rtpCompliance, 0, 'f', 1)
            .arg(compliance.timingCorrectness, 0, 'f', 1)
            .arg(compliance.errorHandling, 0, 'f', 1));
    }
    
    // [NEW] Use the new deduction setter to handle history and colors
    setDeductions(compliance.deductionDetails);
}

void RTSPAnalysisPage::setDeductions(const QMap<QString, QString>& activeDeductions)
{
    if (!m_deductionList) return;

    // 1. Update historical tracking
    for (auto it = activeDeductions.begin(); it != activeDeductions.end(); ++it) {
        m_historicalDeductionKeys.insert(it.key());
        m_historicalDeductionDetails[it.key()] = it.value();
    }

    // 2. Refresh List View
    m_deductionList->clear();
    
    if (m_historicalDeductionKeys.isEmpty()) {
        m_deductionList->addItem("✅ 未发现协议违规项");
        return;
    }

    // Sort to keep UI stable
    QStringList allKeys = m_historicalDeductionKeys.values();
    allKeys.sort();

    for (const QString& key : allKeys) {
        QString text = QString("• %1: %2").arg(key, m_historicalDeductionDetails[key]);
        bool isActive = activeDeductions.contains(key);
        
        QListWidgetItem* item = new QListWidgetItem(text, m_deductionList);
        if (isActive) {
            item->setForeground(QColor("#D13438")); // Active: Red
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        } else {
            item->setForeground(QColor("#8E8E93")); // Historical: Grey
            item->setText(text + " (已修复/不再出现)");
        }
        m_deductionList->addItem(item);
    }
}

void RTSPAnalysisPage::setupDeductionContextMenu()
{
    if (!m_deductionList) return;
    QMenu menu(this);
    QAction* copyAllAct = menu.addAction("📋 复制全部建议");
    connect(copyAllAct, &QAction::triggered, this, &RTSPAnalysisPage::copyDeductionsToClipboard);
    
    QAction* exportAct = menu.addAction("📄 导出 Markdown 报告");
    connect(exportAct, &QAction::triggered, this, &RTSPAnalysisPage::exportDashboardMarkdown);
    
    menu.exec(QCursor::pos());
}

void RTSPAnalysisPage::copyDeductionsToClipboard()
{
    if (m_historicalDeductionKeys.isEmpty()) {
        QGuiApplication::clipboard()->setText("✅ 未发现协议违规项");
        return;
    }

    QString text = "--- RTSP 专家诊断建议 ---\n";
    QStringList allKeys = m_historicalDeductionKeys.values();
    allKeys.sort();
    for (const QString& key : allKeys) {
        text += QString("• %1: %2\n").arg(key, m_historicalDeductionDetails[key]);
    }
    QGuiApplication::clipboard()->setText(text);
    ModernMessageDialog::showInfo(this, "复制成功", "已将所有诊断建议复制到剪贴板");
}

void RTSPAnalysisPage::exportDashboardMarkdown()
{
    QString fileName = QFileDialog::getSaveFileName(this, "导出评估报告", 
        QString("rtsp_assessment_%1.md").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "Markdown Files (*.md)");
    
    if (fileName.isEmpty()) return;

    QString md;
    md += "# RTSP 质量评估报告\n\n";
    md += QString("- **分析时间**: %1\n").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
    md += QString("- **目标 URL**: %1\n\n").arg(m_urlInput ? m_urlInput->text() : "Unknown");

    md += "## 1. 综合诊断结论\n";
    md += QString("### **综合评分: %1 / 100** (%2)\n\n").arg(m_overallScoreLabel->text(), m_scoreCategoryLabel->text());

    md += "## 2. 核心指标明细\n";
    md += "| 分类 | 评分 | 核心指标数据 |\n";
    md += "| :--- | :--- | :--- |\n";
    md += QString("| 传输健康度 | %1 | %2 |\n").arg("N/A", m_transportScoreLabel ? m_transportScoreLabel->text() : "--");
    md += QString("| 码流合规性 | %1 | %2 |\n").arg("N/A", m_codecScoreLabel ? m_codecScoreLabel->text() : "--");
    md += QString("| 协议标准度 | %1 | %2 |\n").arg("N/A", m_complianceScoreLabel ? m_complianceScoreLabel->text() : "--");
    md.replace("-- | --", "N/A"); // Clean up
    md += "\n";

    md += "## 3. 扣分项与修复建议\n";
    if (m_historicalDeductionKeys.isEmpty()) {
        md += "> ✅ 未检测到明显的协议违规或传输异常。\n";
    } else {
        for (const QString& key : m_historicalDeductionKeys) {
            md += QString("- **%1**: %2\n").arg(key, m_historicalDeductionDetails[key]);
        }
    }
    md += "\n";

    md += "---\n";
    md += "### 📊 附录：RTSP 评分体系与权重说明\n";
    md += "1. **传输健康度 (35%)**: 基于应用层丢包率、抖动、平滑度计算。丢包率超过 3% 将触发严重扣分。\n";
    md += "2. **码流合规性 (35%)**: 评估 GOP 稳定性、I/P 帧比例及 SPS/PPS 传输模式。缺失关键参数集会导致解码失败。\n";
    md += "3. **协议标准度 (30%)**: 严格对比 RFC 2326/SDP/RTP 标准，检测字段缺失或异常响应，确保跨厂商播放兼容性。\n";
    md += "\n*报告由 RTSP Analyzer 自动生成。评分低于 60 分通常预示着流媒体服务存在架构级缺陷。*\n";

    QFile file(fileName);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        file.write(md.toUtf8());
        file.close();
        ModernMessageDialog::showInfo(this, "导出成功", "评估报告已保存至:\n" + fileName);
    }
}

bool RTSPAnalysisPage::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
        if (keyEvent->modifiers() & Qt::ControlModifier) {
            if (watched == m_packetTableView && keyEvent->key() == Qt::Key_C) {
                QModelIndexList rows = m_packetTableView->selectionModel()->selectedRows();
                if (rows.isEmpty()) return false;
                std::sort(rows.begin(), rows.end());
                QStringList text; text << "No.\tTime\tSource\tDestination\tProtocol\tLength\tInfo";
                for (const auto& idx : rows) text << m_expertModel->getRowText(idx.row());
                QGuiApplication::clipboard()->setText(text.join("\n"));
                return true;
            }
            if (watched == m_protocolTree && keyEvent->key() == Qt::Key_C) {
                QList<QTreeWidgetItem*> selected = m_protocolTree->selectedItems();
                if (selected.isEmpty()) return false;

                auto treeItemDepth = [](QTreeWidgetItem* item) -> int {
                    int d = 0; while (item && item->parent()) { ++d; item = item->parent(); } return d;
                };
                auto itemTextLine = [&](QTreeWidgetItem* item) -> QString {
                    return QString(treeItemDepth(item) * 2, ' ') + item->text(0);
                };

                QStringList lines;
                for (auto* it : selected) {
                    if (it) lines << itemTextLine(it);
                }
                QGuiApplication::clipboard()->setText(lines.join("\n"));
                return true;
            }
            QTableWidget* table = qobject_cast<QTableWidget*>(watched);
            if (table && keyEvent->key() == Qt::Key_C) {
                auto items = table->selectedItems(); if (items.isEmpty()) return false;
                QMap<int, QStringList> data; for (auto* it : items) data[it->row()].append(it->text());
                QStringList lines; for (int r : data.keys()) lines << data[r].join("\t");
                QGuiApplication::clipboard()->setText(lines.join("\n"));
                return true;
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

void RTSPAnalysisPage::onSdpParsed(const SDPInfo& sdpInfo)
{
    // Shadow Signal Upgrade: 合并而非覆盖
    // 两个 SDP 源: Analyzer(简陋,无fmtp) vs Player(丰富,有profileLevelId/sprop)
    // 保留更丰富的数据，避免简陋 SDP 覆盖掉完整 SDP
    auto makeTrackKey = [](const SDPMediaDesc& m) -> QString {
        if (!m.controlUrl.isEmpty()) return QString("control:%1").arg(m.controlUrl);
        return QString("%1|pt=%2|%3|%4")
            .arg(m.mediaType)
            .arg(m.payloadType)
            .arg(m.codec)
            .arg(m.clockRate);
    };

    auto isRich = [](const SDPMediaDesc& m) -> bool {
        if (!m.profileLevelId.isEmpty()) return true;
        if (!m.spropParameterSets.isEmpty()) return true;
        if (m.attributes.contains("sprop-vps") && !m.attributes.value("sprop-vps").isEmpty()) return true;
        if (m.attributes.contains("sprop-sps") && !m.attributes.value("sprop-sps").isEmpty()) return true;
        if (m.attributes.contains("sprop-pps") && !m.attributes.value("sprop-pps").isEmpty()) return true;
        return false;
    };

    SDPInfo merged = m_lastSdpInfo.mediaStreams.isEmpty() ? sdpInfo : m_lastSdpInfo;
    QMap<QString, int> keyToIndex;
    for (int i = 0; i < merged.mediaStreams.size(); ++i) {
        keyToIndex[makeTrackKey(merged.mediaStreams[i])] = i;
    }

    for (const auto& newMedia : sdpInfo.mediaStreams) {
        const QString key = makeTrackKey(newMedia);
        if (!keyToIndex.contains(key)) {
            merged.mediaStreams.push_back(newMedia);
            keyToIndex[key] = merged.mediaStreams.size() - 1;
            continue;
        }

        auto& dst = merged.mediaStreams[keyToIndex.value(key)];
        const bool newIsRich = isRich(newMedia);
        const bool dstIsRich = isRich(dst);

        if (dst.mediaType.isEmpty() && !newMedia.mediaType.isEmpty()) dst.mediaType = newMedia.mediaType;
        if (dst.port == 0 && newMedia.port != 0) dst.port = newMedia.port;
        if (dst.transport.isEmpty() && !newMedia.transport.isEmpty()) dst.transport = newMedia.transport;
        if (dst.payloadType == 0 && newMedia.payloadType != 0) dst.payloadType = newMedia.payloadType;
        if (dst.codec.isEmpty() && !newMedia.codec.isEmpty()) dst.codec = newMedia.codec;
        if (dst.clockRate == 0 && newMedia.clockRate != 0) dst.clockRate = newMedia.clockRate;
        if (dst.controlUrl.isEmpty() && !newMedia.controlUrl.isEmpty()) dst.controlUrl = newMedia.controlUrl;

        if (dst.profileLevelId.isEmpty() || (newIsRich && !dstIsRich)) {
            if (!newMedia.profileLevelId.isEmpty()) dst.profileLevelId = newMedia.profileLevelId;
        }
        if (dst.spropParameterSets.isEmpty() || (newIsRich && !dstIsRich)) {
            if (!newMedia.spropParameterSets.isEmpty()) dst.spropParameterSets = newMedia.spropParameterSets;
        }

        if (!newMedia.attributes.isEmpty()) {
            for (auto it = newMedia.attributes.constBegin(); it != newMedia.attributes.constEnd(); ++it) {
                if (!dst.attributes.contains(it.key()) || dst.attributes.value(it.key()).isEmpty() || (newIsRich && !dstIsRich)) {
                    dst.attributes[it.key()] = it.value();
                }
            }
        }
    }

    updateSDPTranslation(merged);
    m_lastSdpInfo = merged;
}

// ============================================================================
// GopBarWidget Implementation (Sprint 4 Enhanced)
// ============================================================================

void GopBarWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (m_history.isEmpty()) {
        painter.fillRect(rect(), QColor("#F5F5F7"));
        painter.setPen(QColor("#8E8E93"));
        painter.drawText(rect(), Qt::AlignCenter, "等待 GOP 数据链路同步...");
        return;
    }

    painter.fillRect(rect(), QColor("#F5F5F7"));

    const double W = width();
    const double H = height();
    const int leftMargin = 100;    // 增加标题宽度以适应文字
    
    // --- 严谨的数学布局模型 ---
    // 1. 下层 Ribbon 占据底部 30%，但高度限制在 20-25px 之间
    int ribbonH = qBound(20, static_cast<int>(H * 0.25), 25);
    int ribbonY = H - ribbonH - 5; // 距离最底部留 5px

    // 2. 上层 Bar 占据顶部空间，并留出 8px 的物理间隙
    int mainGap = 8;
    int mainBarY = 10;
    int mainBarH = ribbonY - mainBarY - mainGap;
    if (mainBarH < 20) mainBarH = 20; // 极小高度保底

    // --- 绘制左侧行标题 (Legend) ---
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#EBEBED"));
    painter.drawRect(0, 0, leftMargin - 10, H);

    painter.setPen(QColor("#4B4B4B"));
    painter.setFont(QFont("Segoe UI", 9, QFont::Bold));
    painter.drawText(QRect(5, mainBarY, leftMargin-15, mainBarH), Qt::AlignRight | Qt::AlignVCenter, "GOP 体积流");
    painter.drawText(QRect(5, ribbonY, leftMargin-15, ribbonH), Qt::AlignRight | Qt::AlignVCenter, "传输诊断");

    qint64 totalBytes = 0;
    for (const auto& nalu : m_history) totalBytes += nalu.size;
    if (totalBytes == 0) return;

    double drawAreaW = W - leftMargin;
    double effectiveW = drawAreaW * m_zoomFactor;
    double currentX = W - m_panOffsetPx;

    RTSPAnalysisPage* page = qobject_cast<RTSPAnalysisPage*>(window());
    if (!page) {
        QWidget* p = parentWidget();
        while (p) {
            page = qobject_cast<RTSPAnalysisPage*>(p);
            if (page) break;
            p = p->parentWidget();
        }
    }

    for (int i = m_history.size() - 1; i >= 0; --i) {
        const auto& nalu = m_history[i];
        double blockW = (double)nalu.size / totalBytes * effectiveW;
        currentX -= blockW;
        
        if (currentX + blockW > leftMargin && currentX < W) {
            double drawX = qMax((double)leftMargin, currentX);
            double drawW = blockW - (drawX - currentX);
            if (drawX + drawW > W) drawW = W - drawX;

            if (drawW > 0.5) {
                // --- A. GOP 边界强化 (加粗高亮隔离) ---
                if (nalu.type == NALUType::IDR) {
                    // 绘制一个 3px 宽的逻辑隔离带
                    painter.fillRect(QRectF(drawX - 4, 0, 3, H), QColor("#D2D2D7"));
                    painter.setPen(QColor("#FFFFFF"));
                    painter.drawLine(QPointF(drawX - 1, 0), QPointF(drawX - 1, H));
                }

                // --- B. 绘制主柱体 (Apple 玻璃质感) ---
                QColor baseColor;
                switch (nalu.type) {
                    case NALUType::IDR:     baseColor = QColor("#FF3B30"); break; 
                    case NALUType::SPS:
                    case NALUType::PPS:     baseColor = QColor("#34C759"); break; 
                    default:                baseColor = QColor("#007AFF"); break; 
                }

                QLinearGradient grad(drawX, mainBarY, drawX, mainBarY + mainBarH);
                grad.setColorAt(0, baseColor.lighter(115));
                grad.setColorAt(0.5, baseColor);
                grad.setColorAt(1, baseColor.darker(110));

                QRectF barRect(drawX, mainBarY, drawW - 1.0, mainBarH);
                painter.setPen(Qt::NoPen);
                painter.setBrush(grad);
                painter.drawRoundedRect(barRect, 2, 2);

                // --- C. 绘制诊断 Ribbon (胶囊化标签) ---
                QRectF ribbonRect(drawX, ribbonY, drawW - 1.0, ribbonH);
                painter.fillRect(ribbonRect, QColor("#F2F2F7")); // 浅灰色底

                if (page && page->packetManager()) {
                    // --- Shadow Signal Upgrade: 三色诊断 Ribbon ---
                    // 基于 PacketSummary::Health 字段：HEALTHY / DAMAGED / CRITICAL
                    // 不再显示 "SHADOW" 标签，改用颜色传达诊断结论

                    // 鲜活度检测 (保留断流超时检测)
                    const qint64 now = QDateTime::currentMSecsSinceEpoch();
                    const bool backendConnected = page->m_probeClient && page->m_probeClient->isConnected();
                    const bool dataTimeout = page->m_useBackendTruth && backendConnected
                        && (page->m_lastBackendDataTime > 0)
                        && ((now - page->m_lastBackendDataTime) > 3000);

                    // 优先使用 Shadow Signal 的 Health 状态
                    auto frameHealth = page->packetManager()->getFrameHealthStatus(nalu.videoFrameNo);
                    uint16_t frameLoss = page->packetManager()->getFrameLossCount(nalu.videoFrameNo);

                    // 诊断日志：每 50 帧记录一次
                    static int s_gopBarDiagCount = 0;
                    if (++s_gopBarDiagCount % 50 == 1) {
                        qDebug() << "[GopBar] frameNo=" << nalu.videoFrameNo
                                 << "type=" << nalu.typeName << "key=" << nalu.isKeyFrame
                                 << "health=" << frameHealth << "loss=" << frameLoss;
                    }

                    // 兼容：如果 Probe 数据存在且更新，也检查 legacy health map
                    QVector<int> legacyHealth = page->packetManager()->getFrameHealthMap(nalu.videoFrameNo);
                    int probeLoss = 0;
                    int probeDisorder = 0;
                    for (int s : legacyHealth) {
                        if (s == 1) probeLoss++;
                        else if (s == 2) probeDisorder++;
                    }
                    // Probe 数据可以升级诊断级别
                    if (probeLoss > 0 && frameHealth == PacketSummary::HEALTHY) {
                        frameHealth = (nalu.type == NALUType::IDR) ? PacketSummary::CRITICAL : PacketSummary::DAMAGED;
                    }
                    if (probeLoss > 0) frameLoss = qMax(frameLoss, static_cast<uint16_t>(probeLoss));

                    if (frameHealth == PacketSummary::CRITICAL || dataTimeout) {
                        // 大红色 (#DC3545): 受损 IDR / 断流 -> 必然花屏
                        painter.fillRect(ribbonRect, QColor("#DC3545"));
                        painter.setBrush(QColor("#DC3545"));
                        QPolygonF tri;
                        tri << QPointF(drawX + drawW/2, ribbonY - 6)
                            << QPointF(drawX + drawW/2 - 5, ribbonY)
                            << QPointF(drawX + drawW/2 + 5, ribbonY);
                        painter.drawPolygon(tri);

                        if (drawW > 35) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter,
                                dataTimeout ? "TIMEOUT" : QString("L:%1").arg(frameLoss));
                        }
                    } else if (frameHealth == PacketSummary::DAMAGED) {
                        // 橙黄色 (#FD7E14): 受损 P 帧 -> 马赛克/残影警告
                        painter.fillRect(ribbonRect, QColor("#FD7E14"));
                        painter.setBrush(QColor("#FD7E14"));

                        QPolygonF tri;
                        tri << QPointF(drawX + drawW/2, ribbonY - 6)
                            << QPointF(drawX + drawW/2 - 5, ribbonY)
                            << QPointF(drawX + drawW/2 + 5, ribbonY);
                        painter.drawPolygon(tri);

                        if (drawW > 50) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter,
                                frameLoss > 0 ? QString("L:%1").arg(frameLoss) : "DAMAGED");
                        } else if (drawW > 25) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter, "D!");
                        }
                    } else {
                        // 绿色: 完整帧
                        // 深绿色 (#28A745) 用于 IDR, 浅绿色 (#94D3A2) 用于 P 帧
                        QColor greenColor = (nalu.type == NALUType::IDR) ? QColor("#28A745") : QColor("#94D3A2");
                        painter.fillRect(ribbonRect, greenColor);

                        if (drawW > 50) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter, "OK");
                        } else if (drawW > 25) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter, "✓");
                        }
                    }
                }

                // --- D. 帧类型标注 ---
                if (drawW > 20) {
                    painter.setPen(Qt::white);
                    painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
                    painter.drawText(barRect, Qt::AlignCenter, (nalu.type == NALUType::IDR ? "I" : "P"));
                }
            }
        }
    }
}

void GopBarWidget::wheelEvent(QWheelEvent* event)
{
    if (event->angleDelta().y() > 0) m_zoomFactor *= 1.2;
    else m_zoomFactor /= 1.2;
    m_zoomFactor = qBound(0.2, m_zoomFactor, 10.0);
    update();
}

void GopBarWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_lastMousePos = event->pos();
    }
}

void GopBarWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging) {
        int deltaX = event->pos().x() - m_lastMousePos.x();
        m_panOffsetPx -= deltaX;
        m_lastMousePos = event->pos();
        update();
    }
}

void GopBarWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) m_dragging = false;
}

} // namespace nccs
