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

    // 1. 信令螻らｻ楢ｮｺ莨伜�?(RTSP/SDP)
    if (layers.contains("rtsp")) {
        QJsonObject o = layers.value("rtsp").toObject();
        QString m = getFirst(o.value("rtsp_rtsp_method"));
        QString c = getFirst(o.value("rtsp_rtsp_status_code"));
        if (!m.isEmpty()) return m;
        if (!c.isEmpty()) return "Reply: " + c;
    }
    if (layers.contains("sdp")) return "SDP Description";

    // 2. 蟐剃ｽ捺ｵ∫ｻ楢ｮ?(RTP/RTCP)
    if (layers.contains("rtp")) {
        QJsonObject o = layers.value("rtp").toObject();
        return "RTP Seq=" + getFirst(o.value("rtp_rtp_seq"));
    }
    if (layers.contains("rtcp")) return "RTCP Report";

    // 3. 蠑ょｸｸ逶第而 (蜩ｨ蜈ｵ讓｡蠑�)
    if (layers.contains("tcp")) {
        QJsonObject o = layers.value("tcp").toObject();
        QString flags = getFirst(o.value("tcp_tcp_flags_str"));
        if (flags.contains("RST", Qt::CaseInsensitive)) return "⚠️��� TCP [RST]";
        if (flags.contains("FIN", Qt::CaseInsensitive)) return "TCP [FIN]";
    }

    // 4. 迚ｹ谿願ｮｾ螟�書邇ｰ
    if (layers.contains("eth")) {
        QString srcResolved = getFirst(layers.value("eth").toObject().value("eth_eth_src_oui_resolved"));
        if (srcResolved.contains("Tp-Link", Qt::CaseInsensitive)) return "[Tp-Link Device]";
        if (srcResolved.contains("Tenda", Qt::CaseInsensitive)) return "[Tenda Device]";
    }

    // 5. 蜿醍鴫譛榊苅
    if (layers.contains("data")) {
        QString rawData = getFirst(layers.value("data").toObject().value("data_data_data"));
        if (rawData.contains("http", Qt::CaseInsensitive)) return "Discovery (HTTP)";
    }

    // 蜈懷ｺ慕ｻ楢ｮｺ
    if (layers.contains("tcp")) return "TCP Data";
    if (layers.contains("udp")) return "UDP Payload";
    return "Data Payload";
}

