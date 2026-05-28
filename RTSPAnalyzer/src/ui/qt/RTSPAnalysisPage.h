#pragma once

#include <memory>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QComboBox>
#include <QTabWidget>
#include <QSplitter>
#include <QGroupBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QTreeWidget>
#include <QTextEdit>
#include <QTextBrowser>
#include <QScrollArea>
#include <QCheckBox>
#include <QTimer>
#include <QElapsedTimer>
#include <QDateTime>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QVariantMap>
#include <QPointer>
#include <QMap>
#include <QVector>
#include <QSet>
#include <QListWidget>

#include "analysis/RTSPDataModels.h"
#include "analysis/AnalysisSessionStore.h"
#include "analysis/NALUParser.h"
#include "analysis/CodecScorer.h"
#include "analysis/ComplianceScorer.h"
#include "analysis/MermaidGenerator.h"
#include "analysis/PacketIndexManager.h"
#include "analysis/RTSPAnalyzerThread.h"
#include "analysis/TransportHealthScorer.h"
#include "infrastructure/network/ProbeClient.h"
#include "infrastructure/network/TSharkProcess.h"
#include "ui/qt/AiEvidenceProvider.h"
#include "ui/qt/DiagnosticTimelineWidget.h"
#include "ui/qt/ExpertTableModel.h"
#include "ui/qt/GopBarWidget.h"
#include "ui/qt/JitterWaterLevelWidget.h"
#include "ui/qt/NativeFlowWidget.h"
#include "ui/qt/ProtocolPieWidget.h"
#include "ui/qt/RtpStreamInventoryWidget.h"
#include "ui/qt/SequenceDiagramWidget.h"
#include "ui/qt/VideoRenderWidget.h"
#include "ui/qt/AudioAnalysisWidget.h"
#include "ui/qt/ThemeManager.h"

class QCustomPlot;
class QCPGraph;
class QTreeView;
class QStandardItemModel;
class QTextEdit;
class QListView;
class QListWidget;

namespace nccs {

struct TSharkPacket;
class PacketDetailPresenter;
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
class RTSPAnalyzerThread;
class TSharkProcess;
class AiChatModel;
class AiChatDelegate;
class LocalAiChatServer;

class RTSPAnalysisPage : public QWidget
{
    Q_OBJECT
    friend class GopBarWidget;
    friend class LocalAiChatServer;

public:
    explicit RTSPAnalysisPage(QWidget* parent = nullptr);
    ~RTSPAnalysisPage() override;

    void startWithUrl(const QString& url);
    void proceedWithPlay(const QString& url, const QString& selectedIface = "AUTO");
    void reconnectProbeSignals();

    PacketIndexManager* packetManager() const { return m_packetManager; }

private slots:
    // UI Control
    void onPlayClicked();
    void onPauseClicked();
    void onExportJson();
    void onExportMarkdown();
    void onRefreshEnvironment();
    void onNaluAutoScrollToggled();
    void onNaluTabChanged(int index);
    void onToggleProbeLinkage(bool enabled);
    void onProbeCommandRequested();
    void updateRefreshCountdown();
    void onAiSaveConfig();
    void onAiDeleteConfig();
    void onAiProviderSelectionChanged(int index);
    void onAiTestConnection();
    void onAiTestToolCall();
    void onAiRefreshModels();
    void onAiRunAnalysis();
    void onAiExportContext();
    void onAiCopyContext();
    void onAiExportChatHistory();
    void onAiNewChat();
    void onAiClearChatHistory();
    void onAiToggleImmersiveChat();
    void onAiOpenWebChat();
    void onAiNewConversation();
    void onAiSelectConversation(int row);
    void onAiDeleteConversation();
    void onAiRenameConversation(const QString& conversationId, const QString& title);
    void onAiCreateConversation(const QString& title = QString());
    void onRtspHistorySelected(int index);
    void onRtspHistoryClearRequested();

