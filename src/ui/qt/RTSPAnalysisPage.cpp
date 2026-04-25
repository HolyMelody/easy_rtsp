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
#include <QMutex>
#include <QMutexLocker>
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
#ifdef QT_WEBENGINE_AVAILABLE
#include <QWebEngineView>
#endif
#include <memory>

namespace nccs {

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
#ifdef QT_WEBENGINE_AVAILABLE
    , m_sequenceView(nullptr)
#endif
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
    , m_codecScoreLabel2(nullptr)
    , m_envPanel(nullptr)
    , m_tsharkStatusLabel(nullptr)
    , m_npcapStatusLabel(nullptr)
    , m_expertAnalysisWidget(nullptr)
    , m_expertStackedWidget(nullptr)
    , m_expertPlaceholderPage(nullptr)
    , m_expertActivePage(nullptr)
    , m_ifaceSelector(nullptr)
    , m_initExpertBtn(nullptr)
    , m_startCaptureBtn(nullptr)
    , m_freezeBtn(nullptr)
    , m_autoScrollCheck(nullptr)
    , m_savePcapCheck(nullptr)
    , m_expertProgressBar(nullptr)
    , m_expertStatusLabel(nullptr)
    , m_filterProtocol(nullptr)
    , m_filterSrc(nullptr)
    , m_filterDst(nullptr)
    , m_filterInfo(nullptr)
    , m_expertPacketTable(nullptr)
    , m_protocolPie(nullptr)
    , m_naluTimelineWidget(nullptr)
    , m_naluTable(nullptr)
    , m_naluAutoScrollBtn(nullptr)
    , m_naluBatchTimer(nullptr)
    , m_periodicUpdateTimer(nullptr)
    , m_gopHealthLabel(nullptr)
    , m_gopIntervalLabel(nullptr)
    , m_gopCountLabel(nullptr)
    , m_gopPatternLabel(nullptr)
    , m_metadataLabel(nullptr)
    , m_lossDetailsLabel(nullptr)
    , m_gopBarWidget(nullptr)
    , m_gopStatsLabel(nullptr)
    , m_tshark(nullptr)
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

    m_tshark = new TSharkProcess(this);
    connect(m_tshark, &TSharkProcess::packetReceived, this, [this](const TSharkPacket& pkt) {
        QMutexLocker locker(&m_throttleMutex);
        m_throttleQueue.append(pkt);
        if (m_throttleQueue.size() > 2000) {
            m_throttleQueue.removeFirst();
        }
    });

    m_throttleTimer.setInterval(200); // 5 FPS - Throttling
    connect(&m_throttleTimer, &QTimer::timeout, this, &RTSPAnalysisPage::onExpertUpdateTimer);

    connect(m_tshark, &TSharkProcess::packetsReceivedBatch, this, &RTSPAnalysisPage::onTsharkPacketsBatchReceived, Qt::QueuedConnection);
    connect(m_tshark, &TSharkProcess::analysisFinished, this, &RTSPAnalysisPage::onTsharkAnalysisFinished);
    connect(m_tshark, &TSharkProcess::errorOccurred, this, [this](const QString& error) {
        ModernMessageDialog::showError(this, "TShark 分析错误", error);
    });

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
    qDebug() << "[RTSPAnalysisPage] ===== 开始分析按钮被点击 =====";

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

    if (m_isAnalyzing) {
        qDebug() << "[RTSPAnalysisPage] 正在分析中，先停止当前分析";
        // 如果已经在分析，先停止
        m_analyzer->stopAnalysis();
        m_videoWidget->stop();
    }

    // Reset UI
    qDebug() << "[RTSPAnalysisPage] Resetting UI state";
    m_signalingTable->setRowCount(0);
    m_sdpTranslationText->clear();
    m_statusLabel->setText(QString("Connecting to: %1").arg(url));

    // Start analysis first so FFmpeg av_log callback is installed before the RTSP handshake
    qDebug() << "[RTSPAnalysisPage] Calling m_analyzer->startAnalysis";
    m_analyzer->startAnalysis(url);

    // Start video playback
    qDebug() << "[RTSPAnalysisPage] Starting video playback";
    m_videoWidget->play(url);
    
    m_isAnalyzing = true;

    qDebug() << "[RTSPAnalysisPage] ===== onPlayClicked completed =====";
}

