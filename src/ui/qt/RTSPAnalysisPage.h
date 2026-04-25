#pragma once

#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QTabWidget>
#include <QSplitter>
#include <QGroupBox>
#include <QProgressBar>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QTextEdit>
#include <QPainter>
#include <QScrollArea>
#include <QTimer>
#include <QMutex>
#include <QStackedWidget>
#include <QComboBox>
#include <QCheckBox>
#include <memory>
#include "analysis/RTSPDataModels.h"
#include "analysis/NALUParser.h"

class QCustomPlot;
class QCPGraph;
class QWebEngineView;

namespace nccs {

struct TSharkPacket;
class VideoRenderWidget;
class SDPParser;
class SDPTranslator;
class ComplianceScorer;
class TransportHealthScorer;
class CodecScorer;
class SequenceDiagramWidget;

// High-performance custom widget for GOP visualization (Phase 1 Enhancement)
class GopBarWidget : public QWidget {
    Q_OBJECT
public:
    explicit GopBarWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setBackgroundRole(QPalette::Base);
        setAutoFillBackground(true);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
    }
    
    void updateData(const QVector<NALUInfo>& history) {
        m_history = history;
        update(); 
    }

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    QVector<NALUInfo> m_history;
    double m_zoomFactor = 1.0; // 1.0 = show all in history
    double m_panOffsetPx = 0.0; // 0 = anchor right (latest). Increase to pan left (older frames)
    bool m_dragging = false;
    QPoint m_lastMousePos;
};

class ProtocolPieWidget : public QWidget {
    Q_OBJECT
public:
    explicit ProtocolPieWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(280, 100); // Increased width to prevent text clipping
        setAttribute(Qt::WA_TranslucentBackground); // Ensure transparency
    }

    void setData(int rtp, int rtsp, int rtcp, int other) {
        m_rtp = rtp; m_rtsp = rtsp; m_rtcp = rtcp; m_other = other;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        
        int total = m_rtp + m_rtsp + m_rtcp + m_other;
        
        // Remove background fill to make it transparent/integrated

        // Pie Area - slightly smaller and shifted
        QRectF pieRect(5, 10, 80, 80);
        if (total == 0) {
            painter.setBrush(QColor("#E5E5E5"));
            painter.setPen(QPen(QColor("#CCCCCC"), 1));
            painter.drawEllipse(pieRect);
        } else {
            // Draw a subtle background circle
            painter.setBrush(QColor("#F0F0F0"));
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(pieRect);

            double startAngle = 0;
            auto drawSegment = [&](int count, const QColor& color) {
                if (count <= 0) return;
                double span = (double)count / total * 360.0;
                painter.setBrush(color);
                painter.setPen(QPen(Qt::white, 1.5));
                painter.drawPie(pieRect, startAngle * 16, span * 16);
                startAngle += span;
            };

            drawSegment(m_rtp, QColor("#34C759"));  // RTP: Green
            drawSegment(m_rtsp, QColor("#007AFF")); // RTSP: Blue
            drawSegment(m_rtcp, QColor("#FF9500")); // RTCP: Orange
            drawSegment(m_other, QColor("#8E8E93")); // Gray
            
            // Draw a thin border for better definition
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(0, 0, 0, 30), 0.5));
            painter.drawEllipse(pieRect);
        }

        // Legend Area - Shifted more to the left and aligned
        int x = 100;
        int y = 15;
        auto drawLegend = [&](const QString& label, int count, const QColor& color) {
            // Rounded color indicator
            painter.setBrush(color);
            painter.setPen(Qt::NoPen);
            painter.drawRoundedRect(x, y, 10, 10, 2, 2);
            
            painter.setPen(QColor("#444444"));
            double percent = total > 0 ? (double)count * 100.0 / total : 0;
            QString text = QString("%1: %2 (%3%)").arg(label).arg(count).arg(percent, 0, 'f', 1);
            painter.drawText(x + 18, y + 9, text);
            y += 20;
        };

        painter.setFont(QFont("Microsoft YaHei", 9));
        drawLegend("RTP (Media)", m_rtp, QColor("#34C759"));
        drawLegend("RTSP (Cmd)", m_rtsp, QColor("#007AFF"));
        drawLegend("RTCP (Ctrl)", m_rtcp, QColor("#FF9500"));
        drawLegend("Other", m_other, QColor("#8E8E93"));
    }

