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
        }
        return;
    }

    if (!m_probeClient->isConnected()) {
        m_probeClient->connectToProbe("127.0.0.1", 9999);
        return;
    }

    m_probeClient->sendSubscribeDiagnosis();
    if (m_isAnalyzing && m_urlInput && !m_urlInput->text().trimmed().isEmpty()) {
        const QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : QString("AUTO");
        if (iface == "AUTO" && m_statusLabel) {
            m_statusLabel->setText("Probe auto-detection is local-only; if capture looks wrong, select the correct interface manually.");
        }
        m_probeClient->sendStartCapture(m_urlInput->text().trimmed(), iface == "AUTO" ? QString() : iface);
    }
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