void RTSPAnalysisPage::onPauseClicked()
{
    if (!m_isAnalyzing) {
        return;
    }

    m_analyzer->stopAnalysis();
    m_tshark->stopCapture();
    m_playButton->setEnabled(true);
    m_isAnalyzing = false;
    m_statusLabel->setText("已暂停");
}
void RTSPAnalysisPage::onSignalingRecordCaptured(const SignalingRecord& record)
{
    qDebug() << "[RTSPAnalysisPage] onSignalingRecordCaptured:" << record.method
             << "direction:" << record.direction
             << "statusCode:" << record.statusCode
             << "latency:" << record.latencyMs;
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
    if (record.direction == "C->S") {
        directionItem->setForeground(QColor("#0F6CBD"));
    } else {
        directionItem->setForeground(QColor("#107C10"));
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
        statusCodeItem->setForeground(QColor("#107C10"));
    } else if (record.statusCode >= 400) {
        statusCodeItem->setForeground(QColor("#D13438"));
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
#ifdef QT_WEBENGINE_AVAILABLE
    if (!m_sequenceView || !m_analyzer) return;

    QVector<SignalingRecord> records = m_analyzer->getSignalingRecords();
    const QString mermaidCode = generateMermaidScript(records);
    
    // Check if we need to initialize the page (using a more reliable check than static)
    m_sequenceView->page()->runJavaScript("typeof window.updateDiagram", [this, mermaidCode](const QVariant &v){
        if (v.toString() != "function") {
            // Page not ready or reloaded, set full HTML
            QString html = R"(
                <!DOCTYPE html>
                <html>
                <head>
                    <meta charset="utf-8">
                    <script src="https://cdn.jsdelivr.net/npm/mermaid/dist/mermaid.min.js"></script>
                    <style>
                        body { background-color: #FFFFFF; margin: 0; padding: 12px; font-family: 'Segoe UI', Arial; color: #1D1D1F; }
                        #diagram-container { min-height: 100vh; display: flex; flex-direction: column; }
                        #diagram { background-color: #FFFFFF; width: 100%; flex-grow: 1; }
                    </style>
                </head>
                <body>
                    <div id="diagram-container">
                        <div id="diagram" class="mermaid">%1</div>
                    </div>
                    <script>
                        mermaid.initialize({ startOnLoad: true, theme: 'default', securityLevel: 'loose', logLevel: 'error' });
                        
                        window.updateDiagram = function(code) {
                            const element = document.getElementById('diagram');
                            const container = document.body;
                            const isAtBottom = (window.innerHeight + window.scrollY) >= document.documentElement.scrollHeight - 50;
                            
                            element.removeAttribute('data-processed');
                            element.innerHTML = code;
                            
                            mermaid.render('temp-id-' + Date.now(), code).then(({svg}) => {
                                element.innerHTML = svg;
                                if (isAtBottom) {
                                    window.scrollTo(0, document.documentElement.scrollHeight);
                                }
                            }).catch(err => {
                                element.innerHTML = '<pre>' + code + '</pre>';
                            });
                        };
                    </script>
                </body>
                </html>
            )";
            m_sequenceView->setHtml(html.arg(mermaidCode), QUrl("about:blank"));
        } else {
            // Page is ready, just update via JS to preserve scroll
            QString escapedCode = mermaidCode;
            escapedCode.replace("`", "\\`").replace("$", "\\$");
            QString js = QString("window.updateDiagram(`%1`);").arg(escapedCode);
            m_sequenceView->page()->runJavaScript(js);
        }
    });
#endif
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

    setupExpertAnalysisArea();
    qDebug() << "[RTSPAnalysisPage] Expert analysis widget:" << m_expertAnalysisWidget;

    setupNaluTimelineArea();
    qDebug() << "[RTSPAnalysisPage] NALU timeline widget:" << m_naluTimelineWidget;

    m_analysisTabs->addTab(m_sequenceDiagramWidget, "序列图");
    m_analysisTabs->addTab(m_signalingViewWidget, "信令记录");
    m_analysisTabs->addTab(m_sdpTranslationWidget, "SDP翻译");
    m_analysisTabs->addTab(m_expertAnalysisWidget, "专家模式");
    m_analysisTabs->addTab(m_naluTimelineWidget, "NALU 泳道图");
    m_analysisTabs->addTab(m_qosChartsWidget, "QoS图表");
    m_analysisTabs->addTab(m_scoreDashboardWidget, "评估仪表盘");

    qDebug() << "[RTSPAnalysisPage] Added all tabs, tab count:" << m_analysisTabs->count();
}

void RTSPAnalysisPage::setupSequenceDiagramArea()
{
    qDebug() << "[RTSPAnalysisPage] Setting up sequence diagram area (WebEngine)";
    m_sequenceDiagramWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_sequenceDiagramWidget);
    layout->setContentsMargins(0, 0, 0, 0);

#ifdef QT_WEBENGINE_AVAILABLE
    m_sequenceView = new QWebEngineView(m_sequenceDiagramWidget);
    layout->addWidget(m_sequenceView);
    updateSequenceDiagram(); // Initial load
#else
    auto* label = new QLabel("QtWebEngine Not Available", m_sequenceDiagramWidget);
    label->setAlignment(Qt::AlignCenter);
    layout->addWidget(label);
#endif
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
        "QTableWidget::item:selected { background-color: #E8F4FD; color: #0F6CBD; }"
        "QHeaderView::section { background-color: #F8F9FA; color: #333333; padding: 8px; border: none; border-bottom: 2px solid #E5E5E5; font-weight: 600; }"
        "QTableWidget::item:alternate { background-color: #FAFBFC; }"
    );
    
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
        auto* typeItem = new QTableWidgetItem(info.typeName);
        auto* sizeItem = new QTableWidgetItem(QString::number(info.size));

        ptsItem->setTextAlignment(Qt::AlignCenter);
        typeItem->setTextAlignment(Qt::AlignCenter);
        sizeItem->setTextAlignment(Qt::AlignCenter);

        typeItem->setForeground(QColor("#D13438"));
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

