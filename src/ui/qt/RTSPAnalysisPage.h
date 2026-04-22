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
#include <QScrollArea>
#include <QTimer>
#include <memory>
#include "analysis/RTSPDataModels.h"

class QCustomPlot;
class QCPGraph;
class QWebEngineView;

namespace nccs {

class VideoRenderWidget;
class SDPParser;
class SDPTranslator;
class ComplianceScorer;
class TransportHealthScorer;
class SequenceDiagramWidget;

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
    
    // Analyzer slots
    void onSignalingRecordCaptured(const SignalingRecord& record);
    void onSdpParsed(const SDPInfo& sdpInfo);
    void onRtpStatsUpdated(const RTPStats& stats);
    void onConnectionStatusChanged(const QString& status);
    void onErrorOccurred(const QString& error);

private:
    void setupUi();
    void setupVideoArea();
    void setupAnalysisArea();
    void setupSequenceDiagramArea();
    void setupSignalingView();
    void setupSDPTranslationView();
    void setupQoSCharts();
    void setupScoreDashboard();
    void setupControlBar();
    void applyModernStyle();
    
    // UI Helpers
    void addSignalingToTable(const SignalingRecord& record);
    void updateSDPTranslation(const SDPInfo& sdpInfo);
    void updateQoSDisplay(const RTPStats& stats);
    void updateSequenceDiagram();
    QString generateMermaidScript(const QVector<SignalingRecord>& records);
    void generateDemoData();
    
    // Scoring
    void updateScores();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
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
    
    // Analyzer
    class RTSPAnalyzerThread* m_analyzer;
    
    // Scoring
    ComplianceScorer* m_complianceScorer;
    TransportHealthScorer* m_transportScorer;
    QVector<RTPStats> m_qosSamples;  // Historical QoS samples for scoring
    
    // Session state
    bool m_isAnalyzing;
};

} // namespace nccs