// 郛灘ｭ俶怙霑?2000 荳ｪ蛹�噪譎ｺ閭ｽ鞫倩ｦ�ｼ御ｾ帛�陦ｨ讓｡蝙玖ｷｨ譁�ｻｶ菴ｿ逕ｨ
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

    // 蜈ｳ髞ｮ菫ｮ螟搾ｼ嘖etupUi() 髦ｶ谿ｵ setupDeepDiagnosisArea() 蜿ｯ閭ｽ蟾ｲ蛻帛ｻ?m_packetTableView�?
    // 菴�ｽ捺�?m_expertModel 蟆壽悴 new�悟ｯｼ閾?View 扈大ｮ壻ｺ�ｩｺ model縲りｿ咎㈹蠢�｡ｻ驥咲ｻ台ｸ谺｡縲?
    if (m_packetTableView) {
        m_packetTableView->setModel(m_expertModel);

        // 蜈ｳ髞ｮ菫ｮ螟搾ｼ壼惠 setModel 荵句錘蜀崎ｮｾ鄂?Header 譬ｷ蠑丞柱蛻怜ｮｽ�碁亟豁｢ ASSERT "visual != -1"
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
        // Selection -> request detail (蠑ｺ蛻ｶ蜷梧ｭ･�壽裏隶ｺ譏ｯ蜷ｦ蜀ｻ扈難ｼ梧焔蜉ｨ騾画叫蠢�｡ｻ隗ｦ蜿題ｯｦ諠�峩譁ｰ)
        if (m_packetTableView->selectionModel()) {
            connect(m_packetTableView->selectionModel(), &QItemSelectionModel::currentRowChanged,
                    this, [this](const QModelIndex& current, const QModelIndex&) {
                if (current.isValid() && m_expertModel) {
                    // 譫∬�蜉�蝗ｺ�夂峩謗･莉手｡ｨ譬ｼ逧�ｬｬ荳蛻苓ｯｻ蜿匁仞遉ｺ逧� FrameNumber 譁�悽
                    // 霑呎�ｷ蜿ｯ莉･螳悟�扈戊ｿ�懷�扈凪晏ｯｼ閾ｴ逧�ｧ�ｧ芽｡御ｸ主ｺ募ｱらｴ｢蠑暮漠菴埼琉鬚�
                    bool ok;
                    uint64_t frameId = m_expertModel->data(m_expertModel->index(current.row(), 0)).toULongLong(&ok);
                    if (!ok || frameId == 0) return;

                    s_lastSelectedFrameForInfo = frameId;
                    
                    // 1. 蜷梧ｭ･貂�炊譌ｧ隗�崟�碁∩蜈肴ｮ狗蕗
                    m_protocolTree->clear();
                    m_hexView->clear();
                    
                    // 2. 莨伜�蟆晁ｯ墓悽蝨ｰ TShark 隸ｦ諠�ｼ灘ｭ� (M4.2 譬ｸ蠢�ｼ伜喧)
                    if (m_tsharkDetailCache.contains(frameId)) {
                        m_protocolTree->setHeaderLabel(QString(" 协议螻らｺｧ隗｣譫� (Frame %1): 譚･閾ｪ譛ｬ蝨ｰ螳樊慮蠑墓梼").arg(frameId));
                        QJsonDocument doc(m_tsharkDetailCache.value(frameId));
                        renderDetailTree(frameId, doc.toJson(QJsonDocument::Indented));
                        return;
                    }

                    // 3. 郛灘ｭ俶悴蜻ｽ荳ｭ�悟�蜿題ｵｷ蠑よｭ･霑懃ｨ玖ｯｷ豎?(Probe)
                    m_protocolTree->setHeaderLabel(QString(" 协议螻らｺｧ隗｣譫� (Frame %1): 正在蜷大錘遶ｯ隸ｷ豎りｯｦ諠?..").arg(frameId));
                    m_hexView->setPlaceholderText("Loading packet data from backend...");
                    m_lastRequestedDetailFrame = frameId; 
                    if (m_probeClient && m_probeClient->isConnected()) {
                        m_probeClient->requestPacketDetail(frameId);

                        // 螯よ棡謗｢髓郁ｿ溯ｿ滉ｸ崎ｿ泌屓�檎ｻ吝�譏守｡ｮ謠千､ｺ�碁∩蜈?UI 荳逶ｴ蛛懃蕗蝨ｨ窶懆ｯｷ豎ゆｸｭ窶?
                        QTimer::singleShot(1500, this, [this, frameId]() {
                            if (!m_protocolTree) return;
                            if (m_lastRequestedDetailFrame != frameId) return;
                            if (m_tsharkDetailCache.contains(frameId)) return;
                            m_protocolTree->setHeaderLabel(QString(" Protocol Analysis (Frame %1): ⚠️ Probe timeout").arg(frameId));
                        });
                    } else {
                        m_protocolTree->setHeaderLabel(QString(" Protocol Analysis (Frame %1): ❌ Probe disconnected").arg(frameId));
                    }
                }
            });
        }

        // packetsUpdated -> 蜀ｻ扈�/貊壼勘/鬣ｼ蝗ｾ/抖动
        connect(m_expertModel, &ExpertTableModel::packetsUpdated, this, [this]() {
            if (!m_packetManager || !m_packetCountLabel) return;
            
            // 蠖灘燕遯怜哨蜿ｯ隗∵ｻ謨ｰ (蜿怜ｮｹ驥城剞蛻ｶ�悟ｦ?5000)
            int currentVisible = m_packetManager->count();
            
            // 蜈ｨ驥冗ｴｯ隶｡諤ｻ謨ｰ (閾ｪ蛻�梵蠑蟋?
            // PacketIndexManager 蜀�Κ譛我ｸ荳ｪ騾貞｢樒�?m_globalSequence
            uint64_t totalGlobal = m_packetManager->getNextSequence() - 1; // getNextSequence 莨夊�蠅橸ｼ梧園莉･蜃�1
            
            m_packetCountLabel->setText(QString("窗口报文�: %1").arg(currentVisible));
            if (m_totalGlobalCountLabel) {
                m_totalGlobalCountLabel->setText(QString("累计总数: %1").arg(totalGlobal));
            }

            // 蜀ｻ扈難ｼ壼●豁｢荳蛻?UI 蛻ｷ譁ｰ�井ｸ榊女髯埼｢大ｽｱ蜩搾ｼ檎ｫ句叉逕滓譜�?
            if (m_freezeBtn && m_freezeBtn->isChecked()) return;

            m_batchElapsedTimer.restart();

            // 閾ｪ蜉ｨ貊壼勘�域ｯ乗ｬ｡驛ｽ謇ｧ陦鯉ｼ御ｸ榊女髯埼｢大ｽｱ蜩搾ｼ�
            if (m_autoScrollBtn && m_autoScrollBtn->isChecked()) {
                QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
            }

            // 髯埼｢� 1000ms�亥宵蠖ｱ蜩咲ｻ溯ｮ｡隶｡邂暦ｼ御ｸ榊ｽｱ蜩肴ｻ壼勘蜥悟�扈難ｼ�
            if (!m_lastStatTimer.isValid()) m_lastStatTimer.start();
            if (m_lastStatTimer.elapsed() < 1000) return;
            m_lastStatTimer.restart();

            // 譬ｸ蠢�ｿｮ螟搾ｼ壼刻隶ｮ扈溯ｮ｡豌ｸ霑憺㊦逕ｨ窶懈園隗∝叉謇蠕冷晄婿譯茨ｼ悟渕莠� Model 蜿ｯ隗∬｡碁ｩｱ蜉?
            if (m_expertModel && m_protocolPieWidget) {
                QMap<QString, double> stats;
                int rowCount = m_expertModel->rowCount();
                
                // 霑帑ｸ豁･髯仙宛驥��ｷ謨ｰ驥丈ｻ･謠仙合諤ｧ閭ｽ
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

        // 蜀ｻ扈捺潔髓ｮ -> 控制 Model 逧?frozen 迥ｶ諤?
        if (m_freezeBtn) {
            connect(m_freezeBtn, &QPushButton::toggled, this, [this](bool checked) {
                if (m_expertModel) {
                    m_expertModel->setFrozen(checked);
                }
                if (!checked) {
                    // 隗｣蜀ｻ�壼ｼｺ蛻ｶ蛻ｷ譁ｰ蛻ｰ譛譁ｰ謨ｰ謐?+ 貊壼勘蛻ｰ蠎暮�?
                    if (m_expertModel) {
                        m_expertModel->forceRefresh();
                    }
                    if (m_packetTableView) {
                        QMetaObject::invokeMethod(m_packetTableView, "scrollToBottom", Qt::QueuedConnection);
                    }
                    // 蜷梧慮蛻ｷ譁ｰ鬣ｼ蝗ｾ扈溯ｮ｡
                    if (m_expertModel && m_protocolPieWidget) {
                        QMap<QString, double> stats;
                        int rowCount = m_expertModel->rowCount();
                        int start = qMax(0, rowCount - 2000); // 蜷梧ｭ･驥��ｷ髯仙宛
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
        ModernMessageDialog::showError(this, "TShark 蛻�梵髞呵ｯｯ", error);
    });

    // Probe/Linkage client (蠢�｡ｻ蝨?connect 荵句燕蛻帛ｻｺ�?
    m_probeClient = new ProbeClient(this);
    m_probeReconnectTimer = new QTimer(this);
    m_probeReconnectTimer->setInterval(3000);
    connect(m_probeReconnectTimer, &QTimer::timeout, this, &RTSPAnalysisPage::onAutoReconnectTick);

    connect(m_probeClient, &ProbeClient::connectionStatusChanged, this, &RTSPAnalysisPage::onProbeConnectionChanged);
    connect(m_probeClient, &ProbeClient::summaryReceived, this, &RTSPAnalysisPage::onProbeSummaryReceived);
    connect(m_probeClient, &ProbeClient::logMessage, this, &RTSPAnalysisPage::onProbeLogMessage);
    // 扈滉ｸ菫｡蜿ｷ扈大ｮ夲ｼ夐夊ｿ� reconnectProbeSignals() 髮�ｸｭ邂｡逅�焚謐ｮ菫｡蜿ｷ
    // (蛹�性 V3.0 蜈ｨ隕��?Payload 謠仙叙蠑墓梼 + 8 螻?JSON 髦ｲ蠕｡)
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
                m_analyzer->updateSDPInfo(sdpInfo); // This emits sdpParsed 竊?onSdpParsed 竊?updateSDPTranslation + updateScores
            }
        });
    }
    qDebug() << "[RTSPAnalysisPage] Constructor complete";

    // 日志玲枚莉ｶ霑ｽ雕ｪ蝎ｨ�壼ｮ壽悄隸ｻ蜿� debug log 譁�ｻｶ譁ｰ蜀�ｮ?竊?m_backendLogView
    // 譬ｹ蝗��嗄_backendLogView 莉取悴陲ｫ蜀吝�莉ｻ菴募�螳ｹ�悟承萓ｧ日志嶺ｸ逶ｴ譏ｯ遨ｺ逧�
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
    
    // 譁ｭ蠑謇譛我ｿ｡蜿ｷ霑樊磁�碁亟豁｢蠑よｭ･蝗櫁ｰ�ｮｿ髣ｮ蟾ｲ髞豈∫噪蟇ｹ雎｡ (菫ｮ螟� Debug Error)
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

    // 隹�紛霎ｹ霍昜ｻ･騾ょｺ� QGroupBox 蜀�Κ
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
    painter.drawText(r, Qt::AlignCenter, QString("Jitter: %1ms | Buffer Level: %2ms").arg(m_jitterMs, 0, 'f', 1).arg(m_maxBufferMs - m_jitterMs, 0, 'f', 1));
    
    if (m_level < 0.2) {
        painter.setPen(QColor("#FF3B30"));
        painter.drawText(r.adjusted(0, 40, 0, 0), Qt::AlignCenter, "Buffer Level Low");
    }
}

void RTSPAnalysisPage::onPlayClicked()
{
    qDebug() << "[RTSPAnalysisPage] ===== Start Analysis Clicked =====";
    if (m_probeLogView) m_probeLogView->append("[USER] Start Analysis");

    // 閾ｪ蜉ｨ蠑蜷ｯ謗｢髓郁＃蜉ｨ�夂畑謌ｷ荳埼怙隕∵焔蜉ｨ轤ｹ窶懷ｼ蜷ｯ閨泌勘窶?
    if (m_probeLinkageToggle && !m_probeLinkageToggle->isChecked()) {
        if (m_probeLogView) m_probeLogView->append("[AUTO] Probe linkage enabled. Starting backend...");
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
    qDebug() << "[RTSPAnalysisPage] RTSP URL:" << url;

    if (url.isEmpty()) {
        qDebug() << "[RTSPAnalysisPage] URL is empty";
        ModernMessageDialog::showWarning(this, "Invalid URL", "Please enter a valid RTSP URL");
        return;
    }

    if (m_isAnalyzing || m_playButton->isEnabled() == false) {
        qDebug() << "[RTSPAnalysisPage] Already analyzing, performing hard reset...";
        
        // [NEW] 闔ｷ蜿夜ｦ夜｡ｵ騾我ｸｭ逧�ｽ大�?
        QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : "AUTO";

        // 1. 遖∫畑謖蛾聴�碁亟豁｢霑樒せ蟇ｼ閾ｴ菫｡蜿ｷ驥榊�?
        m_playButton->setEnabled(false);
        m_playButton->setText("Start Analysis");

        // 2. 譬ｸ蠢�刈蝗ｺ�夂ｫ句叉譁ｭ蠑謇譛牙庄閭ｽ蠑戊ｵ?UI 讓｡蝙句ｴｩ源�噪蠑よｭ･謨ｰ謐ｮ菫｡蜿?
        if (m_probeClient) {
            disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, this, nullptr);
            disconnect(m_probeClient, &ProbeClient::packetDetailReceived, this, nullptr);
            disconnect(m_probeClient, &ProbeClient::summaryReceived, this, nullptr);
        }

        // 3. 蛛懈ｭ｢譛ｬ蝨ｰ蛻�梵蜥瑚ｧ�｢醍ｻ�ｻ?
        if (m_analyzer) m_analyzer->stopAnalysis();
        if (m_videoWidget) m_videoWidget->stop();

        // 4. 蜿鷹∝ｼｺ蛻ｶ驥咲ｽｮ謖�ｻ?
        if (m_probeClient && m_probeClient->isConnected()) {
            m_probeClient->sendResetCapture();
        }

        // 蟒ｶ霑� 500ms 等待�錘遶ｯ貂�炊螳梧�蟷ｶ貂�ｩｺ譛ｬ蝨ｰ讓｡蝙具ｼ悟�諱｢螟堺ｿ｡蜿ｷ霑樊�?
        QTimer::singleShot(500, this, [this, url, iface]() {
            // 蠖ｻ蠎墓ｸ�ｩｺ譌ｧ讓｡蝙区焚謐ｮ�碁亟豁｢邏｢蠑暮漠菴�
            if (m_packetManager) m_packetManager->clear();
            m_tsharkDetailCache.clear(); // 迚ｩ逅�㍾鄂ｮ隸ｦ諠�ｼ灘ｭ�
            if (m_expertModel) {
                m_expertModel->setFilter("", "", ""); 
            }
            
            // 驥肴眠扈大ｮ壻ｿ｡蜿ｷ�域ｭ､譌ｶ邇ｯ蠅�ｷｲ豢∝〝�?
            reconnectProbeSignals();
            
            // 蠎丞捷蟇ｹ鮨撰ｼ壼ｽ馴㍾譁ｰ蠑蟋句�譫先慮�檎｡ｮ菫晞㍾鄂ｮ蜈ｨ螻蠎丞捷�悟ｹｶ蠑蜷ｯ蠑ｺ蛻ｶ驥榊�?
            if (m_packetManager) {
                m_packetManager->resetSequence(0);
                // IMPORTANT: 荳崎ｦ∝ｼｺ蛻ｶ隕�尠 frameNumber縲?
                // Probe 逧?GET_DETAIL 菴ｿ逕ｨ蜈ｶ蜀��?frameNumber 菴應ｸｺ邏｢蠑輔?
                // 闍･蜑咲ｫｯ隕�尠莠� frameNumber�御ｼ壼ｯｼ閾ｴ謇譛芽ｯｦ諠�ｯｷ豎る�譌�豕募多荳ｭ縲?
                m_packetManager->setForceOverwriteSequence(false);
            }
            
            // 扈ｧ扈ｭ謇ｧ陦梧ｭ｣蟶ｸ逧�眺謾ｾ豬∫ｨ?
            proceedWithPlay(url, iface);
        });
        return;
    }

    // [NEW] 闔ｷ蜿夜ｦ夜｡ｵ騾我ｸｭ逧�ｽ大�?
    QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : "AUTO";
    proceedWithPlay(url, iface);
}

void RTSPAnalysisPage::onProbeConnectionChanged(bool connected)
{
    if (connected) {
        m_probeConnectionStatus->setText("Connected");
        m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #32D74B;");
        
        // --- 譬ｸ蠢�ｿｮ螟搾ｼ夊ｿ樊磁成功蜷朱㍾譁ｰ譽譟･邇ｯ蠅?---
        // 蜷守ｫｯ謠先揀蜷ｯ蜉ｨ髴隕∵慮髣ｴ�瑚ｿ樊磁成功隸ｴ譏主錘遶ｯ蟾ｲ蟆ｱ扈ｪ�梧ｭ､譌ｶ驥肴眠譽譟･譚�剞迥ｶ諤?
        updateEnvironmentStatus(); 

        if (m_probeClient) {
            m_probeClient->sendSubscribeDiagnosis();
            if (m_isAnalyzing && m_urlInput && !m_urlInput->text().isEmpty()) {
                m_probeClient->sendStartCapture(m_urlInput->text());
            }
        }
    } else {
        m_probeConnectionStatus->setText("Connected");
        m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #FF9500;");
        m_useBackendTruth = false;
    }
}

void RTSPAnalysisPage::proceedWithPlay(const QString& url, const QString& selectedIface)
{
    if (m_probeLogView) m_probeLogView->append(QString("[INFO] Preparing play environment: %1").arg(url));
    m_playButton->setEnabled(true);
    m_playButton->setText("Start Analysis");

    // Reset UI
    qDebug() << "[RTSPAnalysisPage] Proceeding with play for:" << url << "on" << selectedIface;
    m_signalingTable->setRowCount(0);
    m_sdpTranslationText->clear();
    m_lastSdpInfo = SDPInfo();
    m_statusLabel->setText(QString("Connecting to: %1").arg(url));

    // Start analysis
    m_analyzer->startAnalysis(url);

    // [NEW] Dynamic RTP Port Discovery & TShark Injection
    // Gate Control: 莉�ｯｹ蜑咲ｫｯ譛ｬ蝨ｰ謚灘桁蛛夂識蠅�｣譟･�御ｸ榊ｽｱ蜩崎ｧ�｢第眺謾?
    // 驥崎ｦ�ｼ壼ｽ� Probe 閨泌勘蠑蜷ｯ譌ｶ�梧鞄蛹�罰蜷守ｫｯ�育ｮ｡逅�遭譚�剞�画鴬陦鯉ｼ悟燕遶ｯ譌�髴邂｡逅�遭譚��?
    // 菴ｿ逕ｨ m_shouldBeConnected 閠碁撼 isConnected()�碁∩蜈榊錘遶ｯ蜷ｯ蜉ｨ荳ｭ逧�慮蠎城琉鬚?
    auto envStatus = EnvironmentChecker::checkAll();
    bool probeCaptureActive = m_shouldBeConnected;
    bool captureReady = probeCaptureActive || (envStatus.isAdmin && envStatus.tsharkAvailable && envStatus.npcapAvailable);
    if (!captureReady && m_probeLogView) {
        QStringList gateWarnings;
        if (!envStatus.isAdmin) gateWarnings << "No Admin rights";
        if (!envStatus.tsharkAvailable) gateWarnings << "TShark missing";
        if (!envStatus.npcapAvailable) gateWarnings << "Npcap missing";
        m_probeLogView->append(QString("[SYS] Capture environment incomplete (%1). Deep diagnosis unavailable.").arg(gateWarnings.join(", ")));
    } else if (probeCaptureActive && m_probeLogView) {
        m_probeLogView->append("[SYS] Backend Probe active (Admin). Deep diagnosis enabled.");
    }

    int targetRtpPort = 0;
    connect(m_analyzer, &RTSPAnalyzerThread::rtpPortDiscovered, this, [this, url, captureReady](int port) {
        if (!captureReady) return; // 謚灘桁邇ｯ蠅�ｸ肴ｻ｡雜ｳ�瑚ｷｳ霑� TShark
        if (port > 0 && m_tshark && !m_tshark->isRunning()) {
            QString host = QUrl(url).host();
            QString iface = m_tshark->detectInterfaceForHost(host);
            if (!iface.isEmpty()) {
                m_tshark->startLiveCapture(iface, "", "", port);
                if (m_probeLogView) m_probeLogView->append(QString("[TShark] RTP port %1 discovered. Injecting live capture.").arg(port));
            }
        }
    }, Qt::SingleShotConnection);

    // Auto-linkage
    if (m_probeClient && m_probeClient->isConnected() && m_probeLinkageToggle->isChecked()) {
        QString iface = selectedIface;
        if (iface == "AUTO") iface = ""; 
        
        // 蜈懷ｺ包ｼ壼ｦよ棡騾臥噪譏?AUTO 荳?tshark 蜿ｯ逕ｨ�悟ｰ晁ｯ募ｸｮ謗｢髓亥ｻｺ隶ｮ荳荳?
        if (iface.isEmpty() && m_tshark) {
            QString host = QUrl(url).host();
            m_tshark->cacheInterfaceList();
            iface = m_tshark->detectInterfaceForHost(host);
        }

        if (m_probeLogView) {
            m_probeLogView->append(QString("[CMD] 謗｢髓域鞄蛹�星蜉ｨ: 鄂大今=%1").arg(iface.isEmpty() ? "AUTO" : iface));
        }
        m_probeClient->sendStartCapture(url, iface);
    }

    // 蠎丞捷蟇ｹ鮨撰ｼ壼ｽ馴㍾譁ｰ蠑蟋句�譫先慮�檎｡ｮ菫晞㍾鄂ｮ蜈ｨ螻蠎丞捷�悟ｹｶ蠑蜷ｯ蠑ｺ蛻ｶ驥榊�?
    if (m_packetManager) {
        m_packetManager->resetSequence(0);
        // 蜷御ｸ奇ｼ壻ｿ晄�?Probe 逧?frameNumber 荳崎｢ｫ隕�尠�悟凄蛻?PACKET_DETAIL 譌�豕戊ｿ泌屓
        m_packetManager->setForceOverwriteSequence(false);
    }
    
    // 貂�ｩｺ隸ｦ諠�ｼ灘ｭ伜�?UI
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

    // 蛛懈ｭ｢ TShark 螳樊慮謚灘桁
    if (m_tshark && m_tshark->isRunning()) {
        m_tshark->stopCapture();
        qDebug() << "[RTSPAnalysisPage] TShark live capture stopped";
    }

    // Auto-stop Probe capture if enabled
    if (m_probeClient && m_probeClient->isConnected() && m_probeLinkageToggle && m_probeLinkageToggle->isChecked()) {
        m_probeClient->sendStopCapture();
        if (m_probeLogView) {
            m_probeLogView->append("[AUTO] 蛛懈ｭ｢謗｢髓郁＃蜉ｨ謚灘桁");
        }
    }

    m_playButton->setEnabled(true);
    m_isAnalyzing = false;
}

void RTSPAnalysisPage::onSignalingRecordCaptured(const SignalingRecord& record)
{
    // 闃り�讓｡蠑擾ｼ壻ｻ�惠菫｡莉?Tab 蠑蜷ｯ譌ｶ謇肴峩譁?UI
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
    QString snapshot = QString("### [蠑ょｸｸ蠢ｫ辣ｧ] %1\n- **邀ｻ蝙�**: %2\n- **謠剰ｿｰ**: %3\n- **譛霑第冠譁��迚?(Expert Logic)**:\n").arg(timestamp, type, description);
    
    if (m_expertModel && m_packetManager) {
        int total = m_expertModel->rowCount();
        int count = 0;
        // 謚灘叙譛蜷?5 譚｡謚･譁�遭隕?
        for (int i = total - 1; i >= 0 && count < 5; --i) {
            snapshot += QString("  - Frame %1\n").arg(m_expertModel->getRowText(i));
            count++;
        }
    }
    snapshot += "\n";
    m_anomalySnapshots.append(snapshot);
    
    // 螯よ棡蠢ｫ辣ｧ霑�､夲ｼ御ｿ晉蕗譛霑?20 譚?
    if (m_anomalySnapshots.size() > 20) {
        m_anomalySnapshots.removeFirst();
    }

    // 蜴滓怏騾ｻ霎托ｼ壽仞遉ｺ蝨ｨ迥ｶ諤∵��
    m_statusLabel->setText(QString("⚠️��� %1: %2").arg(type, description));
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
            // 譁ｭ豬∵慮蠎皮ｫ句叉蜈ｳ髣ｭ逵溷ｼ譬�ｿ暦ｼ碁∩蜈榊錘扈ｭ豈丈ｸｪ tick 驛ｽ蛻ｷ螻?warn
            m_useBackendTruth = false;
            static qint64 s_lastTimeoutWarnMs = 0;
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            if (m_probeLogView && (nowMs - s_lastTimeoutWarnMs) > 2000) {
                m_probeLogView->append("[WARN] 謗｢髓域焚謐ｮ雜�慮�瑚�蜉ｨ蝗樣蛻ｰ蠖ｱ蟄蝉ｿ｡蜿?(Shadow Signal)");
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
                if (m_probeLogView) m_probeLogView->append("[⚠️��� 协议螟ｱ辟ｦ] 譽豬句芦隗�｢第ｵ�ｼ御ｽ�ｽ醍ｻ懷ｼ墓梼譛ｪ閭ｽ隸�悪蜃ｺ RTP 蛹?(Check Interface/Protocol)");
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
        QString("GOP 蛛･蠎ｷ蠎? %1% | 帧謨ｰ: %2 | 譌ｶ髟ｿ: %3ms")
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
    
    m_metadataLabel->setText("豬∵�ｼ蠑剰ｯｦ諠? " + info);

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

    QString info = QString("<b>鄂醍ｻ應ｸ｢蛹� (RTP)</b>: %1% (%2/%3) | <b>騾ｻ霎台ｸ｢帧 (App)</b>: %4% (%5/%6)")
        .arg(netLossRate, 0, 'f', 2)
        .arg(stats.lostPackets)
        .arg(stats.totalPackets)
        .arg(appLossRate, 0, 'f', 2)
        .arg(stats.appLostFrames)
        .arg(stats.appTotalFramesExpected);
    
    m_lossDetailsLabel->setText("莨�霎楢ｴｨ驥�: " + info);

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
    m_statusLabel->setText(QString("髞呵ｯｯ: %1").arg(error));
    ModernMessageDialog::showError(this, "蛻�梵髞呵ｯｯ", error);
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

    // Method/Status 窶?for responses (method empty), show "statusCode statusText"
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

    // Headers - 謾ｹ霑帶仞遉ｺ譬ｼ蠑�
    QString headersStr;
    for (auto it = record.headers.begin(); it != record.headers.end(); ++it) {
        if (!headersStr.isEmpty()) headersStr += " | ";
        headersStr += it.key() + "=" + it.value();
    }
    auto* headersItem = new QTableWidgetItem(headersStr);
    headersItem->setToolTip(headersStr);  // 螳梧紛菫｡諱ｯ蝨ｨtooltip荳?
    m_signalingTable->setItem(row, 5, headersItem);

    // 閾ｪ蜉ｨ貊壼勘蛻ｰ譛譁ｰ陦�
    m_signalingTable->scrollToItem(m_signalingTable->item(row, 0), QAbstractItemView::EnsureVisible);
    m_signalingTable->update();
    m_signalingTable->viewport()->update();
}

void RTSPAnalysisPage::updateSDPTranslation(const SDPInfo& sdpInfo)
{
    SDPTranslator translator;
    QString translation = translator.translate(sdpInfo);

    // 螯よ棡譛牙次蟋玖｡梧焚謐ｮ�御ｹ滄刋蜉�荳雁悉
    if (!sdpInfo.rawLines.isEmpty()) {
        translation += "\n\n=== 蜴溷ｧ鬼DP謨ｰ謐ｮ ===\n";
        translation += sdpInfo.rawLines.join("\n");
    }

    m_sdpTranslationText->setText(translation);
    qDebug() << "[RTSPAnalysisPage] SDP text set, length:" << translation.length() << "widget visible:" << m_sdpTranslationText->isVisible() << "size:" << m_sdpTranslationText->size();
    m_sdpTranslationText->update();
}

void RTSPAnalysisPage::updateQoSDisplay(const RTPStats& stats)
{
    // 闔ｷ蜿也嶌蟇ｹ譌ｶ髣ｴ�育ｧ抵ｼ?
    static qint64 startTime = QDateTime::currentMSecsSinceEpoch();
    double currentTime = (QDateTime::currentMSecsSinceEpoch() - startTime) / 1000.0;
    
    // 更新迥ｶ諤∵�冗ｮ隕∵仞遉?- VLC style: 蟾ｲ隗｣螟咲畑/蟾ｲ隗｣遐?荳｢螟ｱ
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
        qosStatus = QString("蟾ｲ隗｣螟咲畑: %1 | 蟾ｲ隗｣遐? %2 | 荳｢螟ｱ: %3 (%4%) | 抖动: %5ms")
            .arg(playerStats.packetsReceived)
            .arg(playerStats.frameCount)
            .arg(playerStats.packetsLost)
            .arg(QString::number(demuxLossRate, 'f', 2))
            .arg(QString::number(stats.jitterMs, 'f', 1));
    } else {
        qosStatus = QString("蠎皮畑螻ゆｸ｢蛹? %1% | 抖动: %2ms | 帧謨ｰ: %3")
            .arg(QString::number(lossRate, 'f', 2))
            .arg(QString::number(stats.jitterMs, 'f', 1))
            .arg(stats.totalPackets);
    }
    m_statusLabel->setText(qosStatus);
    
    // 1. 更新丢包�紫蝗ｾ陦?
    if (m_lossGraph && m_lossChart) {
        m_lossGraph->addData(currentTime, lossRate);
        m_lossChart->xAxis->setRange(currentTime, 60, Qt::AlignRight);
        m_lossChart->yAxis->rescale();
        if (m_lossChart->yAxis->range().upper < 5) m_lossChart->yAxis->setRangeUpper(5);
        m_lossChart->replot();
    }
    
    // 2. 更新豈皮音邇�崟陦?
    if (m_bitrateGraph && m_bitrateChart) {
        m_bitrateGraph->addData(currentTime, stats.bitrateKbps);
        m_bitrateChart->xAxis->setRange(currentTime, 60, Qt::AlignRight);
        m_bitrateChart->yAxis->rescale();
        if (m_bitrateChart->yAxis->range().upper < 1000) m_bitrateChart->yAxis->setRangeUpper(2000);
        m_bitrateChart->replot();
    }
    
    // 3. 更新抖动蝗ｾ陦ｨ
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
        script += "    Note over Client,Server: 等待�黒闔ｷ菫｡莉､...\n";
    }
    
    return script;
}

void RTSPAnalysisPage::onExportJson()
{
    try {
        if (!m_isAnalyzing) {
            ModernMessageDialog::showWarning(this, "导出 JSON", "请先开始分析，再导出 JSON 报告。");
            return;
        }
        
        // Get file path from user
        QString filePath = QFileDialog::getSaveFileName(
            this,
            "导出JSON蛻�梵謚･蜻�",
            QString("rtsp_analysis_%1.json").arg(QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss")),
            "JSON譁�ｻｶ (*.json)"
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
            ModernMessageDialog::showError(this, "导出螟ｱ雍･", "逕滓�JSON蜀�ｮｹ螟ｱ雍･");
            return;
        }
        
        // Save to file
        if (exporter.saveToFile(filePath, jsonContent)) {
            ModernMessageDialog::showInfo(this, "导出成功",
                QString("JSON 报告已保存至:\n%1\n\n内容长度: %2 字符")
                .arg(filePath, QString::number(jsonContent.length())));
        } else {
            ModernMessageDialog::showError(this, "导出失败",
                QString("%1").arg(exporter.getLastError()));
        }
    } catch (const std::exception& e) {
        ModernMessageDialog::showError(this, "", 
            QString("%1").arg(e.what()));
    } catch (...) {
        ModernMessageDialog::showError(this, "导出失败", "导出过程中发生未知异常");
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
    QString filePath = QFileDialog::getSaveFileName(this, "导出蛻�梵謚･蜻�", 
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

    // [Step 4] 霑ｽ蜉�蠖ｱ蟄先冠蜻企寔謌先焚謐ｮ (菫｡莉､蜈ｨ驥� + 蠑ょｸｸ蠢ｫ辣ｧ)
    mdContent += "\n\n## --- 蠖ｱ蟄先冠蜻� (Shadow Diagnostic Evidence) ---\n";
    mdContent += "> 豁､遶�闃ょ桁蜷ｫ譛ｪ扈剰ｿ�ｻ､逧�ｺ募ｱりｯ∵紺�檎畑莠取ｷｱ蠎ｦ蝗樊ｺｯ蛻�梵縲�n\n";

    if (!m_signalingShadowLog.isEmpty()) {
        mdContent += "### 1. 蜈ｨ驥丈ｿ｡莉､蠖ｱ蟄先律蠢� (RAW Signaling Log)\n";
        mdContent += "```text\n" + m_signalingShadowLog + "```\n\n";
    }

    if (!m_anomalySnapshots.isEmpty()) {
        mdContent += "### 2. 蠑ょｸｸ邇ｰ蝨ｺ蠢ｫ辣ｧ (Anomaly Snapshots)\n";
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
    
    // 迚ｩ逅�ｺｧ蠑ｺ蜉帶ｸ�沖�壼ｽｻ蠎暮楳豈∵園譛牙ｷｲ譛臥噪蟄先而莉ｶ�碁亟豁｢譌ｧ迚域悽逧�ｹｽ轣ｵ扈�ｻｶ谿狗蕗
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
    m_videoContainer = new QGroupBox("隗�｢第眺謾ｾ", this);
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
        { m_naluTimelineWidget,    "GOP 深度诊断", 3, m_enableGopCheck },
        { m_deepDiagnosisWidget,   "深度诊断",    4, m_enableExpertCheck },
        { m_sequenceDiagramWidget, "序列图",      5, m_enablePerformanceCheck },
        { m_signalingViewWidget,   "信令记录",    6, m_enableSignalingCheck },
        { m_qosChartsWidget,       "QoS 图表",    7, m_enableQosCheck },
        { m_sdpTranslationWidget,  "SDP 翻译",    8, m_enableSdpCheck }
    };

    // Initial population of static tabs
    m_analysisTabs->clear();
    updateTabVisibility();

    // 隶ｾ鄂ｮ Tab 蝗ｾ譬� (Index 0 Dashboard)
    m_analysisTabs->setTabIcon(0, QIcon(":/icons/dashboard.png")); 
    m_analysisTabs->setTabIcon(1, QIcon(":/icons/assessment.png")); 
    
    // Remaining Setup
    // setupControlBar(); // [REMOVE] Avoid double initialization

    // Force table refresh when deep diagnosis tab becomes visible
    connect(m_analysisTabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (!m_analysisTabs) return;
        if (m_analysisTabs->tabText(index) != "豺ｱ蠎ｦ诊断") return;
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

    m_nativeFlowWidget = nullptr;
    auto* seq = new SequenceDiagramWidget(m_sequenceDiagramWidget);
    layout->addWidget(seq);
    connect(seq, &SequenceDiagramWidget::recordSelected, this, &RTSPAnalysisPage::onSignalingRecordSelected);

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
            if (m_analysisTabs->tabText(i) == "豺ｱ蠎ｦ诊断") {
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
    m_signalingTable->setColumnWidth(5, 400);  // Headers - 蠅槫刈蝗ｺ螳壼ｮｽ蠎ｦ
    m_signalingTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Interactive);  // Headers蛻怜庄隹�紛
    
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
        chart->xAxis->setLabel("譌ｶ髣ｴ (s)");
        chart->yAxis->setLabel(yAxisLabel);
        
        auto* graph = chart->addGraph();
        graph->setPen(QPen(color, 2));
        graph->setBrush(QBrush(color.lighter(150)));
        
        chart->xAxis->setRange(0, 60); // 鮟倩ｮ､譏ｾ遉ｺ60遘?
        chart->yAxis->setRange(0, 10); // 蛻晏ｧ戯霓ｴ闌��?
        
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
    
    auto jitterResult = createChart("抖动蛻�梵 (ms)", "抖动", QColor(255, 193, 7));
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
    if (m_scoreDashboardWidget) return;

    m_scoreDashboardWidget = new QWidget();
    m_scoreDashboardWidget->setStyleSheet("background-color: #F8F9FA;");
    auto* mainLayout = new QVBoxLayout(m_scoreDashboardWidget);
    mainLayout->setContentsMargins(20, 20, 20, 20);
    mainLayout->setSpacing(15);

    // --- 1. 鬘ｶ驛ｨ隸��蜊｡迚��?---
    auto* topLayout = new QHBoxLayout();
    
    // 諤ｻ蛻�怕邇ｯ讓｡諡溷今迚�
    auto* scoreCard = new QFrame();
    scoreCard->setObjectName("ScoreCard");
    scoreCard->setMinimumSize(220, 180);
    scoreCard->setStyleSheet("QFrame#ScoreCard { background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #FFFFFF, stop:1 #F0F4F8); border: 2px solid #0078D4; border-radius: 15px; }");
    auto* scoreLayout = new QVBoxLayout(scoreCard);
    
    auto* scoreTitle = new QLabel("协议蜈ｨ驥剰ｯ�ｼｰ得分�");
    scoreTitle->setAlignment(Qt::AlignCenter);
    scoreTitle->setStyleSheet("color: #666; font-size: 14px; font-weight: bold;");
    
    m_overallScoreLabel = new QLabel("100.0");
    m_overallScoreLabel->setAlignment(Qt::AlignCenter);
    m_overallScoreLabel->setStyleSheet("font-size: 64px; font-weight: 900; color: #107C10;");
    
    m_scoreCategoryLabel = new QLabel("莨倡ｧ (Health: Excellent)");
    m_scoreCategoryLabel->setAlignment(Qt::AlignCenter);
    m_scoreCategoryLabel->setStyleSheet("font-size: 16px; font-weight: bold; color: #107C10; padding: 5px; background: #E6F4EA; border-radius: 4px;");
    
    scoreLayout->addWidget(scoreTitle);
    scoreLayout->addWidget(m_overallScoreLabel);
    scoreLayout->addWidget(m_scoreCategoryLabel);
    
    // 维度评估简报
    auto* dimContainer = new QGroupBox("维度评估简报");
    dimContainer->setStyleSheet("QGroupBox { border: 1px solid #D0D0D0; border-radius: 8px; margin-top: 10px; padding-top: 15px; font-weight: bold; }");
    auto* dimLayout = new QGridLayout(dimContainer);
    
    auto addDimRow = [&](const QString& name, QLabel*& valLabel, int row, const QString& color) {
        auto* nameLabel = new QLabel(name);
        nameLabel->setStyleSheet("font-size: 13px; color: #333;");
        valLabel = new QLabel("-- / 100");
        valLabel->setStyleSheet(QString("font-size: 14px; font-weight: bold; color: %1;").arg(color));
        dimLayout->addWidget(nameLabel, row, 0);
        dimLayout->addWidget(valLabel, row, 1, Qt::AlignRight);
    };
    
    addDimRow("菫｡莉､蜷郁ｧ�ｺ?(Signaling)", m_complianceScoreLabel, 0, "#0078D4");
    addDimRow("莨�霎灘▼蠎ｷ蠎?(Transport)", m_transportScoreLabel, 1, "#107C10");
    addDimRow("码流∝粋隗�ｺ?(Bitstream)", m_codecScoreLabel, 2, "#5C2D91");
    
    topLayout->addWidget(scoreCard);
    topLayout->addWidget(dimContainer, 1);
    mainLayout->addLayout(topLayout);

    // --- 2. 譬ｸ蠢��ｸ譟･遏ｩ髦ｵ ---
    auto* matrixGroup = new QGroupBox("蜈ｨ驥丞刻隶ｮ譬ｸ譟･遏ｩ髦ｵ (Comprehensive Compliance Matrix)");
    matrixGroup->setStyleSheet("QGroupBox { border: 1px solid #0078D4; border-radius: 8px; margin-top: 5px; padding-top: 20px; font-weight: bold; font-size: 14px; color: #0078D4; }");
    auto* matrixLayout = new QVBoxLayout(matrixGroup);
    
    m_complianceTable = new QTableWidget(0, 6);
    m_complianceTable->setHorizontalHeaderLabels({"状态", "维度", "检查项 (Checkpoint)", "官方标准", "数据支撑 (Evidence)", "分值"});
    m_complianceTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_complianceTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_complianceTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_complianceTable->setColumnWidth(0, 50);
    m_complianceTable->setColumnWidth(1, 80);
    m_complianceTable->setColumnWidth(3, 150);
    m_complianceTable->setColumnWidth(5, 60);
    
    m_complianceTable->setAlternatingRowColors(true);
    m_complianceTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_complianceTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_complianceTable->setStyleSheet(
        "QTableWidget { background: white; gridline-color: #E0E0E0; border-radius: 4px; }"
        "QHeaderView::section { background: #F0F0F0; font-weight: bold; padding: 6px; border: 1px solid #D0D0D0; }"
        "QTableWidget::item { padding: 10px; }"
    );
    
    matrixLayout->addWidget(m_complianceTable);
    mainLayout->addWidget(matrixGroup, 1);

    // --- 3. 蠎暮Κ专家菫ｮ螟榊�?---
    auto* bottomLayout = new QHBoxLayout();
    
    auto* dedGroup = new QGroupBox("⚠️?专家菫ｮ螟榊ｻｺ隶ｮ (Expert Remediation)");
    dedGroup->setStyleSheet("QGroupBox { border: 1px solid #D13438; border-radius: 8px; color: #D13438; font-weight: bold; }");
    auto* dedLayout = new QVBoxLayout(dedGroup);
    m_deductionList = new QListWidget();
    m_deductionList->setStyleSheet("border: none; background: transparent; color: #D13438; font-size: 12px;");
    dedLayout->addWidget(m_deductionList);
    bottomLayout->addWidget(dedGroup, 1);
    
    auto* actionLayout = new QVBoxLayout();
    auto* exportBtn = new QPushButton("导出专业评估报告 (Markdown)");
    exportBtn->setMinimumSize(250, 45);
    exportBtn->setStyleSheet("QPushButton { background: #0078D4; color: white; border-radius: 6px; font-weight: bold; font-size: 14px; } "
                             "QPushButton:hover { background: #005A9E; }");
    connect(exportBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::exportDashboardMarkdown);
    
    auto* copyBtn = new QPushButton("复制诊断建议");
    copyBtn->setMinimumSize(250, 35);
    copyBtn->setStyleSheet("QPushButton { background: white; border: 1px solid #0078D4; color: #0078D4; border-radius: 6px; }");
    connect(copyBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::copyDeductionsToClipboard);
    
    actionLayout->addWidget(exportBtn);
    actionLayout->addWidget(copyBtn);
    actionLayout->addStretch();
    bottomLayout->addLayout(actionLayout);
    
    mainLayout->addLayout(bottomLayout);

    m_analysisTabs->addTab(m_scoreDashboardWidget, "评估仪表盘");
}

void RTSPAnalysisPage::onNaluCaptured(const NALUInfo& info)
{
    // GOP 闃り�讓｡蠑�: 莉�惠 Tab 蜿ｯ隗∵慮謇崎ｿ幄｡梧焚謐ｮ遘ｯ邏ｯ蜥?UI 更新 (Requirement 6.4B)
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
                QString("GOP 髣ｴ髫�: avg=%1ms  min=%2ms  max=%3ms")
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
                m_gopPatternLabel->setText(QString("GOP 扈捺桷: %1").arg(pattern));
                lastPattern = pattern;
                patternRepeatCount = 0;
            } else {
                patternRepeatCount++;
            }
        }
    }

    // Update GOP color bar
    updateGopBar();

    // Only add key events to table (IDR, SPS, PPS, VPS) 窶?skip P/B slices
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
            case NALUType::IDR: typeStr = "IDR (蜈ｳ髞ｮ蟶?"; break;
            case NALUType::SPS: typeStr = "SPS (蠎丞�参数)"; break;
            case NALUType::PPS: typeStr = "PPS (蝗ｾ蜒丞盾謨ｰ)"; break;
            case NALUType::VPS: typeStr = "VPS (隗�｢大盾謨ｰ)"; break;
            case NALUType::SEI: typeStr = "SEI (蠅槫ｼｺ菫｡諱ｯ)"; break;
            default: typeStr = "Slice"; break;
        }
        
        if (!info.complianceValid) {
            typeStr += QString(" [❌%1]").arg(info.complianceError);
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
    QLabel* title = new QLabel("GOP 扈捺桷蛻�梵", m_naluTimelineWidget);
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
    m_gopHealthLabel = new QLabel("GOP 蛛･蠎ｷ蠎? 等待�焚謐ｮ...", m_naluTimelineWidget);
    m_gopHealthLabel->setStyleSheet("font-size: 12px; color: #107C10; font-weight: bold; background: #F0FFF0; padding: 4px 8px; border-radius: 4px; border: 1px solid #D0F0D0;");
    healthRow->addWidget(m_gopHealthLabel);
    
    m_gopPatternLabel = new QLabel("GOP 扈捺桷: 等待��譫�...", m_naluTimelineWidget);
    m_gopPatternLabel->setStyleSheet("font-size: 12px; color: #333; font-weight: bold; background: #F5F5F5; padding: 4px 8px; border-radius: 4px; border: 1px solid #E0E0E0;");
    healthRow->addWidget(m_gopPatternLabel);
    healthRow->addStretch();
    layout->addLayout(healthRow);

    // Detailed Stats Row
    auto* statsRow = new QHBoxLayout();
    m_gopCountLabel = new QLabel("累计帧数: 等待�焚謐ｮ...", m_naluTimelineWidget);
    m_gopCountLabel->setStyleSheet("font-size: 11px; color: #666; padding: 2px 0;");
    statsRow->addWidget(m_gopCountLabel);
    statsRow->addStretch();
    layout->addLayout(statsRow);

    m_gopIntervalLabel = new QLabel("GOP 髣ｴ髫�: 等待�焚謐ｮ...", m_naluTimelineWidget);
    m_gopIntervalLabel->setStyleSheet("font-size: 11px; color: #666; padding: 2px 0;");
    layout->addWidget(m_gopIntervalLabel);

    m_metadataLabel = new QLabel("豬∵�ｼ蠑剰ｯｦ諠? 等待�ｧ｣譫�...", m_naluTimelineWidget);
    m_metadataLabel->setStyleSheet("font-size: 12px; color: #0078D4; background: #F0F7FF; padding: 6px; border-radius: 4px; border: 1px solid #CDE6FF; margin: 2px 0;");
    layout->addWidget(m_metadataLabel);

    // [NEW] NALU Compliance Status in NALU Tab
    m_naluComplianceLabel = new QLabel("NALU 蜷郁ｧ�? 等待�ｯ�ｼｰ...", m_naluTimelineWidget);
    m_naluComplianceLabel->setStyleSheet("font-size: 12px; color: #E67E22; background: #FFF5E6; padding: 6px; border-radius: 4px; border: 1px solid #FFE0B2; margin: 2px 0;");
    layout->addWidget(m_naluComplianceLabel);

    m_lossDetailsLabel = new QLabel("莨�霎楢ｴｨ驥�: 等待��譫�...", m_naluTimelineWidget);
    m_lossDetailsLabel->setStyleSheet("font-size: 12px; color: #D13438; background: #FFF4F4; padding: 6px; border-radius: 4px; border: 1px solid #FFD8D8; margin: 2px 0;");
    layout->addWidget(m_lossDetailsLabel);

    // GOP color bar 窶?each frame is a colored block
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
    addLegend("#0078D4", "P 帧"); 
    addLegend("#00B7C3", "B 帧");
    addLegend("#16C60C", "SPS/PPS"); 
    addLegend("#F9F1A0", "SEI");
    legendBar->addStretch();
    layout->addLayout(legendBar);

    // Key events table (only IDR, SPS, PPS, VPS)
    auto* tableLabel = new QLabel("蜈ｳ髞ｮ帧莠倶ｻ?(IDR / SPS / PPS / VPS)", m_naluTimelineWidget);
    tableLabel->setStyleSheet("font-size: 12px; font-weight: bold; color: #444; margin-top: 6px;");
    layout->addWidget(tableLabel);

    m_naluTable = new QTableWidget(m_naluTimelineWidget);
    m_naluTable->setColumnCount(3);
    m_naluTable->setHorizontalHeaderLabels({"逶ｸ蟇ｹ譌ｶ髣ｴ (ms)", "NALU 邀ｻ蝙�", "螟ｧ蟆� (Bytes)"});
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
    m_periodicUpdateTimer->start(); // 蜈ｳ髞ｮ�壼ｿ�｡?start() 蜷ｦ蛻吝ｺ丞�蝗ｾ蜥瑚ｯ��豌ｸ霑應ｸ肴峩譁?
}

void RTSPAnalysisPage::setupControlBar()
{
    // 扈域栫髦ｲ蠕｡�壼ｦよ棡蟾ｲ扈丞ｭ伜惠�悟�蠖ｻ蠎暮楳豈?
    if (m_controlPanel) {
        qDebug() << "[RTSPAnalysisPage] setupControlBar: Physically deleting existing control panel";
        delete m_controlPanel; 
        m_controlPanel = nullptr;
    }

    // 迚ｩ逅�囈遖ｻ�壻ｽｿ逕ｨ荳荳ｪ騾乗�荳疲裏譬ｷ蠑冗�?Widget 蛹�｣ｹ GroupBox�碁亟豁｢蜈ｨ螻譬ｷ蠑乗ｺ｢蜃ｺ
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
    
    // RTSP蝨ｰ蝮
    auto* urlLabel = new QLabel("RTSP蝨ｰ蝮:", groupBox);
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
    
    // 謦ｭ謾ｾ謖蛾聴
    m_playButton = new QPushButton("开始分析", groupBox);
    m_playButton->setFixedSize(110, 36);
    m_playButton->setStyleSheet(R"(
        QPushButton {
            background-color: #007AFF; color: white; border: none; border-radius: 8px; font-weight: 600;
        }
        QPushButton:hover { background-color: #0051D5; }
    )");
    
    // [NEW] 鄂大今騾画叫譬�ｭｾ
    QLabel* ifaceLabel = new QLabel("鄂大今:", groupBox);
    ifaceLabel->setStyleSheet("font-size: 13px; color: #86868B; font-weight: 600;");

    m_interfaceCombo = new QComboBox(groupBox);
    m_interfaceCombo->addItem("AUTO (閾ｪ蜉ｨ謗｢豬�)", "AUTO");
    
    // [NEW] 蜑咲ｫｯ荳ｻ蜉ｨ譫壻ｸｾ譛ｬ蝨ｰ鄂大今�御ｸ榊�蟷ｲ遲画爾髓?
    QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& iface : interfaces) {
        // Windows 荳?IsUp/IsRunning 譛画慮荳榊庄髱��幄ｿ咎㈹莉�ｿ�ｻ､蝗樒識蜿｣
        if (iface.flags().testFlag(QNetworkInterface::IsLoopBack)) continue;

        QString displayName = iface.humanReadableName();
        if (displayName.isEmpty()) displayName = iface.name();

        // 莨伜�螻慕､ｺ IPv4�瑚凶豐｡譛我ｹ溷�隶ｸ蜉�蜈･�郁�蟆大庄莉･隶ｩ逕ｨ謌ｷ蟆晁ｯ募�謐｢��
        QString ipStr;
        const QList<QNetworkAddressEntry> entries = iface.addressEntries();
        for (const auto& entry : entries) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol) {
                const QString ip = entry.ip().toString();
                if (!ip.startsWith("169.254.")) { // 霑�ｻ､ APIPA
                    ipStr = ip;
                    break;
                }
            }
        }

        const QString text = ipStr.isEmpty() ? displayName : QString("%1 (%2)").arg(displayName, ipStr);
        m_interfaceCombo->addItem(text, iface.name());
    }
    
    m_interfaceCombo->setFixedWidth(220); // 遞榊ｾｮ蜉�螳ｽ莉･譏ｾ遉?IP
    m_interfaceCombo->setStyleSheet(R"(
        QComboBox { 
            padding: 5px 10px; border: 1px solid #D2D2D7; border-radius: 6px; 
            background: #FFFFFF; font-size: 12px; color: #1D1D1F;
        }
        QComboBox::drop-down { border: none; }
        QComboBox QAbstractItemView { border: 1px solid #D2D2D7; selection-background-color: #007AFF; }
    )");
    m_interfaceCombo->setToolTip("选择抓包网卡。AUTO 会自动匹配。");
    
    // 證ょ●謖蛾聴
    m_pauseButton = new QPushButton("暂停", groupBox);
    m_pauseButton->setFixedSize(90, 36);
    m_pauseButton->setStyleSheet("QPushButton { background-color: #8E8E93; color: white; border: none; border-radius: 8px; font-weight: 600; }");
    
    // 迥ｶ諤?
    m_statusLabel = new QLabel("蟆ｱ扈ｪ", groupBox);
    m_statusLabel->setStyleSheet("font-size: 13px; color: #86868B; font-weight: 500; margin-left: 10px; background: transparent;");
    
    // 蜈ｨ螻导出謖蛾聴 (Markdown)
    QPushButton* globalExportBtn = new QPushButton("导出 MD", groupBox);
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
    controlLayout->addWidget(ifaceLabel); // 豺ｻ蜉�譬�ｭｾ
    controlLayout->addWidget(m_interfaceCombo); // 豺ｻ蜉�荳区級譯?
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
    // 蜀�ｮｹ螳ｹ蝎ｨ�域叛蝨?QScrollArea 蜀�ｼ梧髪謖∽ｸ贋ｸ区ｻ壼勘�?
    auto* contentWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(contentWidget);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(20);

    // Section 1: 邇ｯ蠅�ｯ頑妙 (Environment)
    auto* envGroup = new QGroupBox("邉ｻ扈溽識蠅�ｯ頑妙 (Environment Diagnosis)", contentWidget);
    auto* envLayout = new QGridLayout(envGroup);
    envLayout->setContentsMargins(15, 20, 15, 15);
    envLayout->setSpacing(15);

    m_tsharkStatusLabel = new QLabel(envGroup);
    m_npcapStatusLabel = new QLabel(envGroup);
    updateEnvironmentStatus(); // 蛻晏ｧ区｣豬?

    envLayout->addWidget(new QLabel("TShark 迥ｶ諤?"), 0, 0);
    envLayout->addWidget(m_tsharkStatusLabel, 0, 1);
    envLayout->addWidget(new QLabel("Npcap 迥ｶ諤?"), 1, 0);
    envLayout->addWidget(m_npcapStatusLabel, 1, 1);

    auto* refreshEnvBtn = new QPushButton("刷新环境检测", envGroup);
    refreshEnvBtn->setFixedWidth(200);
    refreshEnvBtn->setStyleSheet("QPushButton { background: #f5f5f7; border: 1px solid #d2d2d7; border-radius: 6px; padding: 6px; font-weight: 500; } QPushButton:hover { background: #e8e8ed; }");
    connect(refreshEnvBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::updateEnvironmentStatus);
    envLayout->addWidget(refreshEnvBtn, 2, 0, 1, 2);

    layout->addWidget(envGroup);

    // Section 2: 蛻�梵蠑墓梼控制 (Engine Control) 窶?放在日志嶺ｸ企擇
    auto* controlGroup = new QGroupBox("蛻�梵蠑墓梼控制 (Engine Control)", contentWidget);
    auto* controlLayout = new QVBoxLayout(controlGroup);
    controlLayout->setContentsMargins(15, 20, 15, 15);

    m_enableSignalingCheck = new QCheckBox("蜷ｯ逕ｨ菫｡莉､隶ｰ蠖�", controlGroup);
    m_enableExpertCheck = new QCheckBox("蜷ｯ逕ｨ豺ｱ蠎ｦ诊断 (专家謚･譁�)", controlGroup);
    m_enablePerformanceCheck = new QCheckBox("启用序列图/性能视图", controlGroup);
    m_enableGopCheck = new QCheckBox("蜷ｯ逕ｨ GOP 豺ｱ蠎ｦ诊断", controlGroup);
    m_enableQosCheck = new QCheckBox("蜷ｯ逕ｨ QoS 蝗ｾ陦ｨ", controlGroup);
    m_enableSdpCheck = new QCheckBox("蜷ｯ逕ｨ SDP 鄙ｻ隸�", controlGroup);
    m_hideKeepAliveCheck = new QCheckBox("隐藏 RTSP 菫晄ｴｻ蠢�ｷｳ (GET_PARAMETER)", controlGroup);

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
    auto* fullModeBtn = new QPushButton("�🚀 蜈ｨ驥乗ｷｱ蠎ｦ诊断", controlGroup);
    fullModeBtn->setStyleSheet("QPushButton { background: #34c759; color: white; border-radius: 6px; padding: 8px; font-weight: bold; }");
    auto* liteModeBtn = new QPushButton("�🍃 譫∫ｮ隸�ｼｰ讓｡蠑�", controlGroup);
    liteModeBtn->setStyleSheet("QPushButton { background: #8e8e93; color: white; border-radius: 6px; padding: 8px; font-weight: bold; }");

    btnLayout->addWidget(fullModeBtn);
    btnLayout->addWidget(liteModeBtn);
    btnLayout->addStretch();
    controlLayout->addLayout(btnLayout);

    layout->addWidget(controlGroup);

    // 扈大ｮ夊＃蜉ｨ騾ｻ霎�
    connect(m_hideKeepAliveCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_expertModel) m_expertModel->setHideKeepAlive(checked);
        if (m_packetManager) m_packetManager->setHideKeepAlive(checked);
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

    // 扈大ｮ� Tab 閨泌勘
    auto onCheckToggled = [this](bool) { 
        updateTabVisibility(); 
        // 闃り�讓｡蠑剰＃蜉ｨ (Requirement 6.4B)
        if (m_tshark) {
            // 螯よ棡豺ｱ蠎ｦ诊断 Tab 隐藏�悟ｰ� TShark 謇ｹ螟�炊鬚醍紫髯堺ｸ?0 (證ょ●隗｣譫�)
            m_tshark->setBatchInterval(m_enableExpertCheck->isChecked() ? m_targetBatchInterval : 0);
        }
        
        // GOP 闃り�讓｡蠑�: 隐藏譌ｶ蛛懈ｭ?GOP Bar 貂ｲ譟捺焚謐ｮ遘ｯ邏ｯ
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

    // Section 3: 謗｢髓郁＃蜉ｨ + 日志� (Probe Linkage) 窶?放在蠑墓梼控制荳矩擇
    auto* probeGroup = new QGroupBox("謗｢髓郁＃蜉ｨ控制 (Probe Linkage)", contentWidget);
    auto* probeLayout = new QVBoxLayout(probeGroup);
    probeLayout->setContentsMargins(15, 20, 15, 15);

    auto* probeHeader = new QWidget(probeGroup);
    auto* probeHeaderLayout = new QHBoxLayout(probeHeader);
    probeHeaderLayout->setContentsMargins(0, 0, 0, 0);

    m_probeConnectionStatus = new QLabel("探针连接状态: 未连接", probeHeader);
    m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #86868B;");

    m_probeLinkageToggle = new QPushButton("探针联动", probeHeader);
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
    m_probeLogView->setPlaceholderText("蜑咲ｫｯ信令豬?(菫｡蜿ｷ/迥ｶ諤?...");
    m_probeLogView->setStyleSheet("background: #1e1e1e; color: #00ff00; font-family: 'Consolas'; font-size: 11px; border-radius: 4px; padding: 5px;");

    m_backendLogView = new QTextEdit(probeGroup);
    m_backendLogView->setReadOnly(true);
    m_backendLogView->setPlaceholderText("蜷守ｫｯ螳樊慮豬?(stdout/stderr)...");
    m_backendLogView->setStyleSheet("background: #1e1e1e; color: #ffa500; font-family: 'Consolas'; font-size: 11px; border-radius: 4px; padding: 5px;");

    m_logSplitter = new QSplitter(Qt::Horizontal, probeGroup);
    m_logSplitter->addWidget(m_probeLogView);
    m_logSplitter->addWidget(m_backendLogView);
    m_logSplitter->setStretchFactor(0, 1);
    m_logSplitter->setStretchFactor(1, 1);
    m_logSplitter->setMinimumHeight(200);

    QHBoxLayout* logHeaderLayout = new QHBoxLayout();
    logHeaderLayout->addWidget(new QLabel("荳我ｽ堺ｸ菴楢ｰ�ｯ戊ｧ��?(蟾?蜑咲ｫｯ信令 | 蜿?蜷守ｫｯ螳樊慮):"));
    logHeaderLayout->addStretch();

    QPushButton* copyLogBtn = new QPushButton("螟榊宛日志�", probeGroup);
    copyLogBtn->setFixedWidth(80);
    copyLogBtn->setStyleSheet("QPushButton { background: #f5f5f7; border: 1px solid #d2d2d7; border-radius: 4px; font-size: 11px; }");
    connect(copyLogBtn, &QPushButton::clicked, this, [this]() {
        QString allLog = "--- FRONTEND LOG ---\n" + m_probeLogView->toPlainText() +
                         "\n\n--- BACKEND LOG ---\n" + m_backendLogView->toPlainText();
        QGuiApplication::clipboard()->setText(allLog);
    });

    QPushButton* clearLogBtn = new QPushButton("貂�ｩｺ日志�", probeGroup);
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

    // 逕?QScrollArea 蛹�｣ｹ�梧髪謖∽ｸ贋ｸ区ｻ壼�?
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
            m_tsharkStatusLabel->setText("TShark: Installed");
            m_tsharkStatusLabel->setToolTip(status.tsharkVersion + "\nPath: " + status.tsharkPath);
            m_tsharkStatusLabel->setStyleSheet("color: #107C10;");
        } else {
            m_tsharkStatusLabel->setText("TShark: Not Installed");
            m_tsharkStatusLabel->setToolTip("TShark not found. Please install Wireshark/TShark and ensure PATH is available.");
            m_tsharkStatusLabel->setStyleSheet("color: #D13438;");
        }
    }

    if (m_npcapStatusLabel) {
        if (status.npcapAvailable) {
            m_npcapStatusLabel->setText("✅ Npcap: 已安装");
            m_npcapStatusLabel->setStyleSheet("color: #107C10;");
        } else {
            m_npcapStatusLabel->setText("⚠️��� Npcap: 譛ｪ譽豬句芦");
            m_npcapStatusLabel->setToolTip("未检测到 Npcap。安装后可启用抓包/专家诊断功能。");
            m_npcapStatusLabel->setStyleSheet("color: #797775;");
        }
    }
}

