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
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QTreeWidget>
#include <QTextEdit>
#include <QScrollArea>
#include <QTimer>
#include <QElapsedTimer>
#include <memory>
#include "analysis/RTSPDataModels.h"
#include "analysis/NALUParser.h"
#include "analysis/StreamDiagnosticSession.h"

class QCustomPlot;
class QCPGraph;
class QTreeView;
class QStandardItemModel;
class QTextEdit;

namespace nccs {

struct TSharkPacket;
class VideoRenderWidget;
class SDPParser;
class SDPTranslator;
class ComplianceScorer;
class TransportHealthScorer;
class CodecScorer;
class SequenceDiagramWidget;
class NativeFlowWidget;
class ProbeClient;
class ProtocolPieWidget;
class ExpertTableModel;
class PacketIndexManager;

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

class RTSPAnalysisPage : public QWidget
{
    Q_OBJECT

public:
    explicit RTSPAnalysisPage(QWidget* parent = nullptr);
    ~RTSPAnalysisPage() override;

    void startWithUrl(const QString& url);

    void proceedWithPlay(const QString& url);
    void reconnectProbeSignals();

private slots:
    void onPlayClicked();
    void onPauseClicked();
    void onExportJson();
    void onExportMarkdown();
    
private:
    void onExportJsonInternal(const QString& filePath);
    void onExportMarkdownInternal(const QString& filePath);
    void onExportNaluReportInternal(const QString& filePath);
    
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

    // Probe/Linkage slots
    void onToggleProbeLinkage(bool enabled);
    void onProbeCommandRequested();
    void onRefreshEnvironment();
    void onProbeSummaryReceived(const nccs::ProbeSummary& summary);
    void onProbeConnectionChanged(bool connected);
    void onProbeLogMessage(const QString& msg, const QString& type);
    void onAutoReconnectTick();
    void onEnvironmentStatusChanged(const nccs::EnvironmentStatus& status);
    void onInterfaceSelected(int index);

private:
    void setupUi();
    void setupEnvironmentalArea(); // New for Tab 0
    void setupVideoArea();
    void setupAnalysisArea();
    void setupSequenceDiagramArea();
    void setupSignalingView();
    void setupSDPTranslationView();
    void setupQoSCharts();
    void setupScoreDashboard();
    void setupNaluTimelineArea();
    void setupDeepDiagnosisArea();
    void setupProbeManagementArea();
    void setupControlBar();
    void setupEnvironmentPanel();
    void updateEnvironmentStatus();
    void applyModernStyle();
    
    // KPI 卡片缓存，防止 findChild 导致的 UI 卡顿
    QLabel* m_ppsValLabel = nullptr;
    QLabel* m_bitrateValLabel = nullptr;
    QLabel* m_lossValLabel = nullptr;
    QLabel* m_jitterValLabel = nullptr;
    QElapsedTimer m_lastStatTimer;

    // UI Helpers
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
    QWidget* m_envDiagnosisWidget;
    QWidget* m_sequenceDiagramWidget;
    NativeFlowWidget* m_nativeFlowWidget;
    QWidget* m_signalingViewWidget;
    QWidget* m_sdpTranslationWidget;
    QWidget* m_qosChartsWidget;
    QWidget* m_scoreDashboardWidget;
    QWidget* m_naluTimelineWidget;
    QWidget* m_deepDiagnosisWidget;
    
    // Signaling record table
    QTableWidget* m_signalingTable;

    // Signaling batching (avoid UI freeze on high-frequency RTSP keepalive)
    QVector<SignalingRecord> m_signalingPendingQueue;
    QTimer* m_signalingBatchTimer = nullptr;
    
    // NALU timeline view
    QTableWidget* m_naluTable;
    QPushButton* m_naluAutoScrollBtn;
    bool m_naluAutoScroll = true;
    QVector<NALUInfo> m_naluPendingQueue;
    QTimer* m_naluBatchTimer;
    QTimer* m_periodicUpdateTimer;  // Debounced updates for scores + sequence diagram

