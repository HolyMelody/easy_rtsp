#include "RTSPAnalysisPage.h"

#include <QDebug>
#include <QIcon>
#include <QTimer>

#include "ui/qt/PacketDetailPresenter.h"

namespace nccs {

void RTSPAnalysisPage::startWithUrl(const QString& url)
{
    if (m_urlInput) {
        m_urlInput->setText(url);
    }
    onPlayClicked();
}

RTSPAnalysisPage::RTSPAnalysisPage(QWidget* parent)
    : QWidget(parent)
{
    m_analyzer = new RTSPAnalyzerThread(this);
    m_tshark = new TSharkProcess(this);
    m_probeClient = new ProbeClient(this);
    m_packetManager = new PacketIndexManager(1000000, this);
    m_expertModel = new ExpertTableModel(this);

    m_complianceScorer = new ComplianceScorer();
    m_transportScorer = new TransportHealthScorer();
    m_codecScorer = new CodecScorer();

    m_probeReconnectTimer = new QTimer(this);
    m_probeReconnectTimer->setInterval(3000);
    m_logFileTailer = new QTimer(this);
    m_refreshCountdownTimer = new QTimer(this);
    m_refreshCountdownTimer->setInterval(200);

    m_batchElapsedTimer.start();

    setupUi();
    applyModernStyle();

    m_packetDetailPresenter = new PacketDetailPresenter(this);
    if (m_packetDetailPresenter) {
        m_packetDetailPresenter->attachViews(m_protocolTree, m_hexView, m_probeLogView);
        m_packetDetailPresenter->setProbeClient(m_probeClient);
    }

    if (m_expertModel) {
        m_expertModel->setManager(m_packetManager);
    }
    if (m_packetTableView && m_expertModel) {
        m_packetTableView->setModel(m_expertModel);
        m_packetTableView->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_packetTableView->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_packetTableView->setAlternatingRowColors(true);
        m_packetTableView->setWordWrap(false);
        m_packetTableView->verticalHeader()->setVisible(false);
        m_packetTableView->horizontalHeader()->setStretchLastSection(true);
        m_packetTableView->setSortingEnabled(false);
    }

    if (m_probeLinkageToggle) {
        m_shouldBeConnected = m_probeLinkageToggle->isChecked();
        m_probeLinkageToggle->setText(m_shouldBeConnected ? "Probe Linkage: ON" : "Probe Linkage: OFF");
    }

    connect(m_refreshCountdownTimer, &QTimer::timeout, this, &RTSPAnalysisPage::updateRefreshCountdown);
    m_refreshCountdownTimer->start();

    if (m_analysisTabs) {
        if (m_analysisTabs->count() > 0) {
            m_analysisTabs->setTabIcon(0, QIcon(":/icons/dashboard.png"));
        }
        if (m_analysisTabs->count() > 1) {
            m_analysisTabs->setTabIcon(1, QIcon(":/icons/assessment.png"));
        }
    }

    qDebug() << "[RTSPAnalysisPage] Initialized with" << (m_analysisTabs ? m_analysisTabs->count() : 0) << "tabs";
    QTimer::singleShot(1000, this, [this]() {
        if (m_isShuttingDown) {
            return;
        }
        qDebug() << "[RTSPAnalysisPage] Deferred startup: wire signals";
        setupConnections();
    });
    QTimer::singleShot(1500, this, [this]() {
        if (m_isShuttingDown) {
            return;
        }
        qDebug() << "[RTSPAnalysisPage] Deferred startup: log tailer";
        initializeLogTailer();
    });
    QTimer::singleShot(2000, this, [this]() {
        if (m_isShuttingDown) {
            return;
        }
        qDebug() << "[RTSPAnalysisPage] Deferred startup: environment";
        updateEnvironmentStatus();
    });
    QTimer::singleShot(2500, this, [this]() {
        if (m_isShuttingDown) {
            return;
        }
        qDebug() << "[RTSPAnalysisPage] Deferred startup: probe signals";
        reconnectProbeSignals();
    });
    QTimer::singleShot(3000, this, [this]() {
        if (m_isShuttingDown) {
            return;
        }
        qDebug() << "[RTSPAnalysisPage] Deferred startup: persistent settings";
        loadPersistentSettings();
    });
    QTimer::singleShot(3500, this, [this]() {
        if (m_isShuttingDown) {
            return;
        }
        qDebug() << "[RTSPAnalysisPage] Deferred startup: probe connect";
        if (m_probeClient) {
            m_probeClient->connectToProbe("127.0.0.1", 9999);
        }
        qDebug() << "[RTSPAnalysisPage] Deferred startup scheduled work complete";
    });
}

RTSPAnalysisPage::~RTSPAnalysisPage()
{
    qDebug() << "[RTSPAnalysisPage] Destructor called, cleaning up threads...";
    beginShutdown();
    delete m_complianceScorer;
    m_complianceScorer = nullptr;
    delete m_transportScorer;
    m_transportScorer = nullptr;
    delete m_codecScorer;
    m_codecScorer = nullptr;
    m_packetDetailPresenter = nullptr;

    qDebug() << "[RTSPAnalysisPage] Destructor complete";
}

void RTSPAnalysisPage::beginShutdown()
{
    if (m_isShuttingDown) {
        return;
    }

    m_isShuttingDown = true;
    setProperty("closing", true);

    if (m_probeReconnectTimer) {
        m_probeReconnectTimer->stop();
    }
    if (m_logFileTailer) {
        m_logFileTailer->stop();
    }
    if (m_uiRefreshTimer) {
        m_uiRefreshTimer->stop();
    }
    if (m_refreshCountdownTimer) {
        m_refreshCountdownTimer->stop();
    }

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
    if (m_probeClient) {
        disconnect(m_probeClient, nullptr, this, nullptr);
    }
    if (m_tshark) {
        disconnect(m_tshark, nullptr, this, nullptr);
    }

    if (m_analyzer) {
        m_analyzer->stopAnalysis();
        if (!m_analyzer->wait(5000)) {
            qWarning() << "[RTSPAnalysisPage] Analyzer thread wait timeout during shutdown.";
        }
    }

    if (m_tshark) {
        m_tshark->stopCapture();
    }
    if (m_probeClient && m_probeClient->isConnected()) {
        m_probeClient->sendStopCapture();
    }
    if (m_probeClient) {
        m_probeClient->disconnectFromProbe();
    }
    if (m_videoWidget) {
        m_videoWidget->stop();
    }
}

} // namespace nccs