private:
    int m_rtp = 0, m_rtsp = 0, m_rtcp = 0, m_other = 0;
};

class RTSPAnalysisPage : public QWidget
{
    Q_OBJECT

public:
    explicit RTSPAnalysisPage(QWidget* parent = nullptr);
    ~RTSPAnalysisPage() override;

    void startWithUrl(const QString& url);

private slots:
    void onPlayClicked();
    void onPauseClicked();
    void onExportJson();
    void onExportMarkdown();
    void onImportPcap();
    void onTsharkPacketReceived(const TSharkPacket& packet);
    void onTsharkAnalysisFinished(const QVector<TSharkPacket>& packets);
    
    // Analyzer slots
    void onSignalingRecordCaptured(const SignalingRecord& record);
    void onSdpParsed(const SDPInfo& sdpInfo);
    void onRtpStatsUpdated(const RTPStats& stats);
    void onNaluCaptured(const NALUInfo& info);
    void onGopMetricsUpdated(const nccs::GOPMetrics& metrics);
    void onMetadataReady(int channelId, const nccs::StreamMetadata& metadata);
    void onConnectionStatusChanged(const QString& status);
    void onErrorOccurred(const QString& error);

    // NALU helpers
    void onNaluBatchTimeout();
    void onNaluAutoScrollToggled();
    void checkNaluAutoScrollState();
    void onNaluTabChanged(int index);
    void updateGopBar();
    void onTsharkPacketsBatchReceived(const QVector<TSharkPacket>& packets);
    void onInitExpertMode();
    void onExpertCaptureToggled();
    void onExpertFreezeToggled();
    void onExpertAutoScrollToggled();
    void onExportExpertCsv();
    void onExpertFilterChanged();
    void onExpertUpdateTimer();

private:
    void setupUi();
    void setupVideoArea();
    void setupAnalysisArea();
    void setupSequenceDiagramArea();
    void setupSignalingView();
    void setupSDPTranslationView();
    void setupQoSCharts();
    void setupScoreDashboard();
    void setupExpertAnalysisArea();
    void setupNaluTimelineArea();
    void setupControlBar();
    void setupEnvironmentPanel();
    void updateEnvironmentStatus();
    void applyModernStyle();
     
    // UI Helpers
    void addExpertPacketToTable(const TSharkPacket& pkt);
    void applyExpertFilters();
    void addSignalingToTable(const SignalingRecord& record);
    void updateSDPTranslation(const SDPInfo& sdpInfo);
    void updateQoSDisplay(const RTPStats& stats);
    void updateLossLabels(const RTPStats& stats);
    void updateSequenceDiagram();
    QString generateMermaidScript(const QVector<SignalingRecord>& records);
    void generateDemoData();
     
    // Scoring
    void updateScores();
    void enterSilentMode();
    void exitSilentMode();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    // --- High-Performance Throttling Infrastructure (Phase 4 Step 1.2) ---
    QMutex m_throttleMutex;
    QTimer m_throttleTimer;
    QVector<TSharkPacket> m_throttleQueue;

    // Environment check
    QWidget* m_envPanel;
    QLabel* m_tsharkStatusLabel;
    QLabel* m_npcapStatusLabel;

    // UI Components
    QGroupBox* m_controlPanel;
    QSplitter* m_mainSplitter;
    QSplitter* m_analysisSplitter;

    // Video area
    VideoRenderWidget* m_videoWidget;
    QWidget* m_videoContainer;

    // Analysis tabs
    QTabWidget* m_analysisTabs;
    QWidget* m_sequenceDiagramWidget;
#ifdef QT_WEBENGINE_AVAILABLE
    class QWebEngineView* m_sequenceView;
#endif
    QWidget* m_signalingViewWidget;
    QWidget* m_sdpTranslationWidget;
    QWidget* m_qosChartsWidget;
    QWidget* m_scoreDashboardWidget;