void RTSPAnalysisPage::setupExpertAnalysisArea()
{
    m_expertAnalysisWidget = new QWidget(this);
    auto* mainLayout = new QVBoxLayout(m_expertAnalysisWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    m_expertStackedWidget = new QStackedWidget(m_expertAnalysisWidget);
    
    // --- Page 0: Placeholder ---
    m_expertPlaceholderPage = new QWidget();
    auto* placeholderLayout = new QVBoxLayout(m_expertPlaceholderPage);
    placeholderLayout->setAlignment(Qt::AlignCenter);
    placeholderLayout->setSpacing(20);

    auto* iconLabel = new QLabel("🔭", m_expertPlaceholderPage);
    iconLabel->setStyleSheet("font-size: 64px;");
    placeholderLayout->addWidget(iconLabel, 0, Qt::AlignCenter);

    auto* infoLabel = new QLabel("专家模式尚未初始化\n包含底层抓包、网卡探测等高能耗功能", m_expertPlaceholderPage);
    infoLabel->setAlignment(Qt::AlignCenter);
    infoLabel->setStyleSheet("font-size: 14px; color: #666666; line-height: 1.5;");
    placeholderLayout->addWidget(infoLabel);

    m_initExpertBtn = new QPushButton("🚀 立即初始化专家模式", m_expertPlaceholderPage);
    m_initExpertBtn->setMinimumSize(220, 45);
    m_initExpertBtn->setCursor(Qt::PointingHandCursor);
    m_initExpertBtn->setStyleSheet(R"(
        QPushButton {
            background-color: #007AFF; color: white; border-radius: 8px; font-weight: bold; font-size: 14px;
        }
        QPushButton:hover { background-color: #0063CC; }
    )");
    connect(m_initExpertBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onInitExpertMode);
    placeholderLayout->addWidget(m_initExpertBtn, 0, Qt::AlignCenter);

    m_expertProgressBar = new QProgressBar(m_expertPlaceholderPage);
    m_expertProgressBar->setFixedWidth(300);
    m_expertProgressBar->setRange(0, 0); // Indeterminate
    m_expertProgressBar->hide();
    placeholderLayout->addWidget(m_expertProgressBar, 0, Qt::AlignCenter);

    // --- Page 1: Active View ---
    m_expertActivePage = new QWidget();
    auto* activeLayout = new QVBoxLayout(m_expertActivePage);
    activeLayout->setContentsMargins(12, 12, 12, 12);
    activeLayout->setSpacing(12);

    // 1. Top Control Bar
    auto* topControlBar = new QHBoxLayout();
    topControlBar->setSpacing(10);

    m_ifaceSelector = new QComboBox(m_expertActivePage);
    m_ifaceSelector->setMinimumWidth(200);
    topControlBar->addWidget(new QLabel("接口:", m_expertActivePage));
    topControlBar->addWidget(m_ifaceSelector);

    m_startCaptureBtn = new QPushButton("开始抓包", m_expertActivePage);
    m_startCaptureBtn->setCheckable(true);
    m_startCaptureBtn->setStyleSheet("QPushButton { padding: 6px 15px; border-radius: 4px; background: #f0f0f0; border: 1px solid #ccc; } QPushButton:checked { background: #FF3B30; color: white; }");
    connect(m_startCaptureBtn, &QPushButton::toggled, this, &RTSPAnalysisPage::onExpertCaptureToggled);
    topControlBar->addWidget(m_startCaptureBtn);

    m_autoScrollCheck = new QCheckBox("实时滚动", m_expertActivePage);
    m_autoScrollCheck->setChecked(true);
    topControlBar->addWidget(m_autoScrollCheck);

    m_savePcapCheck = new QCheckBox("保存 PCAP", m_expertActivePage);
    topControlBar->addWidget(m_savePcapCheck);

    m_freezeBtn = new QPushButton("❄️ 冻结视图", m_expertActivePage);
    m_freezeBtn->setCheckable(true);
    topControlBar->addWidget(m_freezeBtn);

    topControlBar->addStretch();
    
    auto* exportCsvBtn = new QPushButton("导出 CSV", m_expertActivePage);
    exportCsvBtn->setStyleSheet("padding: 6px 12px; color: #107C10; border: 1px solid #107C10; border-radius: 4px;");
    connect(exportCsvBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onExportExpertCsv);
    topControlBar->addWidget(exportCsvBtn);

    auto* importBtn = new QPushButton("导入 Pcap", m_expertActivePage);
    connect(importBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onImportPcap);
    topControlBar->addWidget(importBtn);

    activeLayout->addLayout(topControlBar);

    // 2. Session Summary Dashboard (Middle)
    auto* summaryPanel = new QGroupBox("会话概览", m_expertActivePage);
    summaryPanel->setMaximumHeight(130);
    auto* summaryLayout = new QHBoxLayout(summaryPanel);
    
    auto* statsGrid = new QGridLayout();
    m_expertStatusLabel = new QLabel("就绪 | 等待抓包...", m_expertActivePage);
    m_expertStatusLabel->setStyleSheet("font-size: 13px; font-weight: 600; color: #007AFF;");
    statsGrid->addWidget(m_expertStatusLabel, 0, 0);
    summaryLayout->addLayout(statsGrid, 1);

    m_protocolPie = new ProtocolPieWidget(m_expertActivePage);
    summaryLayout->addWidget(m_protocolPie, 0, Qt::AlignRight);
    activeLayout->addWidget(summaryPanel);

    // 3. Independent Filter Bar (Excel Style)
    auto* filterBar = new QHBoxLayout();
    filterBar->setSpacing(8);
    auto createFilterInput = [&](const QString& placeholder, QLineEdit** outPtr) {
        *outPtr = new QLineEdit(m_expertActivePage);
        (*outPtr)->setPlaceholderText(placeholder);
        (*outPtr)->setClearButtonEnabled(true);
        (*outPtr)->setStyleSheet("QLineEdit { padding: 4px; border: 1px solid #DDD; border-radius: 4px; background: white; font-size: 11px; }");
        connect(*outPtr, &QLineEdit::textChanged, this, &RTSPAnalysisPage::onExpertFilterChanged);
        return *outPtr;
    };

    filterBar->addWidget(new QLabel("🔍 快速筛选:", m_expertActivePage));
    filterBar->addWidget(createFilterInput("协议...", &m_filterProtocol), 1);
    filterBar->addWidget(createFilterInput("源地址...", &m_filterSrc), 2);
    filterBar->addWidget(createFilterInput("目的地址...", &m_filterDst), 2);
    filterBar->addWidget(createFilterInput("信息关键字...", &m_filterInfo), 4);
    
    auto* clearFiltersBtn = new QPushButton("清除", m_expertActivePage);
    clearFiltersBtn->setFixedWidth(60);
    connect(clearFiltersBtn, &QPushButton::clicked, this, [this]() {
        m_filterProtocol->clear(); m_filterSrc->clear(); m_filterDst->clear(); m_filterInfo->clear();
    });
    filterBar->addWidget(clearFiltersBtn);
    activeLayout->addLayout(filterBar);

    // 4. Main Table (Bottom)
    m_expertPacketTable = new QTableWidget(m_expertActivePage);
    m_expertPacketTable->setColumnCount(6);
    m_expertPacketTable->setHorizontalHeaderLabels({"帧号", "相对时间", "协议", "源地址", "目的地址", "信息"});
    m_expertPacketTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_expertPacketTable->horizontalHeader()->setStretchLastSection(true);
    m_expertPacketTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_expertPacketTable->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_expertPacketTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_expertPacketTable->setAlternatingRowColors(true);
    m_expertPacketTable->setStyleSheet(R"(
        QTableWidget { 
            border: 1px solid #E5E5E5; 
            border-radius: 8px; 
            background-color: #FFFFFF; 
            alternate-background-color: #F8F9FA;
            gridline-color: #F0F0F0;
        }
        QTableWidget::item { color: #1D1D1F; }
        QTableWidget::item:selected { background-color: #007AFF; color: #FFFFFF; }
    )");
    
    // Install event filter for Ctrl+C support
    m_expertPacketTable->installEventFilter(this);
    
    activeLayout->addWidget(m_expertPacketTable, 1);

    QWidget* statusBarContainer = new QWidget(m_expertActivePage);
    statusBarContainer->setFixedHeight(2); // Hidden but keep pointer valid if needed
    statusBarContainer->hide();
    activeLayout->addWidget(statusBarContainer);

    m_expertStackedWidget->addWidget(m_expertPlaceholderPage);
    m_expertStackedWidget->addWidget(m_expertActivePage);
    
    mainLayout->addWidget(m_expertStackedWidget);
}

void RTSPAnalysisPage::onInitExpertMode()
{
    m_initExpertBtn->setEnabled(false);
    m_expertProgressBar->show();
    
    // Async init
    QTimer::singleShot(500, this, [this]() {
        auto status = EnvironmentChecker::checkAll();
        if (status.tsharkAvailable) {
            m_tshark->setTSharkPath(status.tsharkPath);
            m_tshark->cacheInterfaceList();
            
            QStringList ifaces = m_tshark->getInterfaceList();
            m_ifaceSelector->clear();
            m_ifaceSelector->addItems(ifaces);
            
            // Try to auto-select the best interface
            QUrl url(m_urlInput->text());
            QString host = url.host();
            if (!host.isEmpty()) {
                QString bestIfaceIdx = m_tshark->detectInterfaceForHost(host);
                if (!bestIfaceIdx.isEmpty()) {
                    for (int i = 0; i < m_ifaceSelector->count(); ++i) {
                        if (m_ifaceSelector->itemText(i).startsWith(bestIfaceIdx + ".")) {
                            m_ifaceSelector->setCurrentIndex(i);
                            break;
                        }
                    }
                }
            }
            
            m_expertStackedWidget->setCurrentIndex(1);
        } else {
            ModernMessageDialog::showError(this, "初始化失败", "未检测到 TShark 环境，请安装后重试。");
            m_initExpertBtn->setEnabled(true);
            m_expertProgressBar->hide();
        }
    });
}

void RTSPAnalysisPage::onExpertCaptureToggled()
{
    bool start = m_startCaptureBtn->isChecked();
    m_isExpertCapturing = start;
    
    if (start) {
        m_startCaptureBtn->setText("停止抓包");
        m_expertPacketTable->setRowCount(0);
        m_expertTotalPackets = 0;
        m_expertLossPackets = 0;
        m_expertDisorderPackets = 0;
        
        m_countRtp = 0;
        m_countRtsp = 0;
        m_countRtcp = 0;
        m_countOther = 0;
        if (m_protocolPie) m_protocolPie->setData(0, 0, 0, 0);

        m_throttleQueue.clear();
        m_throttleTimer.start();

        // Prepare PCAP save path only if checked
        bool savePcap = m_savePcapCheck->isChecked();
        if (savePcap) {
            QDir().mkpath("logs/pcaps");
            m_lastExpertPcapPath = QString("logs/pcaps/expert_raw_%1.pcap")
                .arg(QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss"));
            m_expertStatusLabel->setText("正在抓包 (保存至 PCAP)... ");
        } else {
            m_lastExpertPcapPath.clear();
            m_expertStatusLabel->setText("正在抓包 (仅分析)... ");
        }
        
        // Start capture logic
        QUrl url(m_urlInput->text());
        QString host = url.host();
        QString iface = m_ifaceSelector->currentText();
        // Extract index from "1. Interface Name"
        if (iface.contains(".")) iface = iface.split(".").first();
        
        QString filter = QString("host %1 and (port 554 or udp)").arg(host.isEmpty() ? "" : host);
        m_tshark->startLiveCapture(iface, filter, m_lastExpertPcapPath);
        m_statusLabel->setText(savePcap ? "专家抓包中 (保存 PCAP)..." : "专家抓包中...");
    } else {
        m_startCaptureBtn->setText("开始抓包");
        m_tshark->stopCapture();
        m_throttleTimer.stop();
        
        if (!m_lastExpertPcapPath.isEmpty()) {
            m_expertStatusLabel->setText(QString("抓包停止 | 文件: %1").arg(m_lastExpertPcapPath));
            m_statusLabel->setText("专家抓包已停止，PCAP 已保存");
            ModernMessageDialog::showInfo(this, "抓包保存成功", 
                QString("原始数据包已成功保存到：\n%1").arg(m_lastExpertPcapPath));
        } else {
            m_expertStatusLabel->setText("就绪 | 抓包已停止");
            m_statusLabel->setText("专家抓包已停止");
        }
    }
}

void RTSPAnalysisPage::onExpertFreezeToggled()
{
    m_renderFrozen = m_freezeBtn->isChecked();
    m_freezeBtn->setText(m_renderFrozen ? "🧊 恢复视图" : "❄️ 冻结视图");
}

void RTSPAnalysisPage::onExpertAutoScrollToggled()
{
    // Checkbox state is handled by Qt
}

void RTSPAnalysisPage::onExportExpertCsv()
{
    if (!m_expertPacketTable || m_expertPacketTable->rowCount() == 0) {
        ModernMessageDialog::showWarning(this, "导出 CSV", "没有可导出的报文数据。");
        return;
    }

    QString filePath = QFileDialog::getSaveFileName(
        this,
        "导出专家模式报文 (CSV)",
        QString("expert_packets_%1.csv").arg(QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss")),
        "CSV 文件 (*.csv)"
    );

    if (filePath.isEmpty()) return;

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        ModernMessageDialog::showError(this, "导出失败", "无法创建文件: " + file.errorString());
        return;
    }

    QTextStream out(&file);
    // BOM for Excel UTF-8 support
    out.setGenerateByteOrderMark(true);

    // Headers
    QStringList headers;
    for (int c = 0; c < m_expertPacketTable->columnCount(); ++c) {
        headers << "\"" + m_expertPacketTable->horizontalHeaderItem(c)->text() + "\"";
    }
    out << headers.join(",") << "\n";

    // Data (Only visible rows)
    int exportedCount = 0;
    for (int r = 0; r < m_expertPacketTable->rowCount(); ++r) {
        if (m_expertPacketTable->isRowHidden(r)) continue;

        QStringList rowItems;
        for (int c = 0; c < m_expertPacketTable->columnCount(); ++c) {
            auto* item = m_expertPacketTable->item(r, c);
            QString text = item ? item->text() : "";
            // Escape quotes and wrap in quotes
            text.replace("\"", "\"\"");
            rowItems << "\"" + text + "\"";
        }
        out << rowItems.join(",") << "\n";
        exportedCount++;
    }

    file.close();
    ModernMessageDialog::showInfo(this, "导出成功", QString("已成功导出 %1 条报文到:\n%2").arg(exportedCount).arg(filePath));
}

void RTSPAnalysisPage::onExpertUpdateTimer()
{
    if (!m_isExpertCapturing || m_renderFrozen) return;

    QVector<TSharkPacket> batch;
    {
        QMutexLocker locker(&m_throttleMutex);
        if (m_throttleQueue.isEmpty()) return;
        batch.swap(m_throttleQueue);
    }

    // Disable updates during bulk insertion
    m_expertPacketTable->setUpdatesEnabled(false);
    
    for (const auto& pkt : batch) {
        addExpertPacketToTable(pkt);
    }
    
    m_expertPacketTable->setUpdatesEnabled(true);
    
    // Final UI refresh
    if (m_protocolPie) {
        m_protocolPie->setData(m_countRtp, m_countRtsp, m_countRtcp, m_countOther);
    }
}

void RTSPAnalysisPage::onExpertFilterChanged()
{
    applyExpertFilters();
}

void RTSPAnalysisPage::applyExpertFilters()
{
    if (!m_expertPacketTable) return;

    QString protoFilter = m_filterProtocol->text().trimmed().toLower();
    QString srcFilter = m_filterSrc->text().trimmed().toLower();
    QString dstFilter = m_filterDst->text().trimmed().toLower();
    QString infoFilter = m_filterInfo->text().trimmed().toLower();

    m_expertPacketTable->setUpdatesEnabled(false);
    for (int i = 0; i < m_expertPacketTable->rowCount(); ++i) {
        bool match = true;
        if (!protoFilter.isEmpty()) {
            auto* item = m_expertPacketTable->item(i, 2);
            if (!item || !item->text().toLower().contains(protoFilter)) match = false;
        }
        if (match && !srcFilter.isEmpty()) {
            auto* item = m_expertPacketTable->item(i, 3);
            if (!item || !item->text().toLower().contains(srcFilter)) match = false;
        }
        if (match && !dstFilter.isEmpty()) {
            auto* item = m_expertPacketTable->item(i, 4);
            if (!item || !item->text().toLower().contains(dstFilter)) match = false;
        }
        if (match && !infoFilter.isEmpty()) {
            auto* item = m_expertPacketTable->item(i, 5);
            if (!item || !item->text().toLower().contains(infoFilter)) match = false;
        }

        m_expertPacketTable->setRowHidden(i, !match);
    }
    m_expertPacketTable->setUpdatesEnabled(true);
}

void RTSPAnalysisPage::onImportPcap()
{
    QString filePath = QFileDialog::getOpenFileName(this, "选择抓包文件", "", "Pcap Files (*.pcap *.pcapng);;All Files (*)");
    if (filePath.isEmpty()) return;

    m_statusLabel->setText("正在使用 TShark 解析: " + QFileInfo(filePath).fileName());
    m_expertPacketTable->setRowCount(0);
    
    auto status = EnvironmentChecker::checkAll();
    if (!status.tsharkAvailable) {
        ModernMessageDialog::showError(this, "TShark 未找到", "专家模式需要 TShark。请安装并在环境自检面板中确认。");
        return;
    }

    m_tshark->setTSharkPath(status.tsharkPath);
    m_tshark->analyzePcap(filePath);
}

void RTSPAnalysisPage::onTsharkPacketReceived(const TSharkPacket& packet)
{
    if (m_renderFrozen) return;
    addExpertPacketToTable(packet);
}

void RTSPAnalysisPage::addExpertPacketToTable(const TSharkPacket& pkt)
{
    if (!m_expertPacketTable) return;

    int row = m_expertPacketTable->rowCount();
    // LIMIT SCALE: Reduce from 1000 to 500 for better live performance
    if (row >= 500) {
        m_expertPacketTable->removeRow(0);
        row = m_expertPacketTable->rowCount();
    }
    
    m_expertPacketTable->insertRow(row);
    
    m_expertPacketTable->setItem(row, 0, new QTableWidgetItem(QString::number(pkt.frameNumber)));
    m_expertPacketTable->setItem(row, 1, new QTableWidgetItem(QString::number(pkt.relativeTime, 'f', 4)));
    m_expertPacketTable->setItem(row, 2, new QTableWidgetItem(pkt.protocol));
    m_expertPacketTable->setItem(row, 3, new QTableWidgetItem(pkt.source));
    m_expertPacketTable->setItem(row, 4, new QTableWidgetItem(pkt.destination));
    m_expertPacketTable->setItem(row, 5, new QTableWidgetItem(pkt.info));
    
    // Update statistics
    m_expertTotalPackets++;
    if (pkt.protocol.contains("RTP", Qt::CaseInsensitive)) m_countRtp++;
    else if (pkt.protocol.contains("RTSP", Qt::CaseInsensitive)) m_countRtsp++;
    else if (pkt.protocol.contains("RTCP", Qt::CaseInsensitive)) m_countRtcp++;
    else m_countOther++;

    // Removed direct m_protocolPie->setData for throttling

    if (pkt.isLoss) {
        m_expertLossPackets++;
        for (int c = 0; c < 6; ++c) {
            if (m_expertPacketTable->item(row, c)) {
                m_expertPacketTable->item(row, c)->setBackground(QColor("#FFF4F4"));
                QFont font = m_expertPacketTable->item(row, c)->font();
                font.setBold(true);
                m_expertPacketTable->item(row, c)->setFont(font);
            }
        }
    } else if (pkt.isDisorder) {
        m_expertDisorderPackets++;
        for (int c = 0; c < 6; ++c) {
            if (m_expertPacketTable->item(row, c)) {
                m_expertPacketTable->item(row, c)->setBackground(QColor("#FFF9E6"));
            }
        }
    }

    // Update status bar
    double lossRate = m_expertTotalPackets > 0 ? (m_expertLossPackets * 100.0 / m_expertTotalPackets) : 0.0;
    m_expertStatusLabel->setText(QString("抓包中 | 总包数: %1 | 丢包: %2 (%3%) | 乱序: %4")
        .arg(m_expertTotalPackets)
        .arg(m_expertLossPackets)
        .arg(QString::number(lossRate, 'f', 2))
        .arg(m_expertDisorderPackets));

    // Colorize protocol
    if (pkt.protocol.contains("RTSP")) {
        m_expertPacketTable->item(row, 2)->setForeground(QColor("#007AFF"));
    } else if (pkt.protocol.contains("RTP")) {
        m_expertPacketTable->item(row, 2)->setForeground(QColor("#107C10"));
    } else if (pkt.protocol.contains("RTCP")) {
        m_expertPacketTable->item(row, 2)->setForeground(QColor("#D97706"));
    }

    // Auto scroll logic: Only scroll if enabled AND we are already at the bottom
    // This allows users to "hover" and inspect older packets by manually scrolling up.
    if (m_autoScrollCheck && m_autoScrollCheck->isChecked()) {
        auto* bar = m_expertPacketTable->verticalScrollBar();
        if (bar) {
            bool isAtBottom = bar->value() >= (bar->maximum() - 20); // 20px threshold
            if (isAtBottom) {
                m_expertPacketTable->scrollToBottom();
            }
        }
    }

    // Apply filters to new row
    QString protoFilter = m_filterProtocol ? m_filterProtocol->text().trimmed() : "";
    QString srcFilter = m_filterSrc ? m_filterSrc->text().trimmed() : "";
    QString dstFilter = m_filterDst ? m_filterDst->text().trimmed() : "";
    QString infoFilter = m_filterInfo ? m_filterInfo->text().trimmed() : "";

    if (!protoFilter.isEmpty() || !srcFilter.isEmpty() || !dstFilter.isEmpty() || !infoFilter.isEmpty()) {
        bool match = true;
        if (!protoFilter.isEmpty() && !pkt.protocol.contains(protoFilter, Qt::CaseInsensitive)) match = false;
        if (match && !srcFilter.isEmpty() && !pkt.source.contains(srcFilter, Qt::CaseInsensitive)) match = false;
        if (match && !dstFilter.isEmpty() && !pkt.destination.contains(dstFilter, Qt::CaseInsensitive)) match = false;
        if (match && !infoFilter.isEmpty() && !pkt.info.contains(infoFilter, Qt::CaseInsensitive)) match = false;

        m_expertPacketTable->setRowHidden(row, !match);
    }
}

void RTSPAnalysisPage::onTsharkAnalysisFinished(const QVector<TSharkPacket>& packets)
{
    m_expertPacketTable->setRowCount(0);
    m_expertPacketTable->setSortingEnabled(false);
    
    for (const auto& pkt : packets) {
        int row = m_expertPacketTable->rowCount();
        m_expertPacketTable->insertRow(row);
        
        m_expertPacketTable->setItem(row, 0, new QTableWidgetItem(QString::number(pkt.frameNumber)));
        m_expertPacketTable->setItem(row, 1, new QTableWidgetItem(QString::number(pkt.relativeTime, 'f', 4)));
        m_expertPacketTable->setItem(row, 2, new QTableWidgetItem(pkt.protocol));
        m_expertPacketTable->setItem(row, 3, new QTableWidgetItem(pkt.source));
        m_expertPacketTable->setItem(row, 4, new QTableWidgetItem(pkt.destination));
        m_expertPacketTable->setItem(row, 5, new QTableWidgetItem(pkt.info));
        
        // Colorize protocol
        if (pkt.protocol.contains("RTSP")) {
            m_expertPacketTable->item(row, 2)->setForeground(QColor("#007AFF"));
        } else if (pkt.protocol.contains("RTP")) {
            m_expertPacketTable->item(row, 2)->setForeground(QColor("#107C10"));
        } else if (pkt.protocol.contains("RTCP")) {
            m_expertPacketTable->item(row, 2)->setForeground(QColor("#D97706"));
        }
    }
    
    m_expertPacketTable->setSortingEnabled(true);
    m_statusLabel->setText(QString("TShark 解析完成，共 %1 个包").arg(packets.size()));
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
    m_naluTable->setColumnWidth(0, 120);
    m_naluTable->setColumnWidth(1, 150);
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
    m_periodicUpdateTimer->start();
}

void RTSPAnalysisPage::updateGopBar()
{
    if (!m_gopBarWidget || m_gopHistory.isEmpty()) return;
    m_gopBarWidget->updateData(m_gopHistory);
}

void RTSPAnalysisPage::setupControlBar()
{
    m_controlPanel = new QGroupBox(this);
    m_controlPanel->setMaximumHeight(120);
    m_controlPanel->setStyleSheet("QGroupBox { border: none; background-color: #FFFFFF; margin: 0; padding: 0; } QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; padding: 0; }");
    auto* controlLayout = new QHBoxLayout(m_controlPanel);
    controlLayout->setContentsMargins(24, 20, 24, 20);
    controlLayout->setSpacing(16);
    
    // URL输入框
    auto* urlLabel = new QLabel("RTSP地址:", m_controlPanel);
    urlLabel->setStyleSheet("font-size: 14px; color: #1D1D1F; font-weight: 500;");
    
    m_urlInput = new QLineEdit(m_controlPanel);
    m_urlInput->setPlaceholderText("rtsp://example.com/stream");
    m_urlInput->setMinimumWidth(400);
    m_urlInput->setStyleSheet(R"(
        QLineEdit {
            padding: 10px 14px;
            border: 1px solid #D1D5DB;
            border-radius: 8px;
            background-color: #FFFFFF;
            font-size: 13px;
            color: #1F2937;
        }
        QLineEdit:focus {
            border: 2px solid #007AFF;
            outline: none;
        }
    )");
    
    // 播放按钮
    m_playButton = new QPushButton("▶ 开始分析", m_controlPanel);
    m_playButton->setMinimumWidth(100);
    m_playButton->setStyleSheet(R"(
        QPushButton {
            padding: 10px 20px;
            background-color: #007AFF;
            color: white;
            border: none;
            border-radius: 8px;
            font-size: 14px;
            font-weight: 600;
        }
        QPushButton:hover {
            background-color: #0051D5;
        }
        QPushButton:pressed {
            background-color: #003D9C;
        }
    )");
    
    // 暂停按钮
    m_pauseButton = new QPushButton("⏸ 暂停", m_controlPanel);
    m_pauseButton->setMinimumWidth(100);
    m_pauseButton->setStyleSheet(R"(
        QPushButton {
            padding: 10px 20px;
            background-color: #8E8E93;
            color: white;
            border: none;
            border-radius: 8px;
            font-size: 14px;
            font-weight: 600;
        }
        QPushButton:hover {
            background-color: #636366;
        }
        QPushButton:pressed {
            background-color: #48484A;
        }
    )");
    
    // 状态标签
    m_statusLabel = new QLabel("就绪", m_controlPanel);
    m_statusLabel->setStyleSheet("font-size: 13px; color: #86868B; font-weight: 500;");
    m_statusLabel->setMinimumWidth(150);
    
    // 导出按钮
    m_exportJsonButton = new QPushButton("导出JSON", m_controlPanel);
    m_exportJsonButton->setMinimumWidth(100);
    m_exportJsonButton->setStyleSheet(R"(
        QPushButton {
            padding: 10px 20px;
            background-color: #34C759;
            color: white;
            border: none;
            border-radius: 8px;
            font-size: 14px;
            font-weight: 600;
        }
        QPushButton:hover {
            background-color: #248A3D;
        }
        QPushButton:pressed {
            background-color: #1A622C;
        }
    )");
    
    m_exportMarkdownButton = new QPushButton("导出Markdown", m_controlPanel);
    m_exportMarkdownButton->setMinimumWidth(130);
    m_exportMarkdownButton->setStyleSheet(R"(
        QPushButton {
            padding: 10px 20px;
            background-color: #AF52DE;
            color: white;
            border: none;
            border-radius: 8px;
            font-size: 14px;
            font-weight: 600;
        }
        QPushButton:hover {
            background-color: #8E3CB8;
        }
        QPushButton:pressed {
            background-color: #6D2A91;
        }
    )");
    
    controlLayout->addWidget(urlLabel);
    controlLayout->addWidget(m_urlInput);
    controlLayout->addWidget(m_playButton);
    controlLayout->addWidget(m_pauseButton);
    controlLayout->addWidget(m_statusLabel);
    controlLayout->addStretch();
    controlLayout->addWidget(m_exportJsonButton);
    controlLayout->addWidget(m_exportMarkdownButton);

    qDebug() << "[RTSPAnalysisPage] Connecting button signals";
    connect(m_playButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPlayClicked);
    qDebug() << "[RTSPAnalysisPage] Connected play button";
    connect(m_pauseButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPauseClicked);
    connect(m_exportJsonButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onExportJson);
    connect(m_exportMarkdownButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onExportMarkdown);
    qDebug() << "[RTSPAnalysisPage] All button signals connected";
}

void RTSPAnalysisPage::setupEnvironmentPanel()
{
    m_envPanel = new QWidget(this);
    m_envPanel->setFixedHeight(35);
    m_envPanel->setStyleSheet("background-color: #f3f2f1; border-top: 1px solid #edebe9;");
    
    auto* layout = new QHBoxLayout(m_envPanel);
    layout->setContentsMargins(15, 0, 15, 0);
    layout->setSpacing(20);

    QLabel* title = new QLabel("环境自检:", m_envPanel);
    title->setStyleSheet("font-weight: bold; color: #323130;");
    layout->addWidget(title);

    m_tsharkStatusLabel = new QLabel(m_envPanel);
    m_npcapStatusLabel = new QLabel(m_envPanel);
    updateEnvironmentStatus();

    layout->addWidget(m_tsharkStatusLabel);
    layout->addWidget(m_npcapStatusLabel);

    layout->addStretch();

    // Core integrated engine status
    QLabel* coreStatus = new QLabel("✅ Core Analysis: Built-in", m_envPanel);
    coreStatus->setStyleSheet("color: #0078D4;");
    layout->addWidget(coreStatus);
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

void RTSPAnalysisPage::onTsharkPacketsBatchReceived(const QVector<TSharkPacket>& packets)
{
    // Check global batch setting
    if (!qApp->property("expert.batch.enabled").toBool()) return;

    // Always count packets for statistics even if not visible
    bool isVisible = (m_expertStackedWidget && m_expertStackedWidget->currentWidget() == m_expertActivePage);

    if (isVisible && !m_silentMode && !m_renderFrozen) {
        // ADAPTIVE DROP: If UI is lagging, drop this batch's table update
        static QElapsedTimer lastUpdateTimer;
        if (lastUpdateTimer.isValid() && lastUpdateTimer.elapsed() < 50) {
            // Still count packets but skip table rendering
            // (addExpertPacketToTable does the counting, so we count manually here)
            for (const auto& pkt : packets) {
                m_expertTotalPackets++;
                if (pkt.protocol.contains("RTP", Qt::CaseInsensitive)) m_countRtp++;
                else if (pkt.protocol.contains("RTSP", Qt::CaseInsensitive)) m_countRtsp++;
                else if (pkt.protocol.contains("RTCP", Qt::CaseInsensitive)) m_countRtcp++;
                else m_countOther++;
            }
            if (m_protocolPie) m_protocolPie->setData(m_countRtp, m_countRtsp, m_countRtcp, m_countOther);
            return;
        }
        lastUpdateTimer.restart();

        // addExpertPacketToTable increments counters internally
        m_expertPacketTable->setUpdatesEnabled(false);
        for (const auto& pkt : packets) {
            addExpertPacketToTable(pkt);
        }
        m_expertPacketTable->setUpdatesEnabled(true);
    } else {
        // Not visible or frozen: still count packets for stats (no table insert)
        for (const auto& pkt : packets) {
            m_expertTotalPackets++;
            if (pkt.protocol.contains("RTP", Qt::CaseInsensitive)) m_countRtp++;
            else if (pkt.protocol.contains("RTSP", Qt::CaseInsensitive)) m_countRtsp++;
            else if (pkt.protocol.contains("RTCP", Qt::CaseInsensitive)) m_countRtcp++;
            else m_countOther++;
        }
    }

    // Always update pie chart
    if (m_protocolPie) {
        m_protocolPie->setData(m_countRtp, m_countRtsp, m_countRtcp, m_countOther);
    }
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
    int silentInterval = qApp->property("expert.silent.flush_interval_ms").toInt();
    if (silentInterval <= 0) silentInterval = 1000;
    if (m_tshark) {
        m_tshark->setBatchInterval(silentInterval);
    }
    qDebug() << "[PERF][SILENT] enter interval=" << silentInterval;
}

void RTSPAnalysisPage::exitSilentMode()
{
    m_silentMode = false;
    int normalInterval = qApp->property("expert.batch.interval_ms").toInt();
    if (normalInterval <= 0) normalInterval = 80;
    if (m_tshark) {
        m_tshark->setBatchInterval(normalInterval);
    }
    qDebug() << "[PERF][SILENT] exit interval=" << normalInterval;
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

        m_codecDetailsLabel->setText(QString("详情: 模式 %1 | 平均GOP %2ms | I/P比 %3x | 缺失SPS/PPS: %4")
            .arg(modeStr)
            .arg(QString::number(codec.avgGopSize, 'f', 0))
            .arg(QString::number(codec.iToPRatio, 'f', 1))
            .arg(codec.missingSpsPpsCount));
    }
}

bool RTSPAnalysisPage::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_expertPacketTable && event->type() == QEvent::KeyPress) {
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        if (keyEvent->matches(QKeySequence::Copy)) {
            QList<QTableWidgetSelectionRange> ranges = m_expertPacketTable->selectedRanges();
            if (ranges.isEmpty()) return false;

            QString text;
            auto selectedItems = m_expertPacketTable->selectedItems();
            
            // If it's a single cell, just copy its content (best for pasting into filters)
            if (selectedItems.size() == 1) {
                text = selectedItems.first()->text();
            } else {
                // Multiple cells/rows: Copy as tab-separated with headers
                QString headerText;
                for (int c = ranges.first().leftColumn(); c <= ranges.first().rightColumn(); ++c) {
                    if (c > ranges.first().leftColumn()) headerText += "\t";
                    headerText += m_expertPacketTable->horizontalHeaderItem(c)->text();
                }
                text += headerText + "\n";

                for (int r = ranges.first().topRow(); r <= ranges.first().bottomRow(); ++r) {
                    if (m_expertPacketTable->isRowHidden(r)) continue;
                    QString rowText;
                    for (int c = ranges.first().leftColumn(); c <= ranges.first().rightColumn(); ++c) {
                        if (c > ranges.first().leftColumn()) rowText += "\t";
                        auto* item = m_expertPacketTable->item(r, c);
                        rowText += item ? item->text() : "";
                    }
                    text += rowText + "\n";
                }
            }
            QApplication::clipboard()->setText(text.trimmed());
            return true;
        }
        if (keyEvent->matches(QKeySequence::SelectAll)) {
            m_expertPacketTable->selectAll();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace nccs