    // Data Processing
    void onSignalingRecordCaptured(const SignalingRecord& record);
    void onSignalingRecordSelected(const SignalingRecord& record);
    void onAnomalyDetected(const QString& type, const QString& description);
    void onSdpParsed(const SDPInfo& sdpInfo);
    void onRtpStatsUpdated(const RTPStats& stats);
    void onNaluCaptured(const NALUInfo& info);
    void onGopMetricsUpdated(const nccs::GOPMetrics& metrics);
    void onMetadataReady(int channelId, const nccs::StreamMetadata& metadata);
    void onConnectionStatusChanged(const QString& status);
    void onErrorOccurred(const QString& error);
    void onAudioVideoSyncUpdated(const nccs::AudioVideoSyncMetrics& metrics);

    // Internal Updates
    void onNaluBatchTimeout();
    void checkNaluAutoScrollState();
    void updateGopBar();
    void onProbeSummaryReceived(const nccs::ProbeSummary& summary);
    void onProbeConnectionChanged(bool connected);
    void onProbeLogMessage(const QString& msg, const QString& type);
    void onExpertRowChanged(const QModelIndex& current, const QModelIndex& previous);
    void onLogFileTailTimeout();
    void updateProtocolPie();
    QMap<QString, double> buildProtocolDistribution(int maxWindow,
                                                    const QString& filterSrc = QString(),
                                                    const QString& filterDst = QString(),
                                                    const QString& filterProto = QString()) const;
    void onGopSelected(const nccs::GopSummaryItem& gop);
    void onGopViewModeChanged(bool groupView);

private:
    struct TabDescriptor;
    using TabRefreshCallback = void (RTSPAnalysisPage::*)(bool force);

    // UI Setup
    void setupUi();
    void setupControlBar();
    void setupDashboardPage();
    void setupVideoArea();
    void setupAnalysisArea();
    void setupSequenceDiagramArea();
    void setupSignalingView();
    void setupSDPTranslationView();
    void setupQoSCharts();
    void setupScoreDashboard();
    void setupNaluTimelineArea();
    void setupDiagnosticTimelineArea();
    void setupDeepDiagnosisArea();
    void setupAudioAnalysisArea();
    void setupAiAnalysisArea();
    void setupDeductionContextMenu();
    void setupConnections();
    void initializeLogTailer();

