#include "RTSPAnalysisPage.h"

#include <QFile>
#include <QMenu>
#include <QUrl>

#include "ModernMessageDialog.h"
#include "infrastructure/EnvironmentChecker.h"
#include "ui/qt/PacketDetailPresenter.h"

namespace nccs {

void RTSPAnalysisPage::onPlayClicked()
{
    if (!m_urlInput || !m_analyzer || !m_videoWidget) {
        ModernMessageDialog::showError(this, "Initialization Error", "The analysis page is not fully initialized.");
        return;
    }

    const QString url = m_urlInput->text().trimmed();
    if (url.isEmpty()) {
        ModernMessageDialog::showWarning(this, "Invalid URL", "Please enter a valid RTSP URL.");
        return;
    }

    if (m_probeLinkageToggle && !m_probeLinkageToggle->isChecked()) {
        m_probeLinkageToggle->setChecked(true);
    }
    m_shouldBeConnected = !m_probeLinkageToggle || m_probeLinkageToggle->isChecked();

    const QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : QString("AUTO");
    proceedWithPlay(url, iface);
}

void RTSPAnalysisPage::proceedWithPlay(const QString& url, const QString& selectedIface)
{
    if (!m_analyzer || !m_videoWidget) {
        return;
    }

    if (m_signalingTable) {
        m_signalingTable->setRowCount(0);
    }
    if (m_sdpTranslationText) {
        m_sdpTranslationText->clear();
    }
    if (m_protocolTree) {
        m_protocolTree->clear();
    }
    if (m_hexView) {
        m_hexView->clear();
    }
    if (m_protocolPieWidget) {
        m_protocolPieWidget->clear();
    }

    m_signalingShadowLog.clear();
    m_anomalySnapshots.clear();
    m_uiFrameToBackendFrame.clear();
    m_useBackendTruth = false;
    m_lastBackendDataTime = 0;
    m_lastRealPacketTimestamp = 0.0;
    if (m_packetDetailPresenter) {
        m_packetDetailPresenter->clear();
    }
    m_lastSdpInfo = SDPInfo();
    m_qosSamples.clear();
    m_gopHistory.clear();
    m_naluPendingQueue.clear();
    m_historicalDeductionKeys.clear();
    m_historicalDeductionDetails.clear();

    if (m_packetManager) {
        m_packetManager->clear();
        m_packetManager->resetSequence(0);
        m_packetManager->setForceOverwriteSequence(false);
    }
    if (m_expertModel) {
        m_expertModel->setFilter(QString(), QString(), QString());
        m_expertModel->forceRefresh();
    }

    if (m_statusLabel) {
        m_statusLabel->setText("Connecting...");
        m_statusLabel->setToolTip(url);
    }

    reconnectProbeSignals();
    m_analyzer->startAnalysis(url);
    m_videoWidget->play(url);
    m_isAnalyzing = true;

    if (m_playButton) {
        m_playButton->setEnabled(true);
    }

    const auto envStatus = EnvironmentChecker::checkAll();
    const bool canUseLocalCapture = envStatus.isAdmin && envStatus.tsharkAvailable && envStatus.npcapAvailable;
    if (canUseLocalCapture && m_probeLogView) {
        m_probeLogView->append("[INFO] Local capture prerequisites are ready.");
    }

    connect(m_analyzer, &RTSPAnalyzerThread::rtpPortDiscovered, this, [this, url](int port) {
        if (port <= 0 || !m_tshark || m_tshark->isRunning()) {
            return;
        }
        const QString host = QUrl(url).host();
        const QString iface = m_tshark->detectInterfaceForHost(host);
        if (!iface.isEmpty()) {
            m_tshark->startLiveCapture(iface, QString(), QString(), port);
        }
    }, Qt::SingleShotConnection);

    if (m_probeClient && m_probeClient->isConnected() && m_probeLinkageToggle && m_probeLinkageToggle->isChecked()) {
        QString iface = selectedIface;
        if (iface == "AUTO") {
            iface.clear();
        }
        if (iface.isEmpty() && m_tshark) {
            const QString host = QUrl(url).host();
            m_tshark->cacheInterfaceList();
            iface = m_tshark->detectInterfaceForHost(host);
        }
        m_probeClient->sendSubscribeDiagnosis();
        m_probeClient->sendStartCapture(url, iface);
    }
}

void RTSPAnalysisPage::onPauseClicked()
{
    if (!m_isAnalyzing) {
        return;
    }

    if (m_analyzer) {
        m_analyzer->stopAnalysis();
    }
    if (m_videoWidget) {
        m_videoWidget->stop();
    }
    if (m_tshark && m_tshark->isRunning()) {
        m_tshark->stopCapture();
    }
    if (m_probeClient && m_probeClient->isConnected()) {
        m_probeClient->sendStopCapture();
    }
    if (m_statusLabel) {
        m_statusLabel->setText("Stopped");
    }
    m_isAnalyzing = false;
}

void RTSPAnalysisPage::setupDeductionContextMenu()
{
    if (!m_deductionList) {
        return;
    }
    QMenu menu(this);
    QAction* copyAllAction = menu.addAction("Copy All Recommendations");
    QAction* exportAction = menu.addAction("Export Assessment Report");
    connect(copyAllAction, &QAction::triggered, this, &RTSPAnalysisPage::copyDeductionsToClipboard);
    connect(exportAction, &QAction::triggered, this, &RTSPAnalysisPage::exportDashboardMarkdown);
    menu.exec(QCursor::pos());
}

void RTSPAnalysisPage::generateDemoData()
{
}

} // namespace nccs
