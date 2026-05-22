#include "RTSPAnalysisPage.h"
#include <QDebug>
#include <QGuiApplication>

namespace nccs {

void RTSPAnalysisPage::onToggleProbeLinkage(bool enabled)
{
    qDebug() << "[RTSPAnalysisPage] onToggleProbeLinkage:" << enabled;
    m_shouldBeConnected = enabled;

    if (!m_probeClient || !m_probeLinkageToggle) {
        return;
    }

    m_probeLinkageToggle->setText(enabled ? "Probe Linkage: ON" : "Probe Linkage: OFF");

    if (!enabled) {
        if (m_probeClient->isConnected()) {
            m_probeClient->sendStopCapture();
            m_probeClient->sendResetCapture();
        }
        resetProbeCaptureState();
        return;
    }

    if (!m_probeClient->isConnected() && !m_probeClient->isConnecting()) {
        m_probeClient->connectToProbe("127.0.0.1", 9999);
        return;
    }

    ensureProbeCaptureArmed("probe-linkage-toggle", true);
}

void RTSPAnalysisPage::onProbeLogMessage(const QString& msg, const QString& type)
{
    if (m_probeLogView) {
        m_probeLogView->append(QString("[%1] %2").arg(type, msg));
    }
}

void RTSPAnalysisPage::onRefreshEnvironment()
{
    updateEnvironmentStatus();
}

void RTSPAnalysisPage::onProbeCommandRequested()
{
    qDebug() << "[RTSPAnalysisPage] onProbeCommandRequested";
}

} // namespace nccs
