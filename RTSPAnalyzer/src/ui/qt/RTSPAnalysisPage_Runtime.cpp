#include "RTSPAnalysisPage.h"

#include <QFile>
#include <QMenu>

#include "ModernMessageDialog.h"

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
    addRtspHistoryEntry(url);
    m_pendingAuthUrl.clear();
    m_lastAuthAttemptUrl.clear();
    m_lastAuthUsername.clear();
    m_authRetryInProgress = false;

    if (m_probeClient && m_shouldBeConnected && !m_probeClient->isConnected() && !m_probeClient->isConnecting()) {
        m_probeClient->connectToProbe("127.0.0.1", 9999);
    }
    proceedWithPlay(url, iface);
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