    // Helpers
    void applyModernStyle();
    void updateEnvironmentStatus();
    void updateTabVisibility();
    void refreshTabScopedViews(QWidget* tabWidget, bool force = false);
    void refreshGopAnalysisTab(bool force);
    void refreshRtpInventoryTab(bool force);
    void refreshDeepDiagnosisTab(bool force);
    void refreshAiAnalysisTab(bool force);
    void refreshSequenceDiagramTab(bool force);
    void refreshDiagnosticTimelineTab(bool force);
    void markTabRefreshDirty(QWidget* tabWidget);
    void refreshVisibleDirtyTab();
    void refreshAiContextPreviewForActiveTab(bool force = false);
    void processDeferredUiRefresh();
    void addSignalingToTable(const SignalingRecord& record);
    void updateSDPTranslation(const SDPInfo& sdpInfo);
    void updateLiveFingerprint(const SDPInfo& sdpInfo);
    void updateQoSDisplay(const RTPStats& stats);
    void updateLossLabels(const RTPStats& stats);
    void updateStreamHealthSummary();
    void syncAudioStreamRuntimeStats();
    void updateSequenceDiagram();
    void updateScores();
    void ensureProbeCaptureArmed(const QString& reason, bool forceReset);
    QString currentProbeInterfaceSelection() const;
    void resetProbeCaptureState();
    void setDeductions(const QMap<QString, QString>& activeDeductions);
    void copyDeductionsToClipboard();
    void exportDashboardMarkdown();
    void enterSilentMode();
    void exitSilentMode();
    // `generateMermaidScript` 已提取到 analysis/MermaidGenerator.h
    int getTabIndexByPriority(int priority);
    void generateDemoData();
    void loadPersistentSettings();
    void loadRtspHistory();
    void saveRtspHistory();
    void addRtspHistoryEntry(const QString& url);
    void rebuildRtspHistoryUi();
    void loadAiProviderConfigs();
    void saveAiProviderConfigs();
    void rebuildAiProviderSelector();
    QJsonObject buildAiContextSnapshot(bool includeSensitive) const;
    QString buildAiContextPreviewText(const QJsonObject& context) const;
    void markAiContextDirty();
    void appendAiContextEvent(const QString& type,
                              const QString& source,
                              const QString& summary,
                              const QString& severity = "info",
                              const QJsonObject& evidence = QJsonObject());
    void recordDiagnosticEvent(const QString& category,
                               const QString& severity,
                               const QString& title,
                               const QString& summary,
                               const QString& source,
                               const QString& evidence = QString(),
                               const QString& protocol = QString(),
                               qint64 frameNumber = -1,
                               qint64 videoFrameNo = -1,
                               qint64 gopIndex = -1,
                               const QMap<QString, QString>& rawFields = QMap<QString, QString>());
    void refreshAiContextPreview(bool force = false);
    QJsonObject cachedAiContextSnapshot(bool includeSensitive) const;
    QString cachedAiContextPreviewText() const;
    void invalidateAiContextCache();
    void ensureLocalAiChatServerStarted();
    QUrl localAiChatServerUrl() const;
    QString redactRtspUrl(const QString& url) const;
    AiEvidenceProvider::SessionSnapshot buildAiEvidenceSnapshot() const;
    void loadAiChatHistory();
    void saveAiChatHistory() const;
    void loadAiConversations();
    void saveAiConversations() const;
    void saveCurrentConversation();
    void refreshAiConversationSidebar();
    void appendAiChatMessage(const QString& role,
                             const QString& content,
                             bool persist = true,
                             const QVariantMap& metadata = QVariantMap());
    void renderAiChatHistory();
    void applyAiChatImmersiveMode(bool enabled);
    void beginShutdown();
    void registerAnalysisTab(const QString& id,
                             const QString& title,
                             QWidget* widget,
                             int priority,
                             QCheckBox* controller,
                             bool visible,
                             TabRefreshCallback refreshCallback = nullptr);
    const TabDescriptor* tabDescriptorForWidget(QWidget* widget) const;
    QJsonObject buildAiToolCatalog(bool includeSensitive) const;
    QJsonObject executeLocalAiToolCall(const QString& toolName,
                                       const QJsonObject& arguments,
                                       bool includeSensitive,
                                       QString* error = nullptr) const;
    QString buildAiAnalysisSystemPrompt() const;
    QString buildAiAnalysisUserContent(const QString& question,
                                       const QJsonDocument& contextDoc,
                                       const QJsonObject& toolCatalog,
                                       const QStringList& priorToolNotes) const;
    QJsonObject buildAiAnalysisMessageBody(const QString& model,
                                           double temperature,
                                           const QString& systemPrompt,
                                           const QString& userContent,
                                           int maxTokens = 16384) const;
    QString extractAiCompletionText(const QByteArray& payload) const;
    bool extractAiToolRequestFromPayload(const QByteArray& payload,
                                         QJsonArray* toolCalls,
                                         bool* finalFlag,
                                         QString* reason = nullptr) const;
    bool parseAiToolRequest(const QString& assistantText,
                            QJsonArray* toolCalls,
                            bool* finalFlag,
                            QString* reason = nullptr) const;
    QString describeRtspState(const QString& rawStatus) const;
    static bool isKeepAliveRecord(const SignalingRecord& record);
    bool urlHasCredentials(const QString& url) const;
    QString stripCredentialsFromUrl(const QString& url) const;
    QString buildUrlWithCredentials(const QString& url,
                                    const QString& username,
                                    const QString& password) const;
    bool isAuthenticationFailure(const QString& text) const;
    void promptForRtspCredentials(const QString& failedUrl, bool retryingAfterFailure);
    void handlePlaybackStatusText(const QString& status);
    void handlePlaybackErrorText(const QString& error);

    struct AiState {
        QVariantList providerConfigs;
        QVariantList chatMessages;
        QVariantList contextEvents;
        QVariantList conversations;       // all saved conversations
        QString activeConversationId;     // currently displayed conversation
        QMap<QString, qint64> lastEventByTypeMs;
        bool contextDirty = true;
        bool chatImmersive = false;
        qint64 lastContextPreviewRefreshMs = 0;
        int activeProviderIndex = -1;
        QString contextLastTabName;
    };

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    // Environment & State
    bool m_isAnalyzing = false;
    bool m_silentMode = false;
    bool m_useBackendTruth = false;
    bool m_shouldBeConnected = false;
    bool m_connectionsInitialized = false;
    bool m_probeAvailable = false;
    bool m_isShuttingDown = false;
    bool m_naluAutoScroll = true;
    qint64 m_sessionStartTimeMs = 0;
    qint64 m_lastBackendDataTime = 0;
    double m_lastRealPacketTimestamp = 0.0;
    SDPInfo m_lastSdpInfo;
    AudioStreamInfo m_currentAudioStreamInfo;
    ProbeSummary m_lastProbeSummary;
    bool m_hasProbeSummary = false;

