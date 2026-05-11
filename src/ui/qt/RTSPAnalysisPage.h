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
#include <QCheckBox>
#include <QTimer>
#include <QElapsedTimer>
#include <QDateTime>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QMap>
#include <QVector>
#include <QSet>
#include <QListWidget>

#include "analysis/RTSPDataModels.h"
#include "analysis/NALUParser.h"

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

// High-performance custom widget for Jitter Buffer Water Level (De-jitter Visualization)
class JitterWaterLevelWidget : public QWidget {
    Q_OBJECT
public:
    explicit JitterWaterLevelWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(120);
    }
    
    void updateLevel(double jitterMs, double maxBufferMs = 300.0) {
        m_jitterMs = jitterMs;
        m_maxBufferMs = maxBufferMs;
        // Sensitivity Boost: jitterMs is normalized against a tighter 300ms window
        m_level = qBound(0.0, (m_maxBufferMs - jitterMs) / m_maxBufferMs, 1.0);
        
        static int s_logCount = 0;
        if (++s_logCount % 5 == 0) {
            qDebug() << "[WaterLevel] Jitter:" << jitterMs << "Level:" << m_level;
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    double m_level = 1.0; // 1.0 = Full/Safe, 0.0 = Empty/Stutter
    double m_jitterMs = 0.0;
    double m_maxBufferMs = 500.0;
};

class RTSPAnalysisPage : public QWidget
{
    Q_OBJECT
    friend class GopBarWidget; // [NEW] 鍏佽 GOP 瀵嗗害鏉¤闂唴閮ㄧ鐞嗗櫒杩涜楂樻晥娓叉煋

public:
    explicit RTSPAnalysisPage(QWidget* parent = nullptr);
    ~RTSPAnalysisPage() override;

    void startWithUrl(const QString& url);

    void proceedWithPlay(const QString& url, const QString& selectedIface = "AUTO");
    void reconnectProbeSignals();

    PacketIndexManager* packetManager() const { return m_packetManager; } // [NEW] 鍏湁璁块棶鍣?

private slots:
    void onPlayClicked();
    void onPauseClicked();
    void onExportJson();
    void onExportMarkdown();
    
    // Analyzer slots
    void onSignalingRecordCaptured(const SignalingRecord& record);
    void onSignalingRecordSelected(const SignalingRecord& record);
    void onAnomalyDetected(const QString& type, const QString& description); // Step 3 slot placeholder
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
    void updateRefreshCountdown();

    // Probe/Linkage slots
    void onToggleProbeLinkage(bool enabled);
    void onProbeCommandRequested();
    void onRefreshEnvironment();
    void onProbeSummaryReceived(const nccs::ProbeSummary& summary);
    void onProbeConnectionChanged(bool connected);
    void onProbeLogMessage(const QString& msg, const QString& type);
    void onAutoReconnectTick();

private:
    void setupUi();
    void setupVideoArea();
    void setupAnalysisArea();
    void setupSequenceDiagramArea();
    void setupSignalingView();
    void setupSDPTranslationView();
    void setupQoSCharts();
    void setupScoreDashboard();
    void setupDeductionContextMenu(); // [NEW] Context menu for deductions
    void setupNaluTimelineArea();
    void setupDeepDiagnosisArea();
    void renderDetailTree(uint64_t frameId, const QString& json);
    void setupDashboardPage(); // 鍚堝苟棣栭〉
    void setupControlBar();
    void updateEnvironmentStatus();
    void applyModernStyle();
    
    // KPI 鍗＄墖缂撳瓨锛岄槻姝?findChild 瀵艰嚧鐨?UI 鍗￠】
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
    void setDeductions(const QMap<QString, QString>& activeDeductions);
    void copyDeductionsToClipboard(); // [NEW] Copy all deductions
    void exportDashboardMarkdown();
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
    QWidget* m_controlPanel;
    QSplitter* m_mainSplitter;
    QSplitter* m_analysisSplitter;
    
    // Video area
    VideoRenderWidget* m_videoWidget;
    QWidget* m_videoContainer;
    
    // Analysis tabs
    QTabWidget* m_analysisTabs;
    QWidget* m_sequenceDiagramWidget;
    NativeFlowWidget* m_nativeFlowWidget;
    QWidget* m_signalingViewWidget;
    QWidget* m_sdpTranslationWidget;
    QWidget* m_qosChartsWidget;
    QWidget* m_scoreDashboardWidget;
    QWidget* m_naluTimelineWidget;
    QWidget* m_deepDiagnosisWidget;
    QWidget* m_dashboardWidget; // 鏂伴椤典华琛ㄧ洏
    
    // Signaling record table
    QTableWidget* m_signalingTable;
    
    // NALU timeline view
    QTableWidget* m_naluTable;
    QPushButton* m_naluAutoScrollBtn;
    bool m_naluAutoScroll = true;
    QVector<NALUInfo> m_naluPendingQueue;
    QTimer* m_naluBatchTimer;
    QTimer* m_periodicUpdateTimer;  // Debounced updates for scores + sequence diagram

    // GOP visualization labels
    QLabel* m_gopHealthLabel;   // Stability, Length, Duration
    QLabel* m_naluComplianceLabel; // [NEW] NALU Compliance status in NALU tab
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
    QTextEdit* m_liveFingerprintText;
    
    // QoS Charts
    QCustomPlot* m_lossChart;
    QCustomPlot* m_bitrateChart;
    QCustomPlot* m_jitterChart;
    
    QCPGraph* m_lossGraph;
    QCPGraph* m_bitrateGraph;
    QCPGraph* m_jitterGraph;
    
    JitterWaterLevelWidget* m_jitterWaterLevel;
    
    // Control bar
    QLineEdit* m_urlInput;
    class QComboBox* m_interfaceCombo; // [NEW] 棣栭〉缃戝崱閫夋嫨
    QPushButton* m_playButton;
    QPushButton* m_pauseButton;
    QPushButton* m_exportJsonButton;
    QPushButton* m_exportMarkdownButton;
    QLabel* m_statusLabel;
    
    // Score dashboard labels
    QLabel* m_overallScoreLabel;
    QLabel* m_scoreCategoryLabel;
    QLabel* m_complianceScoreLabel;
    class QListWidget* m_deductionList; // New: Scrolling list for deductions
    QLabel* m_transportScoreLabel;
    QLabel* m_transportConfidenceLabel;
    QLabel* m_codecScoreLabel;
    QLabel* m_codecScoreLabel2; // Split row for codec health
    QLabel* m_codecDetailsLabel;
    
    QTableWidget* m_complianceTable = nullptr; // Compliance Matrix table
    QSet<QString> m_historicalDeductionKeys; // Track all deductions seen
    QMap<QString, QString> m_historicalDeductionDetails; // Store descriptions

    // Analyzer
    class RTSPAnalyzerThread* m_analyzer;
    class TSharkProcess* m_tshark = nullptr;
    
    // Scoring
    ComplianceScorer* m_complianceScorer;
    TransportHealthScorer* m_transportScorer;
    CodecScorer* m_codecScorer;
    QVector<RTPStats> m_qosSamples;  // Historical QoS samples for scoring
    
    // Probe/Linkage
    ProbeClient* m_probeClient = nullptr;
    QLabel* m_probeConnectionStatus = nullptr;
    QPushButton* m_probeLinkageToggle = nullptr;
    QTextEdit* m_probeLogView = nullptr;
    QTextEdit* m_backendLogView = nullptr; // New: Backend real-time stream
    QSplitter* m_logSplitter = nullptr;    // New: For Triple-View Debugging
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

    // Log file tailer: feeds debug log content into m_backendLogView
    QTimer* m_logFileTailer = nullptr;
    qint64 m_logFilePos = 0;

    // Engine control checkboxes (Dashboard Section 2)
    QCheckBox* m_enableSignalingCheck = nullptr;
    QCheckBox* m_enableExpertCheck = nullptr;
    QCheckBox* m_enablePerformanceCheck = nullptr;
    QCheckBox* m_hideKeepAliveCheck = nullptr;

    void updateTabVisibility();
    int getTabIndexByPriority(int priority);
    
    // Tab Registry
    struct TabInfo {
        QWidget* widget;
        QString name;
        int priority;
        QCheckBox* controller;
        bool isStatic = false;
    };
    QList<TabInfo> m_tabRegistry;

    // Engine control checkboxes
    QCheckBox* m_enableGopCheck = nullptr;
    QCheckBox* m_enableQosCheck = nullptr;
    QCheckBox* m_enableSdpCheck = nullptr;
    
    // Deep Diagnosis Center components
    ExpertTableModel* m_expertModel = nullptr;
    PacketIndexManager* m_packetManager = nullptr;
    QMap<uint64_t, QJsonObject> m_tsharkDetailCache; // Local cache for TShark packet details
    uint64_t m_lastRequestedDetailFrame = 0; // 鐢ㄤ簬寮傛鍔犺浇鍔犲浐
    QTableView* m_packetTableView = nullptr;
    QTreeWidget* m_protocolTree = nullptr;
    QTextEdit* m_hexView = nullptr;
    QLabel* m_treeTitle = nullptr;
    QLabel* m_hexTitle = nullptr;
    QTextEdit* m_infoDetailView = nullptr; // 鐢ㄤ簬鏄剧ず Info 鍒楃殑瀹屾暣鍐呭锛岃В鍐崇渷鐣ュ彿闂
    QLabel* m_packetCountLabel = nullptr;
    QLabel* m_totalGlobalCountLabel = nullptr; // 鍏ㄩ噺鎶ユ枃鎬绘暟
    QLabel* m_batchCountdownLabel = nullptr; // 鎵瑰鐞嗗埛鏂板€掕鏃舵樉绀?
    QPushButton* m_freezeBtn = nullptr;
    QPushButton* m_autoScrollBtn = nullptr;

    // Shadow Reporting (Step 2 & 3)
    QString m_signalingShadowLog;
    QVector<QString> m_anomalySnapshots;
    
    // 鎵瑰鐞嗙洃鎺?
    QElapsedTimer m_batchElapsedTimer;
    QTimer* m_uiRefreshTimer = nullptr;
    int m_targetBatchInterval = 200; 
    
    // 绛涢€夊櫒缁勪欢
    QLineEdit* m_filterSource;
    QLineEdit* m_filterDest;
    QLineEdit* m_filterProtocol;

    // 鍙戠幇鐨勬墍鏈夊崗璁紝鐢ㄤ簬楗煎浘绋冲畾鏄剧ず
    QSet<QString> m_discoveredProtocols;

    // Session state
    bool m_isAnalyzing;
    bool m_silentMode = false;
    bool m_useBackendTruth = false; // Shadow Signal: Preferred Backend vs FFmpeg Fallback
    qint64 m_lastBackendDataTime = 0;
    double m_lastRealPacketTimestamp = 0.0; // [NEW] 鐢ㄤ簬褰卞瓙淇″彿鎺ョ画
    qint64 m_sessionStartTimeMs = 0;        // [NEW] 浼氳瘽寮€濮嬫椂闂存埑
    SDPInfo m_lastSdpInfo; // [NEW] Keep track of latest SDP for injection
};

} // namespace nccs