void RTSPAnalysisPage::onToggleProbeLinkage(bool enabled)
{
    m_shouldBeConnected = enabled;
    if (enabled) {
        if (m_probeLinkageToggle) m_probeLinkageToggle->setText("探针联动");
        if (m_probeLogView) m_probeLogView->append("[CMD] 正在霑樊磁 Probe (127.0.0.1:9999)...");
        if (m_probeClient) m_probeClient->connectToProbe();
        if (m_probeReconnectTimer) m_probeReconnectTimer->start();
    } else {
        if (m_probeLinkageToggle) m_probeLinkageToggle->setText("关闭探针联动");
        if (m_probeReconnectTimer) m_probeReconnectTimer->stop();
        if (m_probeClient) m_probeClient->disconnectFromProbe();
        if (m_probeLogView) m_probeLogView->append("[CMD] 蟾ｲ荳ｻ蜉ｨ譁ｭ蠑 Probe 霑樊磁");

        if (m_probeConnectionStatus) {
            m_probeConnectionStatus->setText("Connected");
            m_probeConnectionStatus->setStyleSheet("font-size: 14px; font-weight: 600; color: #86868B;");
        }
    }
}

void RTSPAnalysisPage::onProbeCommandRequested()
{
    if (!m_probeClient || !m_probeClient->isConnected()) {
        ModernMessageDialog::showWarning(this, "探针未连接", "请先开启探针联动并确保探针已连接。");
        return;
    }
    QString url = m_urlInput ? m_urlInput->text() : "";
    m_probeClient->sendStartCapture(url);
    m_probeLogView->append(QString("[CMD] 蟾ｲ下发�?START_CAPTURE: %1").arg(url));
}