    // Core Components
    RTSPAnalyzerThread* m_analyzer = nullptr;
    TSharkProcess* m_tshark = nullptr;
    ProbeClient* m_probeClient = nullptr;
    PacketIndexManager* m_packetManager = nullptr;
    ExpertTableModel* m_expertModel = nullptr;

    // Scorers
    std::unique_ptr<ComplianceScorer> m_complianceScorer;
    std::unique_ptr<TransportHealthScorer> m_transportScorer;
    std::unique_ptr<CodecScorer> m_codecScorer;

    // Layout
    QWidget* m_controlPanel = nullptr;
    QSplitter* m_mainSplitter = nullptr;
    QSplitter* m_analysisSplitter = nullptr;
    QWidget* m_videoContainer = nullptr;
    QTabWidget* m_analysisTabs = nullptr;
    QSplitter* m_logSplitter = nullptr;

    // Widgets
    VideoRenderWidget* m_videoWidget = nullptr;
    NativeFlowWidget* m_nativeFlowWidget = nullptr;
    QWidget* m_sequenceDiagramWidget = nullptr;
    QWidget* m_signalingViewWidget = nullptr;
    QWidget* m_sdpTranslationWidget = nullptr;
    QWidget* m_qosChartsWidget = nullptr;
    QWidget* m_scoreDashboardWidget = nullptr;
    QWidget* m_naluTimelineWidget = nullptr;
    QWidget* m_deepDiagnosisWidget = nullptr;
    QWidget* m_dashboardWidget = nullptr;
    DiagnosticTimelineWidget* m_diagnosticTimelineWidget = nullptr;
    RtpStreamInventoryWidget* m_rtpInventoryWidget = nullptr;
    GopBarWidget* m_gopBarWidget = nullptr;
    JitterWaterLevelWidget* m_jitterWaterLevel = nullptr;
    ProtocolPieWidget* m_protocolPieWidget = nullptr;
    AudioAnalysisWidget* m_audioAnalysisWidget = nullptr;

    // Controls
    QLineEdit* m_urlInput = nullptr;
    class QComboBox* m_interfaceCombo = nullptr;
    QPushButton* m_playButton = nullptr;
    QPushButton* m_pauseButton = nullptr;
    QPushButton* m_exportJsonButton = nullptr;
    QPushButton* m_exportMarkdownButton = nullptr;
    QPushButton* m_naluAutoScrollBtn = nullptr;
    QPushButton* m_probeLinkageToggle = nullptr;
    QPushButton* m_probeRefreshBtn = nullptr;
    QPushButton* m_freezeBtn = nullptr;
    QPushButton* m_autoScrollBtn = nullptr;
    QPushButton* m_rtspHistoryClearBtn = nullptr;
    QPushButton* m_aiSaveConfigBtn = nullptr;
    QPushButton* m_aiDeleteConfigBtn = nullptr;
    QPushButton* m_aiTestConnectionBtn = nullptr;
    QPushButton* m_aiRefreshModelsBtn = nullptr;
    QPushButton* m_aiExportContextBtn = nullptr;
    QPushButton* m_aiCopyContextBtn = nullptr;
    QPushButton* m_aiExportChatBtn = nullptr;
    QPushButton* m_aiClearChatBtn = nullptr;
    QPushButton* m_aiOpenWebChatBtn = nullptr;
    QPushButton* m_aiImmersiveChatBtn = nullptr;
    QPushButton* m_aiRunBtn = nullptr;
    QPushButton* m_aiTestToolCallBtn = nullptr;

