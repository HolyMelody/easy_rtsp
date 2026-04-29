#include "AnalysisSessionManager.h"
#include <QDebug>

namespace nccs {

AnalysisSessionManager::AnalysisSessionManager(QObject* parent)
    : QObject(parent)
{
}

AnalysisSessionManager::~AnalysisSessionManager()
{
}

void AnalysisSessionManager::appendSignalingRecord(const SignalingRecord& record)
{
    QMutexLocker locker(&m_mutex);
    m_session.signalingRecords.append(record);
    if (m_session.signalingRecords.size() > MAX_SIGNALING_RECORDS) {
        m_session.signalingRecords.removeFirst();
    }
    emit signalingRecordAppended(record);
    emit sessionDataChanged();
}

void AnalysisSessionManager::updateSDPInfo(const SDPInfo& sdpInfo)
{
    QMutexLocker locker(&m_mutex);
    m_session.sdpInfo = sdpInfo;
    emit sdpInfoUpdated(sdpInfo);
    emit sessionDataChanged();
}

void AnalysisSessionManager::appendQoSSample(const RTPStats& stats)
{
    QMutexLocker locker(&m_mutex);
    m_session.qosSamples.append(stats);
    if (m_session.qosSamples.size() > MAX_QOS_SAMPLES) {
        m_session.qosSamples.removeFirst();
    }
    emit qosSampleAppended(stats);
    emit sessionDataChanged();
}

void AnalysisSessionManager::appendNALURecord(const NALUInfo& info)
{
    QMutexLocker locker(&m_mutex);
    m_session.naluRecords.append(info);
    // 可选：限制 NALU 记录数量
    if (m_session.naluRecords.size() > 5000) {
        m_session.naluRecords.removeFirst();
    }
    emit naluRecordAppended(info);
    emit sessionDataChanged();
}

void AnalysisSessionManager::updateGopMetrics(const GOPMetrics& metrics)
{
    QMutexLocker locker(&m_mutex);
    m_session.gopMetrics = metrics;
    emit gopMetricsUpdated(metrics);
    emit sessionDataChanged();
}

void AnalysisSessionManager::appendAnomaly(const Anomaly& anomaly)
{
    QMutexLocker locker(&m_mutex);
    m_session.anomalies.append(anomaly);
    emit sessionDataChanged();
}

void AnalysisSessionManager::trackNewProtocol(const QString& protocol, uint32_t count)
{
    QMutexLocker locker(&m_mutex);
    m_session.discoveredProtocols.insert(protocol);
    m_session.protocolPacketCounts[protocol] += count;
    emit protocolPoolUpdated(m_session.discoveredProtocols);
    emit sessionDataChanged();
}

void AnalysisSessionManager::updateEnvironmentStatus(const EnvironmentStatus& status)
{
    QMutexLocker locker(&m_mutex);
    m_session.envStatus = status;
    emit environmentStatusChanged(status);
}

void AnalysisSessionManager::setSelectedInterface(const QString& interfaceName)
{
    QMutexLocker locker(&m_mutex);
    m_session.selectedInterface = interfaceName;
    emit sessionDataChanged();
}

void AnalysisSessionManager::reset()
{
    QMutexLocker locker(&m_mutex);
    m_session.reset();
    emit sessionReset();
    emit sessionDataChanged();
}

} // namespace nccs