void RTSPAnalysisPage::onRefreshEnvironment()
{
    updateEnvironmentStatus();
    if (m_probeLogView) m_probeLogView->append("[CMD] 邇ｯ蠅�憾諤∝ｷｲ蛻ｷ譁ｰ");
}

void RTSPAnalysisPage::onProbeLogMessage(const QString& msg, const QString& type)
{
    if (!m_probeLogView) return;
    
    QString color = "#333333";
    if (type == "error") color = "#FF3B30";
    else if (type == "warn") color = "#FF9500";
    else if (type == "sys") color = "#007AFF";
    else if (type == "CMD") color = "#5856D6";
    
    // 蠅槫ｼｺ�壼ｦよ棡譏ｯ鄂大今菫｡諱ｯ (騾壼ｸｸ蛹�性 GUID 闃ｱ諡ｬ蜿ｷ謌� "Interface" 蜈ｳ髞ｮ蟄?
    QString finalMsg = msg;
    if (msg.contains("{") && msg.contains("}")) {
        color = "#004085"; // 豺ｱ闢晁�?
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
        m_batchCountdownLabel->setText("蛻ｷ譁ｰ蛟定ｮ｡譌? --ms");
        m_batchCountdownLabel->setStyleSheet("color: #666; font-weight: normal;");
        return;
    }
    m_batchCountdownLabel->setText(QString("蛻ｷ譁ｰ蛟定ｮ｡譌? %1ms").arg(remaining));
    if (remaining < 50) m_batchCountdownLabel->setStyleSheet("color: #FF3B30; font-weight: bold;");
    else m_batchCountdownLabel->setStyleSheet("color: #007AFF; font-weight: bold;");
}