    // Labels
    QLabel* m_statusLabel = nullptr;
    QLabel* m_ppsValLabel = nullptr;
    QLabel* m_bitrateValLabel = nullptr;
    QLabel* m_lossValLabel = nullptr;
    QLabel* m_jitterValLabel = nullptr;
    QLabel* m_sessionRuntimeLabel = nullptr;
    QLabel* m_tsharkStatusLabel = nullptr;
    QLabel* m_npcapStatusLabel = nullptr;
    QLabel* m_gopHealthLabel = nullptr;
    QLabel* m_naluComplianceLabel = nullptr;
    QLabel* m_gopIntervalLabel = nullptr;
    QLabel* m_gopCountLabel = nullptr;
    QLabel* m_gopPatternLabel = nullptr;
    QLabel* m_metadataLabel = nullptr;
    QLabel* m_lossDetailsLabel = nullptr;
    QLabel* m_gopStatsLabel = nullptr;
    QPushButton* m_gopViewToggleBtn = nullptr;
    QPushButton* m_gopFollowToggleBtn = nullptr;
    QLabel* m_gopSummaryLabel = nullptr;
    QLabel* m_probeConnectionStatus = nullptr;
    QLabel* m_probeSummaryLabel = nullptr;
    QLabel* m_probeInlineSummaryLabel = nullptr;
    QLabel* m_probeSummaryRtspLabel = nullptr;
    QLabel* m_probeSummaryRuntimeLabel = nullptr;
    QLabel* m_probeSummaryTransportLabel = nullptr;
    QLabel* m_probeSummaryBufferLabel = nullptr;
    QLabel* m_overallScoreLabel = nullptr;
    QLabel* m_scoreCategoryLabel = nullptr;
    QLabel* m_complianceScoreLabel = nullptr;
    QLabel* m_transportScoreLabel = nullptr;
    QLabel* m_transportConfidenceLabel = nullptr;
    QLabel* m_codecScoreLabel = nullptr;
    QLabel* m_audioScoreLabel = nullptr;
    QLabel* m_codecScoreLabel2 = nullptr;
    QLabel* m_codecDetailsLabel = nullptr;
    QLabel* m_treeTitle = nullptr;
    QLabel* m_hexTitle = nullptr;
    QLabel* m_packetCountLabel = nullptr;
    QLabel* m_totalGlobalCountLabel = nullptr;
    QLabel* m_batchCountdownLabel = nullptr;
    enum class CountdownState { Idle, Active, Warning };
    CountdownState m_lastCountdownState = CountdownState::Idle;

    // Views
    QTableWidget* m_signalingTable = nullptr;
    QTableWidget* m_naluTable = nullptr;
    QTextEdit* m_sdpTranslationText = nullptr;
    QTextEdit* m_liveFingerprintText = nullptr;
    QTextEdit* m_probeLogView = nullptr;
    QTextEdit* m_backendLogView = nullptr;
    QListWidget* m_deductionList = nullptr;
    QTableWidget* m_complianceTable = nullptr;
    QTableView* m_packetTableView = nullptr;
    QTreeWidget* m_protocolTree = nullptr;
    QTextEdit* m_hexView = nullptr;
    QTextEdit* m_infoDetailView = nullptr;
    QTextEdit* m_aiQuestionInput = nullptr;
    QTextEdit* m_aiContextPreview = nullptr;
    QTextBrowser* m_aiResultView = nullptr;
    QListView* m_aiChatListView = nullptr;
    AiChatModel* m_aiChatModel = nullptr;
    AiChatDelegate* m_aiChatDelegate = nullptr;
    LocalAiChatServer* m_localAiChatServer = nullptr;
    QListWidget* m_aiConversationList = nullptr;
    QPushButton* m_aiNewChatBtn = nullptr;
    QPushButton* m_aiDeleteChatBtn = nullptr;
    QListWidget* m_aiEvidenceList = nullptr;
    QListWidget* m_aiToolCallList = nullptr;
    QLabel* m_aiStatusLabel = nullptr;
    QWidget* m_aiAnalysisWidget = nullptr;
    QWidget* m_aiSidebarWidget = nullptr;
    QComboBox* m_rtspHistoryCombo = nullptr;
    QComboBox* m_aiProviderCombo = nullptr;
    QComboBox* m_aiModelCombo = nullptr;
    QLineEdit* m_aiBaseUrlInput = nullptr;
    QLineEdit* m_aiApiKeyInput = nullptr;
    QLineEdit* m_aiTimeoutInput = nullptr;
    QLineEdit* m_aiTemperatureInput = nullptr;
    QLineEdit* m_aiMaxTokensInput = nullptr;
    QTimer* m_aiAnalysisTimer = nullptr;