    // GOP visualization labels
    QLabel* m_gopHealthLabel;   // Stability, Length, Duration
    QLabel* m_gopIntervalLabel; // Min/Max/Avg Interval
    QLabel* m_gopCountLabel;    // IDR/P/B/SPS/PPS counts
    QLabel* m_gopPatternLabel;
    QLabel* m_metadataLabel;
    QLabel* m_lossDetailsLabel; // Combined RTP and App loss display

    GopBarWidget* m_gopBarWidget;
    QLabel* m_gopStatsLabel;    // Deprecated or repurposed if needed
    QVector<NALUInfo> m_gopHistory;  // recent NALUs for GOP bar
    int m_gopIdrCount = 0;
    int m_gopSliceCount = 0; // Total P+B or just P
    int m_gopPCount = 0;
    int m_gopBCount = 0;
    int m_gopSpsCount = 0;
    int m_gopPpsCount = 0;
    qint64 m_lastIdrTimeMs = 0;
    qint64 m_minIdrIntervalMs = 0;
    qint64 m_maxIdrIntervalMs = 0;
    qint64 m_sumIdrIntervalMs = 0;
    int m_idrIntervalCount = 0;
    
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
    QLabel* m_codecScoreLabel2; // Split row for codec health
    QLabel* m_codecDetailsLabel;
    
    // Analyzer
    class RTSPAnalyzerThread* m_analyzer;
    class TSharkProcess* m_tshark;
    
    // Scoring
    ComplianceScorer* m_complianceScorer;
    TransportHealthScorer* m_transportScorer;
    CodecScorer* m_codecScorer;
    
    // === V4.0 Data Hub ===
    class AnalysisSessionManager* m_sessionManager;
    class EnvironmentChecker* m_envChecker;
    
    // Probe/Linkage
    ProbeClient* m_probeClient = nullptr;
    QWidget* m_probeManagementWidget = nullptr;
    QLabel* m_probeConnectionStatus = nullptr;
    QPushButton* m_probeLinkageToggle = nullptr;
    QTextEdit* m_probeLogView = nullptr;
    QPushButton* m_probeRefreshBtn = nullptr;
    QLabel* m_probeSummaryLabel = nullptr;
    ProtocolPieWidget* m_protocolPieWidget = nullptr;
    // Protocol distribution counters from Probe
    int m_countRtp = 0;
    int m_countRtsp = 0;
    int m_countRtcp = 0;
    int m_countOther = 0;

    // Reconnection logic
    QTimer* m_probeReconnectTimer = nullptr;
    bool m_shouldBeConnected = false;

    // Deep Diagnosis Center components
    ExpertTableModel* m_expertModel = nullptr;
    PacketIndexManager* m_packetManager = nullptr;
    QTableView* m_packetTableView = nullptr;
    QTreeWidget* m_protocolTree = nullptr;
    QTextEdit* m_hexView = nullptr;
    QLabel* m_treeTitle = nullptr;
    QLabel* m_hexTitle = nullptr;
    QTextEdit* m_infoDetailView = nullptr; // 用于显示 Info 列的完整内容，解决省略号问题
    QLabel* m_packetCountLabel = nullptr;
    QPushButton* m_freezeBtn = nullptr;
    QPushButton* m_autoScrollBtn = nullptr;
    
    // 筛选器组件
    QLineEdit* m_filterSource;
    QLineEdit* m_filterDest;
    QLineEdit* m_filterProtocol;

    // 发现的所有协议，用于饼图稳定显示
    QSet<QString> m_discoveredProtocols;

    // QoS samples for scoring
    QVector<RTPStats> m_qosSamples;

    // Session state
    bool m_isAnalyzing;
    bool m_silentMode = false;
};

} // namespace nccs