    // Expert Mode
    QWidget* m_expertAnalysisWidget;
    QStackedWidget* m_expertStackedWidget;
    QWidget* m_expertPlaceholderPage;
    QWidget* m_expertActivePage;
    QComboBox* m_ifaceSelector;
    QPushButton* m_initExpertBtn;
    QPushButton* m_startCaptureBtn;
    QPushButton* m_freezeBtn;
    QCheckBox* m_autoScrollCheck;
    QCheckBox* m_savePcapCheck;
    QProgressBar* m_expertProgressBar;
    QLabel* m_expertStatusLabel;
    QLineEdit* m_filterProtocol;
    QLineEdit* m_filterSrc;
    QLineEdit* m_filterDst;
    QLineEdit* m_filterInfo;
    QTableWidget* m_expertPacketTable;
    ProtocolPieWidget* m_protocolPie;

    // NALU timeline view
    QWidget* m_naluTimelineWidget;
    QTableWidget* m_naluTable;
    QPushButton* m_naluAutoScrollBtn;
    bool m_naluAutoScroll = true;
    QVector<NALUInfo> m_naluPendingQueue;
    QTimer* m_naluBatchTimer;
    QTimer* m_periodicUpdateTimer;

    // GOP visualization labels
    QLabel* m_gopHealthLabel;
    QLabel* m_gopIntervalLabel;
    QLabel* m_gopCountLabel;
    QLabel* m_gopPatternLabel;
    QLabel* m_metadataLabel;
    QLabel* m_lossDetailsLabel;

    GopBarWidget* m_gopBarWidget;
    QLabel* m_gopStatsLabel;
    QVector<NALUInfo> m_gopHistory;
    int m_gopIdrCount = 0;
    int m_gopSliceCount = 0;
    int m_gopPCount = 0;
    int m_gopBCount = 0;
    int m_gopSpsCount = 0;
    int m_gopPpsCount = 0;
    qint64 m_lastIdrTimeMs = 0;
    qint64 m_minIdrIntervalMs = 0;
    qint64 m_maxIdrIntervalMs = 0;
    qint64 m_sumIdrIntervalMs = 0;
    int m_idrIntervalCount = 0;

    // Signaling record table
    QTableWidget* m_signalingTable;

    // SDP translation view
    QTextEdit* m_sdpTranslationText;

    // QoS Charts
    QCustomPlot* m_lossChart;
    QCustomPlot* m_bitrateChart;
    QCustomPlot* m_jitterChart;
    QCPGraph* m_lossGraph;
    QCPGraph* m_bitrateGraph;
    QCPGraph* m_jitterGraph;

    // Control bar
    QLineEdit* m_urlInput;
    QPushButton* m_playButton;
    QPushButton* m_pauseButton;
    QPushButton* m_exportJsonButton;
    QPushButton* m_exportMarkdownButton;
    QLabel* m_statusLabel;

    // Score dashboard labels
    QLabel* m_overallScoreLabel;
    QLabel* m_scoreCategoryLabel;
    QLabel* m_complianceScoreLabel;
    QLabel* m_complianceDeductionLabel;
    QLabel* m_transportScoreLabel;
    QLabel* m_transportConfidenceLabel;
    QLabel* m_codecScoreLabel;
    QLabel* m_codecScoreLabel2;
    QLabel* m_codecDetailsLabel;

    // Analyzer
    class RTSPAnalyzerThread* m_analyzer;
    class TSharkProcess* m_tshark;

    // Scoring
    ComplianceScorer* m_complianceScorer;
    TransportHealthScorer* m_transportScorer;
    CodecScorer* m_codecScorer;
    QVector<RTPStats> m_qosSamples;

    // Session state
    bool m_isAnalyzing;
    bool m_silentMode = false;
    bool m_renderFrozen = false;

    // Expert Mode State
    bool m_isExpertCapturing = false;
    QString m_lastExpertPcapPath;
    int m_expertTotalPackets = 0;
    int m_expertLossPackets = 0;
    int m_expertDisorderPackets = 0;

    // Protocol stats
    int m_countRtp = 0;
    int m_countRtsp = 0;
    int m_countRtcp = 0;
    int m_countOther = 0;
};

} // namespace nccs