    // AI cache
    mutable QJsonObject m_cachedAiContextSnapshot;
    mutable QString m_cachedAiContextPreviewText;
    mutable qint64 m_cachedAiContextGeneratedAtMs = 0;
    mutable bool m_cachedAiContextValid = false;

    // Charts
    QCustomPlot* m_lossChart = nullptr;
    QCustomPlot* m_bitrateChart = nullptr;
    QCustomPlot* m_jitterChart = nullptr;
    QCPGraph* m_lossGraph = nullptr;
    QCPGraph* m_bitrateGraph = nullptr;
    QCPGraph* m_jitterGraph = nullptr;

    // Engine Controls
    QWidget* m_envPanel = nullptr;
    QCheckBox* m_enableSignalingCheck = nullptr;
    QCheckBox* m_enableExpertCheck = nullptr;
    QCheckBox* m_enablePerformanceCheck = nullptr;
    QCheckBox* m_hideKeepAliveCheck = nullptr;
    QCheckBox* m_enableGopCheck = nullptr;
    QCheckBox* m_enableDiagnosticTimelineCheck = nullptr;
    QCheckBox* m_enableRtpInventoryCheck = nullptr;
    QCheckBox* m_enableQosCheck = nullptr;
    QCheckBox* m_enableSdpCheck = nullptr;
    QCheckBox* m_enableAiCheck = nullptr;
    QCheckBox* m_enableAudioCheck = nullptr;

    // Filter Components
    QLineEdit* m_filterSource = nullptr;
    QLineEdit* m_filterDest = nullptr;
    QLineEdit* m_filterProtocol = nullptr;
    QTimer* m_filterDebounceTimer = nullptr;

    // Data Storage
    AnalysisSessionStore m_sessionStore;
    QVector<NALUInfo> m_naluPendingQueue;
    uint64_t m_localGopIndex = 0;
    QSet<QString> m_historicalDeductionKeys;
    QMap<QString, QString> m_historicalDeductionDetails;
    QSet<QString> m_discoveredProtocols;
    QString m_signalingShadowLog;
    QString m_activeSessionUrl;
    QString m_lastLiveFingerprint;
    QString m_lastLiveFingerprintSummary;
    QString m_pendingAuthUrl;
    QString m_lastAuthAttemptUrl;
    QString m_lastAuthUsername;
    bool m_authRetryInProgress = false;
    bool m_authDialogVisible = false;
    PacketDetailPresenter* m_packetDetailPresenter = nullptr;
    QStringList m_rtspHistory;
    AiState m_aiState;

    // GOP Metrics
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

    // Protocol Stats
    int m_countRtp = 0;
    int m_countRtsp = 0;
    int m_countRtcp = 0;
    int m_countOther = 0;

    // Timers & Performance
    QTimer* m_naluBatchTimer = nullptr;
    QTimer* m_periodicUpdateTimer = nullptr;
    QTimer* m_logFileTailer = nullptr;
    QTimer* m_uiRefreshTimer = nullptr;
    QTimer* m_refreshCountdownTimer = nullptr;
    QElapsedTimer m_lastStatTimer;
    QElapsedTimer m_batchElapsedTimer;
    qint64 m_logFilePos = 0;
    int m_targetBatchInterval = 200;
    bool m_deepDiagnosisTabPrimed = false;
    quint64 m_deepDiagnosisTabRefreshCount = 0;
    QSet<QWidget*> m_dirtyTabs;
    QString m_protocolPieCacheKey;
    QMap<QString, double> m_protocolPieCacheValue;
    bool m_probeCaptureArmed = false;
    bool m_probeEmptyWatchdogRaised = false;
    QString m_probeCaptureSignature;
    qint64 m_probeCaptureArmTimeMs = 0;

    struct TabDescriptor {
        QString id;
        QString title;
        QWidget* widget;
        int priority;
        QCheckBox* controller;
        bool visible = false;
        TabRefreshCallback refreshCallback = nullptr;
    };
    QList<TabDescriptor> m_tabRegistry;
};

} // namespace nccs