void RTSPAnalysisPage::setupDeepDiagnosisArea()
{
    m_deepDiagnosisWidget = new QWidget(this);
    QVBoxLayout* mainLayout = new QVBoxLayout(m_deepDiagnosisWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // 1. 鬘ｶ驛ｨ蟾･蜈ｷ譬?
    QWidget* toolBar = new QWidget(this);
    toolBar->setFixedHeight(50);
    toolBar->setStyleSheet("background: #f8f9fa; border-bottom: 1px solid #dee2e6;");
    QHBoxLayout* toolLayout = new QHBoxLayout(toolBar);
    toolLayout->setContentsMargins(15, 0, 15, 0);
    
    m_freezeBtn = new QPushButton("笶�ｸ� 蜀ｻ扈楢ｧ�崟", this);
    m_freezeBtn->setCheckable(true);
    m_freezeBtn->setFixedWidth(110);
    m_freezeBtn->setStyleSheet("QPushButton { border: 1px solid #ccc; padding: 6px; border-radius: 4px; background: #fff; font-weight: bold; } QPushButton:checked { background: #0078d4; color: white; }");

    m_autoScrollBtn = new QPushButton("筮�ｸ� 閾ｪ蜉ｨ貊壼勘", this);
    m_autoScrollBtn->setCheckable(true);
    m_autoScrollBtn->setChecked(true);
    m_autoScrollBtn->setFixedWidth(110);
    m_autoScrollBtn->setStyleSheet(m_freezeBtn->styleSheet());

    m_packetCountLabel = new QLabel("窗口报文�: 0", this);
    m_packetCountLabel->setStyleSheet("font-weight: bold; color: #0078d4; font-size: 14px;");

    m_totalGlobalCountLabel = new QLabel("累计总数: 0", this);
    m_totalGlobalCountLabel->setStyleSheet("font-weight: bold; color: #2E7D32; font-size: 14px; margin-left: 10px;");

    QPushButton* exportBtn = new QPushButton("�唐 导出 CSV", this);
    exportBtn->setStyleSheet("background: #6c757d; color: white; border: none; padding: 8px 18px; border-radius: 4px; font-weight: bold;");
    connect(exportBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onExportMarkdown);

    toolLayout->addWidget(m_freezeBtn);
    toolLayout->addWidget(m_autoScrollBtn);
    toolLayout->addWidget(m_packetCountLabel);
    toolLayout->addWidget(m_totalGlobalCountLabel);
    toolLayout->addStretch();
    toolLayout->addWidget(exportBtn);
    mainLayout->addWidget(toolBar);

    // 2. 荳?HSplitter (蟾ｦ萓ｧ隸ｦ扈�ｿ｡諱ｯ | 蜿ｳ萓ｧ鬣ｼ蝗ｾ)
    QSplitter* mainHSplitter = new QSplitter(Qt::Horizontal, this);
    
    // --- 蟾ｦ萓ｧ讓｡蝮暦ｼ夂ｭ幃画�� + VSplitter(蛻苓｡ｨ/譬?Hex) ---
    QWidget* leftWidget = new QWidget(this);
    QVBoxLayout* leftLayout = new QVBoxLayout(leftWidget);
    leftLayout->setContentsMargins(0, 0, 0, 0);

    // 遲幃牙ｷ･蜈ｷ譬�
    QWidget* filterBar = new QWidget(this);
    filterBar->setStyleSheet("background: #f8f9fa; border-bottom: 1px solid #dee2e6;");
    QHBoxLayout* filterLayout = new QHBoxLayout(filterBar);
    filterLayout->setContentsMargins(10, 5, 10, 5);
    filterLayout->addWidget(new QLabel("�🔍 遲幃?", filterBar));
    m_filterSource = new QLineEdit(filterBar); m_filterSource->setPlaceholderText("源蝕P..."); m_filterSource->setFixedWidth(120);
    m_filterDest = new QLineEdit(filterBar); m_filterDest->setPlaceholderText("目的ИP..."); m_filterDest->setFixedWidth(120);
    m_filterProtocol = new QLineEdit(filterBar); m_filterProtocol->setPlaceholderText("协议..."); m_filterProtocol->setFixedWidth(120);
    filterLayout->addWidget(m_filterSource);
    filterLayout->addWidget(m_filterDest);
    filterLayout->addWidget(m_filterProtocol);
    filterLayout->addStretch();
    leftLayout->addWidget(filterBar);

    QSplitter* vSplitter = new QSplitter(Qt::Vertical, this);
    
    // 专家蛻苓｡ｨ
    m_packetTableView = new QTableView(this);
    m_packetTableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_packetTableView->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_packetTableView->setAlternatingRowColors(true);
    m_packetTableView->installEventFilter(this);
    vSplitter->addWidget(m_packetTableView);

    // 协议螻らｺｧ譬?
    m_protocolTree = new QTreeWidget(this);
    m_protocolTree->setHeaderLabel("协议螻らｺｧ隸ｦ扈�ｧ｣譫�");
    m_protocolTree->setStyleSheet("QTreeWidget { background: white; font-family: 'Consolas'; }");
    m_protocolTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_protocolTree->setSelectionMode(QAbstractItemView::ExtendedSelection); // 蜷ｯ逕ｨ螟夐?
    m_protocolTree->installEventFilter(this); // 螳芽｣�ｿ�ｻ､蝎ｨ莉･謐戊執 Ctrl+C
    vSplitter->addWidget(m_protocolTree);

    // HEX 隗�崟
    m_hexView = new QTextEdit(this);
    m_hexView->setReadOnly(true);
    m_hexView->setFont(QFont("Consolas", 10));
    m_hexView->setPlaceholderText("蜴溷ｧ句ｭ苓鰍隗�崟 (HEX)");
    vSplitter->addWidget(m_hexView);

    vSplitter->setStretchFactor(0, 3);
    vSplitter->setStretchFactor(1, 4);
    vSplitter->setStretchFactor(2, 2);
    leftLayout->addWidget(vSplitter);
    mainHSplitter->addWidget(leftWidget);

    // --- 蜿ｳ萓ｧ讓｡蝮暦ｼ壼ｮ樊慮鬣ｼ蝗?---
    QWidget* rightWidget = new QWidget(this);
    rightWidget->setMinimumWidth(240);
    QVBoxLayout* rightLayout = new QVBoxLayout(rightWidget);
    m_protocolPieWidget = new ProtocolPieWidget(rightWidget);
    rightLayout->addWidget(new QLabel("螳樊慮协议蛻�ｸ�", rightWidget), 0, Qt::AlignCenter);
    rightLayout->addWidget(m_protocolPieWidget, 1);
    mainHSplitter->addWidget(rightWidget);

    mainHSplitter->setStretchFactor(0, 4);
    mainHSplitter->setStretchFactor(1, 1);
    mainLayout->addWidget(mainHSplitter);

    // --- 菫｡蜿ｷ霑樊磁譬ｸ蠢��?---
    // 1. 遲幃芽＃蜉?
    auto onFilterChanged = [this]() {
        if (m_expertModel) {
            m_expertModel->setFilter(m_filterSource->text(), m_filterDest->text(), m_filterProtocol->text());
            m_packetTableView->viewport()->update();
            
            // 螳樊慮更新鬣ｼ蝗ｾ扈溯ｮ｡ (謇隗∝叉謇蠕?
            QMap<QString, double> stats;
            int rowCount = m_expertModel->rowCount();
            // 驥��ｷ譛霑?5000 譚｡�悟�鬘ｾ諤ｧ閭ｽ荳主㊥遑ｮ蠎ｦ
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

    // 2. 专家陦ｨ轤ｹ蜃?-> 隸ｦ諠�ｱ慕､ｺ (譬ｸ蠢�△螟�)
    if (m_packetTableView->selectionModel()) {
        connect(m_packetTableView->selectionModel(), &QItemSelectionModel::currentRowChanged,
                this, [this](const QModelIndex& current, const QModelIndex&) {
            if (current.isValid() && m_expertModel) {
                // 譫∬�蜉�蝗ｺ�夂峩謗･莉手｡ｨ譬ｼ逧�ｬｬ荳蛻苓ｯｻ蜿匁仞遉ｺ逧� FrameNumber 譁�悽
                bool ok;
                uint64_t frameId = m_expertModel->data(m_expertModel->index(current.row(), 0)).toULongLong(&ok);
                if (!ok || frameId == 0) return;

                s_lastSelectedFrameForInfo = frameId;
                
                // 1. 蜷梧ｭ･貂�炊譌ｧ隗��?
                m_protocolTree->clear();
                m_hexView->clear();
                
                // 2. 隸ｦ諠�ｯｷ豎るｻ霎�
                if (m_tsharkDetailCache.contains(frameId)) {
                    m_protocolTree->setHeaderLabel(QString(" 协议螻らｺｧ隗｣譫� (Frame %1): 譚･閾ｪ譛ｬ蝨ｰ螳樊慮蠑墓梼").arg(frameId));
                    QJsonDocument doc(m_tsharkDetailCache.value(frameId));
                    renderDetailTree(frameId, doc.toJson(QJsonDocument::Indented));
                } else {
                    m_protocolTree->setHeaderLabel(QString(" 协议螻らｺｧ隗｣譫� (Frame %1): 正在蜷大錘遶ｯ隸ｷ豎りｯｦ諠?..").arg(frameId));
                    m_hexView->setPlaceholderText("Loading packet data from backend...");
                    m_lastRequestedDetailFrame = frameId; // [FIX] 蠢�｡ｻ更新譛蜷手ｯｷ豎ら噪 ID�悟凄蛻吝桃蠎比ｼ夊｢ｫ蠢ｽ逡?
                    if (m_probeClient && m_probeClient->isConnected()) {
                        m_probeClient->requestPacketDetail(frameId);

                        // 螯よ棡謗｢髓郁ｿ溯ｿ滉ｸ崎ｿ泌屓�檎ｻ吝�譏守｡ｮ謠千､ｺ�碁∩蜈?UI 荳逶ｴ蛛懃蕗蝨ｨ窶懆ｯｷ豎ゆｸｭ窶?
                        QTimer::singleShot(1500, this, [this, frameId]() {
                            if (!m_protocolTree) return;
                            if (m_lastRequestedDetailFrame != frameId) return;
                            if (m_tsharkDetailCache.contains(frameId)) return;
                            m_protocolTree->setHeaderLabel(QString(" 协议螻らｺｧ隗｣譫� (Frame %1): ⚠️��� 謗｢髓域悴霑泌屓隸ｦ諠?(譽譟･鄂大�?譚�剞/謚灘桁逵溷?").arg(frameId));
                        });
                    } else {
                        m_protocolTree->setHeaderLabel(QString(" 协议层级解析 (Frame %1): ❌ 探针未连接").arg(frameId));
                    }
                }
            }
        });
    }

    // 协议譬大､榊宛蜉溯�?
    auto treeItemDepth = [](QTreeWidgetItem* item) -> int {
        int d = 0; while (item && item->parent()) { ++d; item = item->parent(); } return d;
    };
    auto itemTextLine = [&](QTreeWidgetItem* item) -> QString {
        return QString(treeItemDepth(item) * 2, ' ') + item->text(0);
    };
    auto copySelected = [this, itemTextLine]() {
        if (!m_protocolTree) return;
        QStringList lines;
        // 闔ｷ蜿匁園譛蛾我ｸｭ逧�擅逶?
        QList<QTreeWidgetItem*> selected = m_protocolTree->selectedItems();
        if (selected.isEmpty()) return;

        // 謖臥�譬台ｸｭ逧�ｧ�ｧ蛾｡ｺ蠎乗賜蠎擾ｼ亥庄騾会ｼ御ｽ�ｯｹ螟榊宛騾ｻ霎第峩蜿句･ｽ��
        // 霑咎㈹邂蜊募､�炊�夂峩謗･謖蛾我ｸｭ蛻苓｡ｨ逕滓�
        for (auto* it : selected) {
            if (it) lines << itemTextLine(it);
        }
        QGuiApplication::clipboard()->setText(lines.join("\n"));
    };

    auto copyAll = [this, itemTextLine]() {
        if (!m_protocolTree) return;
        QStringList lines;
        
        // 騾貞ｽ貞�謨ｰ驕榊紙謨ｴ譽ｵ譬?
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
    if (!m_analyzer || !m_complianceScorer || !m_transportScorer || !m_codecScorer || !m_complianceTable) return;
    
    QVector<SignalingRecord> signalingRecords = m_analyzer->getSignalingRecords();
    SDPInfo sdpInfo = m_lastSdpInfo; 
    if (sdpInfo.mediaStreams.isEmpty()) sdpInfo = m_analyzer->getSDPInfo();
    
    QVector<Anomaly> anomalies = m_analyzer->getAnomalies();
    ComplianceScore compliance = m_complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies);
    TransportHealthScore transport = m_transportScorer->calculateScore(m_qosSamples);
    CodecScore codec = m_codecScorer->calculateScore(m_gopHistory, m_analyzer->getGopMetrics(), sdpInfo);
    
    // --- 1. 蜈ｨ螻隸��荳朱�濶?---
    double overallScore = (compliance.overallScore + transport.overallScore + codec.overallScore) / 3.0;
    m_overallScoreLabel->setText(QString::number(overallScore, 'f', 1));
    
    QString color = "#D13438"; QString category = "髴謾ｹ霑� (Critical)";
    if (overallScore >= 90) { color = "#107C10"; category = "莨倡ｧ (Excellent)"; }
    else if (overallScore >= 75) { color = "#D97706"; category = "濶ｯ螂ｽ (Good)"; }
    else if (overallScore >= 60) { color = "#0078D4"; category = "蜿頑�ｼ (Fair)"; }
    
    m_overallScoreLabel->setStyleSheet(QString("font-size: 64px; font-weight: 900; color: %1;").arg(color));
    m_scoreCategoryLabel->setText(category);
    m_scoreCategoryLabel->setStyleSheet(QString("font-size: 16px; font-weight: bold; color: %1; padding: 5px; background: rgba(0,0,0,0.05); border-radius: 4px;").arg(color));

    if (m_transportScoreLabel) m_transportScoreLabel->setText(QString("%1 / 100").arg(transport.overallScore, 0, 'f', 1));
    if (m_codecScoreLabel) m_codecScoreLabel->setText(QString("%1 / 100").arg(codec.overallScore, 0, 'f', 1));
    if (m_complianceScoreLabel) m_complianceScoreLabel->setText(QString("%1 / 100").arg(compliance.overallScore, 0, 'f', 1));

    // --- 2. 譬ｸ蠢��ｸ譟･遏ｩ髦ｵ謨ｰ謐ｮ蝪ｫ蜈� ---
    if (m_complianceTable) {
        m_complianceTable->setRowCount(0);
        m_complianceTable->setUpdatesEnabled(false);
        
        auto addCheckRow = [&](const QString& dim, const QString& item, const QString& rfc, const QString& evidence, double score, bool failed) {
            int row = m_complianceTable->rowCount();
            m_complianceTable->insertRow(row);
            
            auto* statusItem = new QTableWidgetItem(failed ? "❌" : "✅");
            statusItem->setTextAlignment(Qt::AlignCenter);
            statusItem->setForeground(failed ? QColor("#D13438") : QColor("#107C10"));
            
            QColor bgColor = (dim == "信令") ? QColor("#F0F7FF") : (dim == "传输") ? QColor("#F0FFF4") : QColor("#F9F0FF");
            
            m_complianceTable->setItem(row, 0, statusItem);
            m_complianceTable->setItem(row, 1, new QTableWidgetItem(dim));
            m_complianceTable->setItem(row, 2, new QTableWidgetItem(item));
            m_complianceTable->setItem(row, 3, new QTableWidgetItem(rfc));
            m_complianceTable->setItem(row, 4, new QTableWidgetItem(evidence));
            
            auto* scoreItem = new QTableWidgetItem(QString::number(score, 'f', 1));
            scoreItem->setTextAlignment(Qt::AlignCenter);
            m_complianceTable->setItem(row, 5, scoreItem);
            
            for (int c = 0; c < 6; ++c) {
                if (auto* it = m_complianceTable->item(row, c)) it->setBackground(bgColor);
            }
        };

        // --- 分组注入指标 (全量清单实现) ---
        // A. 信令层 (Signaling)
        addCheckRow("信令", "DESCRIBE 交互", "RFC 2326 10.2",
                   sdpInfo.mediaStreams.isEmpty() ? "未发现 DESCRIBE/SDP" : QString("SDP 已就绪 (RTT: %1ms)").arg(QString::number(transport.rttMs, 'f', 0)),
                   compliance.sdpStandard, sdpInfo.mediaStreams.isEmpty());
        
        addCheckRow("信令", "SETUP 协商", "RFC 2326 10.4",
                   compliance.deductionDetails.contains("缺少SETUP方法") ? "未检测到 SETUP" : "传输协商已发生",
                   compliance.rfcCompliance, compliance.deductionDetails.contains("缺少SETUP方法"));

        addCheckRow("信令", "PLAY 播放指令", "RFC 2326 10.5",
                   compliance.deductionDetails.contains("缺少PLAY方法") ? "未检测到 PLAY" : "PLAY 已检测",
                   compliance.rfcCompliance, compliance.deductionDetails.contains("缺少PLAY方法"));

        addCheckRow("信令", "TEARDOWN 资源释放", "RFC 2326 10.7",
                   compliance.deductionDetails.contains("缺少TEARDOWN方法") ? "未检测到 TEARDOWN" : "TEARDOWN 已检测",
                   compliance.rfcCompliance, compliance.deductionDetails.contains("缺少TEARDOWN方法"));

        addCheckRow("信令", "Keep-Alive 稳定性", "RFC 2326 Appendix",
                   "保活检测中", 100.0, false);

        // B. SDP & 码流层
        addCheckRow("码流", "SPS/PPS 参数集", "RFC 6184",
                   (codec.transmissionMode == ParameterSetMode::Unknown) ? "未检测到参数集" : "参数集已检测",
                   codec.naluCompliance, (codec.transmissionMode == ParameterSetMode::Unknown));

        QString gopEvid = "等待 GOP 数据...";
        if (m_analyzer) {
            gopEvid = QString("GOP: %1 帧 | 稳定性: %2%").arg(QString::number(m_analyzer->getGopMetrics().lastGopFrameCount)).arg(QString::number(codec.gopStability, 'f', 1));
        }
        addCheckRow("码流", "GOP 稳定性", "Standard", gopEvid, codec.gopStability, codec.gopStability < 80.0);

        addCheckRow("码流", "码率波动", "Metadata",
                   QString("码率: %1 kbps").arg(QString::number(transport.bitrateKbps, 'f', 0)), 100.0, false);

        // C. 传输层
        addCheckRow("传输", "丢包率 (Loss Rate)", "RFC 3550",
                   QString("丢包: %1% | 丢失: %2").arg(QString::number(transport.packetLossRate, 'f', 2)).arg(QString::number(transport.lostPackets)),
                   transport.overallScore, transport.packetLossRate > 1.0);

        addCheckRow("传输", "抖动 (Jitter)", "RFC 3550", 
                   QString("Avg: %1ms | RTT: %2ms").arg(QString::number(transport.jitterMs, 'f', 1)).arg(QString::number(transport.rttMs, 'f', 0)), 
                   transport.overallScore, transport.jitterMs > 150.0);

        addCheckRow("传输", "MTU 分片检测", "Ethernet",
                   "MTU 正常 (<=1500)", 100.0, false);

        m_complianceTable->setUpdatesEnabled(true);
    }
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
        m_deductionList->addItem("✅譛ｪ蜿醍鴫协议霑晁ｧ�｡ｹ");
        return;
    }

    // Sort to keep UI stable
    QStringList allKeys = m_historicalDeductionKeys.values();
    allKeys.sort();

    for (const QString& key : allKeys) {
        QString text = QString("窶?%1: %2").arg(key, m_historicalDeductionDetails[key]);
        bool isActive = activeDeductions.contains(key);
        
        QListWidgetItem* item = new QListWidgetItem(text, m_deductionList);
        if (isActive) {
            item->setForeground(QColor("#D13438")); // Active: Red
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        } else {
            item->setForeground(QColor("#8E8E93")); // Historical: Grey
            item->setText(text + " (蟾ｲ菫ｮ螟?荳榊�蜃ｺ邇ｰ)");
        }
        m_deductionList->addItem(item);
    }
}

void RTSPAnalysisPage::setupDeductionContextMenu()
{
    if (!m_deductionList) return;
    QMenu menu(this);
    QAction* copyAllAct = menu.addAction("�📋 螟榊宛蜈ｨ驛ｨ蟒ｺ隶ｮ");
    connect(copyAllAct, &QAction::triggered, this, &RTSPAnalysisPage::copyDeductionsToClipboard);
    
    QAction* exportAct = menu.addAction("�📄 导出 Markdown 謚･蜻�");
    connect(exportAct, &QAction::triggered, this, &RTSPAnalysisPage::exportDashboardMarkdown);
    
    menu.exec(QCursor::pos());
}

void RTSPAnalysisPage::copyDeductionsToClipboard()
{
    if (m_historicalDeductionKeys.isEmpty()) {
        QGuiApplication::clipboard()->setText("✅譛ｪ蜿醍鴫协议霑晁ｧ�｡ｹ");
        return;
    }

    QString text = "--- RTSP 专家诊断蟒ｺ隶ｮ ---\n";
    QStringList allKeys = m_historicalDeductionKeys.values();
    allKeys.sort();
    for (const QString& key : allKeys) {
        text += QString("窶?%1: %2\n").arg(key, m_historicalDeductionDetails[key]);
    }
    QGuiApplication::clipboard()->setText(text);
    ModernMessageDialog::showInfo(this, "复制成功", "已将所有诊断建议复制到剪贴板");
}

void RTSPAnalysisPage::exportDashboardMarkdown()
{
    QString fileName = QFileDialog::getSaveFileName(this, "导出隸�ｼｰ謚･蜻�", 
        QString("rtsp_assessment_%1.md").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "Markdown Files (*.md)");
    
    if (fileName.isEmpty()) return;

    QString md;
    md += "# RTSP 协议蜈ｨ驥丞粋隗�ｧ隸�ｼｰ謚･蜻浬n\n";
    md += QString("- **蛻�梵譌ｶ髣ｴ**: %1\n").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
    md += QString("- **蛻�梵隶ｾ螟�/URL**: %1\n").arg(m_urlInput ? m_urlInput->text() : "Unknown");
    md += QString("- **謚･蜻顔ｻ楢ｮｺ**: ### **%1 / 100** (%2)\n\n").arg(m_overallScoreLabel->text(), m_scoreCategoryLabel->text());

    md += "## 1. 扈ｼ蜷郁ｯ頑妙隗�崟\n";
    md += "| 扈ｴ蠎ｦ | 得分� | 譬ｸ蠢�欠譬�憾諤?|\n";
    md += "| :--- | :--- | :--- |\n";
    md += QString("| 莨�霎灘▼蠎ｷ蠎?| %1 | %2 |\n").arg("35%", m_transportScoreLabel ? m_transportScoreLabel->text() : "--");
    md += QString("| 码流∝粋隗�?| %1 | %2 |\n").arg("35%", m_codecScoreLabel ? m_codecScoreLabel->text() : "--");
    md += QString("| 协议譬�㊥蠎?| %1 | %2 |\n").arg("30%", m_complianceScoreLabel ? m_complianceScoreLabel->text() : "--");
    md += "\n";

    md += "## 2. 协议蜷郁ｧ�ｧ譬ｸ譟･貂��?(Compliance Checklist)\n";
    md += "> 譛ｬ遶�闃よ�ｹ謐?RFC 2326 (RTSP) 荳?RFC 3550 (RTP/RTCP) 譬�㊥霑幄｡碁宣｡ｹ豈泌ｯｹ縲�n\n";
    md += "| 迥ｶ諤?| 譽譟･鬘ｹ | 螳俶婿隗�激譬�㊥ (Reference) | 诊断隸ｦ諠�ｸ主ｾ怜�?|\n";
    md += "| :--- | :--- | :--- | :--- |\n";

    // 螳壻ｹ画�ｸ蠢��ｸ譟･蠎?
    struct CheckItem {
        QString item;
        QString rfc;
        QString deductionKey; // 螯よ棡隸?Key 蜃ｺ邇ｰ蝨ｨ蜴�彰隶ｰ蠖穂ｸｭ�悟�隗�ｸｺ Failed
    };

    QList<CheckItem> checkList = {
        {"OPTIONS 方法支持", "RFC 2326 Section 10.1", "缺少OPTIONS方法"},
        {"DESCRIBE 交互", "RFC 2326 Section 10.2", "缺少DESCRIBE方法"},
        {"SETUP 媒体协商", "RFC 2326 Section 10.4", "缺少SETUP方法"},
        {"PLAY 播放指令", "RFC 2326 Section 10.5", "缺少PLAY方法"},
        {"TEARDOWN 资源释放", "RFC 2326 Section 10.7", "缺少TEARDOWN方法"},
        {"SPS/PPS 参数集", "RFC 6184 / H.264", "缺失SPS/PPS关键参数"},
        {"RTP 序列号连续性", "RFC 3550 Section 5.1", "检测到RTP序列号跳变"},
        {"RTCP 复合包反馈", "RFC 3550 Section 6.1", "缺失RTCP反馈机制"},
        {"GOP 稳定性", "Video Streaming Standard", "GOP不稳定性指数过高"}
    };

    for (const auto& ci : checkList) {
        bool failed = false;
        QString detail = "✅ 符合规范 (+10 基准)";
        
        // 譽譟･譏ｯ蜷ｦ蝨ｨ謇｣蛻�ｮｰ蠖穂ｸ?
        for (const QString& key : m_historicalDeductionKeys) {
            if (key.contains(ci.item) || (ci.deductionKey != "" && key.contains(ci.deductionKey))) {
                failed = true;
                detail = QString("❌ **不合规**: %1").arg(m_historicalDeductionDetails[key]);
                break;
            }
        }

        md += QString("| %1 | **%2** | %3 | %4 |\n")
            .arg(failed ? "❌" : "✅")
            .arg(ci.item)
            .arg(ci.rfc)
            .arg(detail);
    }
    md += "\n";

    md += "## 3. 详细扣分项与专家建议\n";
    if (m_historicalDeductionKeys.isEmpty()) {
        md += "> ✨ **完美契合**: 当前流未检测到任何偏离标准的行为。\n";
    } else {
        for (const QString& key : m_historicalDeductionKeys) {
            md += QString("#### 🚩 %1\n- **详情**: %2\n").arg(key, m_historicalDeductionDetails[key]);
            
            // [NEW] 证据提取：尝试从影子日志中寻找证据
            if (!m_signalingShadowLog.isEmpty()) {
                QStringList lines = m_signalingShadowLog.split("\n");
                QString evidence;
                int count = 0;
                for (const QString& line : lines) {
                    if (key.contains("PLAY") && line.contains("PLAY")) evidence += "  > " + line + "\n";
                    else if (key.contains("SETUP") && line.contains("SETUP")) evidence += "  > " + line + "\n";
                    else if (key.contains("DESCRIBE") && line.contains("DESCRIBE")) evidence += "  > " + line + "\n";
                    if (++count > 50) break; // 莉�頗邏｢蜑� 50 陦?
                }
                if (!evidence.isEmpty()) {
                    md += "- **蠖ｱ蟄先律蠢苓ｯ∵紺蝗樊ｺｯ**:\n" + evidence;
                }
            }

            // 髓亥ｯｹ迚ｹ螳壽殴蛻�｡ｹ扈吝�专家郤ｧ蟒ｺ隶ｮ
            if (key.contains("PLAY")) md += "- **专家蟒ｺ隶ｮ**: 譽譟･譛榊苅遶ｯ迥ｶ諤∵惻�訓LAY 譏ｯ豼豢ｻ蟐剃ｽ謎ｼ�霎鍋噪豕募ｮ壼�蜿｣�檎ｼｺ螟ｱ蜿ｯ閭ｽ蟇ｼ閾ｴ驛ｨ蛻�ｮ｢謌ｷ遶ｯ譌�豕墓ｭ｣蟶ｸ蜿匁ｵ√�n";
            if (key.contains("SPS/PPS")) md += "- **专家蟒ｺ隶ｮ**: 遑ｮ菫� SDP 荳ｭ蛹��?sprop-parameter-sets 謌門惠码流�ｦ門ｸｧ蜑肴薯蜈･参数髮�ｼ悟凄蛻咏｡ｬ莉ｶ隗｣遐∝勣蜿ｯ閭ｽ譌�豕募�蟋句喧縲�n";
            if (key.contains("抖动") || key.contains("Jitter")) md += "- **专家蟒ｺ隶ｮ**: 蠖灘燕抖动蟾ｲ雜�ｿ?300ms�悟ｻｺ隶ｮ譽譟･鄂醍ｻ應ｼ�霎楢ｷｯ蠕�ｼ梧�蠅槫刈螳｢謌ｷ遶ｯ De-jitter Buffer 螟ｧ蟆上�n";
            md += "\n";
        }
    }

    // [NEW] 4. 豺ｱ蠎ｦ謖匁侍謨ｰ謐ｮ髯�ｻｶ (Deep Metadata Appendix)
    md += "## 4. 豺ｱ蠎ｦ诊断謨ｰ謐ｮ髯�ｻｶ (Deep Diagnostic Metadata)\n";
    
    // A. 码流∝ｱよ焚謐?
    md += "### 4.1 隗�｢醍ｼ也�∝ｱ?(Video Bitstream)\n";
    if (m_analyzer) {
        auto metrics = m_analyzer->getGopMetrics();
        md += QString("- **GOP 扈溯ｮ｡**: 长度 %1 蟶?| 謖∫ｻｭ譌ｶ髣ｴ %2ms | 遞ｳ螳壽ｧ謖��?%3%\n")
            .arg(metrics.gopFrameCount).arg(metrics.gopDurationMs).arg(metrics.gopStability, 0, 'f', 1);
    }
    SDPInfo finalSdp = m_lastSdpInfo;
    for (const auto& stream : finalSdp.mediaStreams) {
        if (stream.mediaType == "video") {
            md += QString("- **郛也���鄂ｮ**: %1 | Profile: %2 | Level: %3\n")
                .arg(stream.codec).arg(stream.profileLevelId).arg(stream.attributes.value("level", "N/A"));
            if (!stream.spropParameterSets.isEmpty()) {
                md += "- **参数髮�憾諤?*: ✅蟶ｦ螟� (SDP) 蟾ｲ謠蝉ｾ?sprop-parameter-sets\n";
            }
        }
    }

    // B. 莨�霎灘ｱよ焚謐?
    md += "\n### 4.2 鄂醍ｻ應ｼ�霎灘ｱ?(Network Transport)\n";
    if (!m_qosSamples.isEmpty()) {
        double maxJitter = 0;
        quint64 totalLost = 0;
        quint64 totalPkts = 0;
        for (const auto& s : m_qosSamples) {
            if (s.jitterMs > maxJitter) maxJitter = s.jitterMs;
            totalLost += s.lostPackets;
            totalPkts += s.totalPackets;
        }
        double lossPct = totalPkts > 0 ? (totalLost * 100.0 / totalPkts) : 0.0;
        md += QString("- **鄂醍ｻ懈竃蜉ｨ**: 蟷ｳ蝮� %1ms | 蟲ｰ蛟?%2ms\n").arg(m_jitterValLabel ? m_jitterValLabel->text() : "N/A").arg(maxJitter, 0, 'f', 1);
        md += QString("- **蛹�ｿ樒ｻｭ諤?*: 荵ｱ蠎�/驥堺ｼ�譽豬区ｬ｡謨? %1 | 累计丢包�: %2%\n").arg(m_qosSamples.last().corruptPackets).arg(lossPct, 0, 'f', 2);
    }
    md += "\n";

    md += "---\n";
    md += "### �📊 髯�ｽ包ｼ啌TSP 隸��菴鍋ｳｻ荳取揀驥崎ｯｴ譏?(Assessment Methodology)\n";
    md += "1. **莨�霎灘▼蠎ｷ蠎?(35%)**: 蝓ｺ莠主ｺ皮畑螻ゆｸ｢蛹�紫縲∵竃蜉ｨ縲∝ｹｳ貊大ｺｦ隶｡邂励ゆｸ｢蛹�紫雜�ｿ� 3% 蟆�ｧｦ蜿台ｸ･驥肴殴蛻��n";
    md += "2. **码流∝粋隗�?(35%)**: 隸�ｼｰ GOP 遞ｳ螳壽ｧ縲！/P 帧豈比ｾ句所 SPS/PPS 莨�霎捺ｨ｡蠑上らｼｺ螟ｱ蜈ｳ髞ｮ参数髮�ｼ壼ｯｼ閾ｴ隗｣遐∝､ｱ雍･縲�n";
    md += "3. **协议譬�㊥蠎?(30%)**: 荳･譬ｼ蟇ｹ豈� RFC 2326/SDP/RTP 譬�㊥�梧｣豬句ｭ玲ｮｵ缺失謌門ｼょｸｸ蜩榊ｺ費ｼ檎｡ｮ菫晁ｷｨ蜴ょ膚謦ｭ謾ｾ蜈ｼ螳ｹ諤ｧ縲�n";
    md += "\n*謚･蜻顔�?RTSP Analyzer 閾ｪ蜉ｨ逕滓�縲りｯ��菴惹ｺ?60 蛻�壼ｸｸ鬚�､ｺ逹豬∝ｪ剃ｽ捺恪蜉｡蟄伜惠譫ｶ譫�ｺｧ郛ｺ髯ｷ縲?\n";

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
        painter.drawText(rect(), Qt::AlignCenter, "等待� GOP 謨ｰ謐ｮ體ｾ霍ｯ蜷梧ｭ･...");
        return;
    }

    painter.fillRect(rect(), QColor("#F5F5F7"));

    const double W = width();
    const double H = height();
    const int leftMargin = 100;    // 蠅槫刈譬�｢伜ｮｽ蠎ｦ莉･騾ょｺ疲枚蟄�
    
    // --- 荳･隹ｨ逧�焚蟄ｦ蟶�ｱ讓｡蝙� ---
    // 1. 下发ｱ� Ribbon 蜊�謐ｮ蠎暮Κ 30%�御ｽ�ｫ伜ｺｦ髯仙宛蝨?20-25px 荵矩龍
    int ribbonH = qBound(20, static_cast<int>(H * 0.25), 25);
    int ribbonY = H - ribbonH - 5; // 霍晉ｦｻ譛蠎暮Κ逡?5px

    // 2. 荳雁ｱ� Bar 蜊�謐ｮ鬘ｶ驛ｨ遨ｺ髣ｴ�悟ｹｶ逡吝� 8px 逧�黄逅�龍髫?
    int mainGap = 8;
    int mainBarY = 10;
    int mainBarH = ribbonY - mainBarY - mainGap;
    if (mainBarH < 20) mainBarH = 20; // 譫∝ｰ城ｫ伜ｺｦ菫晏ｺ�

    // --- 扈伜宛蟾ｦ萓ｧ陦梧��｢?(Legend) ---
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#EBEBED"));
    painter.drawRect(0, 0, leftMargin - 10, H);

    painter.setPen(QColor("#4B4B4B"));
    painter.setFont(QFont("Segoe UI", 9, QFont::Bold));
    painter.drawText(QRect(5, mainBarY, leftMargin-15, mainBarH), Qt::AlignRight | Qt::AlignVCenter, "GOP 密度");
    painter.drawText(QRect(5, ribbonY, leftMargin-15, ribbonH), Qt::AlignRight | Qt::AlignVCenter, "莨�霎楢ｯ頑妙");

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
                // --- A. GOP 霎ｹ逡悟ｼｺ蛹� (蜉�邊鈴ｫ倅ｺｮ髫皮ｦｻ) ---
                if (nalu.type == NALUType::IDR) {
                    // 扈伜宛荳荳?3px 螳ｽ逧�ｻ霎鷹囈遖ｻ蟶?
                    painter.fillRect(QRectF(drawX - 4, 0, 3, H), QColor("#D2D2D7"));
                    painter.setPen(QColor("#FFFFFF"));
                    painter.drawLine(QPointF(drawX - 1, 0), QPointF(drawX - 1, H));
                }

                // --- B. 扈伜宛主柱体?(Apple 邇ｻ迺�ｴｨ諢�) ---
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

                // --- C. 扈伜宛诊断 Ribbon (胶囊化譬�ｭ? ---
                QRectF ribbonRect(drawX, ribbonY, drawW - 1.0, ribbonH);
                painter.fillRect(ribbonRect, QColor("#F2F2F7")); // 豬��濶ｲ蠎�

                if (page && page->packetManager()) {
                    // --- Shadow Signal Upgrade: 多色诊断 Ribbon ---
                    // 蝓ｺ莠� PacketSummary::Health 蟄玲ｮｵ�唏EALTHY / DAMAGED / CRITICAL
                    // 荳榊�譏ｾ遉ｺ "SHADOW" 譬�ｭｾ�梧隼逕ｨ鬚懆牡莨�霎ｾ诊断扈楢ｮ?

                    // 灵敏度譽豬?(保留譁ｭ豬∬ｶ�慮譽豬?
                    const qint64 now = QDateTime::currentMSecsSinceEpoch();
                    const bool backendConnected = page->m_probeClient && page->m_probeClient->isConnected();
                    const bool dataTimeout = page->m_useBackendTruth && backendConnected
                        && (page->m_lastBackendDataTime > 0)
                        && ((now - page->m_lastBackendDataTime) > 3000);

                    // 莨伜�菴ｿ逕ｨ Shadow Signal 逧?Health 迥ｶ諤?
                    auto frameHealth = page->packetManager()->getFrameHealthStatus(nalu.videoFrameNo);
                    uint16_t frameLoss = page->packetManager()->getFrameLossCount(nalu.videoFrameNo);

                    // 诊断日志暦ｼ壽ｯ� 50 帧隶ｰ蠖穂ｸ谺?
                    static int s_gopBarDiagCount = 0;
                    if (++s_gopBarDiagCount % 50 == 1) {
                        qDebug() << "[GopBar] frameNo=" << nalu.videoFrameNo
                                 << "type=" << nalu.typeName << "key=" << nalu.isKeyFrame
                                 << "health=" << frameHealth << "loss=" << frameLoss;
                    }

                    // 蜈ｼ螳ｹ�壼ｦよ�?Probe 謨ｰ謐ｮ蟄伜惠荳疲峩譁ｰ�御ｹ滓｣譟?legacy health map
                    QVector<int> legacyHealth = page->packetManager()->getFrameHealthMap(nalu.videoFrameNo);
                    int probeLoss = 0;
                    int probeDisorder = 0;
                    for (int s : legacyHealth) {
                        if (s == 1) probeLoss++;
                        else if (s == 2) probeDisorder++;
                    }
                    // Probe 謨ｰ謐ｮ蜿ｯ莉･蜊�ｺｧ诊断郤ｧ蛻ｫ
                    if (probeLoss > 0 && frameHealth == PacketSummary::HEALTHY) {
                        frameHealth = (nalu.type == NALUType::IDR) ? PacketSummary::CRITICAL : PacketSummary::DAMAGED;
                    }
                    if (probeLoss > 0) frameLoss = qMax(frameLoss, static_cast<uint16_t>(probeLoss));

                    if (frameHealth == PacketSummary::CRITICAL || dataTimeout) {
                        // 螟ｧ郤｢濶?(#DC3545): 蜿玲此 IDR / 譁ｭ豬� -> 蠢�┯闃ｱ螻�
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
                        // 讖咎ｻ��?(#FD7E14): 蜿玲此 P 蟶?-> 鬩ｬ襍帛�?谿句ｽｱ隴ｦ蜻�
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
                        // 扈ｿ濶ｲ: 螳梧紛蟶?
                        // 豺ｱ扈ｿ濶?(#28A745) 逕ｨ莠� IDR, 豬�ｻｿ濶?(#94D3A2) 逕ｨ莠� P 蟶?
                        QColor greenColor = (nalu.type == NALUType::IDR) ? QColor("#28A745") : QColor("#94D3A2");
                        painter.fillRect(ribbonRect, greenColor);

                        if (drawW > 50) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter, "OK");
                        } else if (drawW > 25) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter, "OK");
                        }
                    }
                }

                // --- D. 帧邀ｻ蝙区��ｳ?---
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





void RTSPAnalysisPage::reconnectProbeSignals()
{
    if (!m_probeClient) return;
    disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, this, nullptr);
    connect(m_probeClient, &ProbeClient::packetSummaryReceived, this, [this](PacketSummary pkt){
        if (m_packetManager) m_packetManager->addPacket(pkt);
    });
}

void RTSPAnalysisPage::onProbeSummaryReceived(const ProbeSummary& summary)
{
    m_lastBackendDataTime = QDateTime::currentMSecsSinceEpoch();
    m_useBackendTruth = true;
    if (m_ppsValLabel) m_ppsValLabel->setText(QString::number(summary.pps, 'f', 1));
}

void RTSPAnalysisPage::onAutoReconnectTick()
{
    if (m_probeClient && !m_probeClient->isConnected()) {
        m_probeClient->connectToProbe("127.0.0.1", 9999);
    }
}

void RTSPAnalysisPage::renderDetailTree(uint64_t frameId, const QString& json)
{
    if (!m_protocolTree) return;
    m_protocolTree->clear();
    auto* item = new QTreeWidgetItem(m_protocolTree);
    item->setText(0, QString("Frame %1 Details (JSON)").arg(frameId));
    item->setToolTip(0, json);
}

} // namespace nccs


