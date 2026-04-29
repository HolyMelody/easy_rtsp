#include "StreamDiagnosticSession.h"

namespace nccs {

StreamDiagnosticSession::StreamDiagnosticSession(const QString& url, QObject* parent)
    : QObject(parent)
    , m_url(url)
{
}

QVector<SignalingRecord> StreamDiagnosticSession::getSignalingRecords() const {
    QMutexLocker locker(&m_dataMutex);
    return m_signalingRecords;
}

SDPInfo StreamDiagnosticSession::getSDPInfo() const {
    QMutexLocker locker(&m_dataMutex);
    return m_sdpInfo;
}

RTPStats StreamDiagnosticSession::getRTPStats() const {
    QMutexLocker locker(&m_dataMutex);
    return m_rtpStats;
}

QVector<NALUInfo> StreamDiagnosticSession::getNaluRecords() const {
    QMutexLocker locker(&m_dataMutex);
    return m_naluRecords;
}

GOPMetrics StreamDiagnosticSession::getGopMetrics() const {
    QMutexLocker locker(&m_dataMutex);
    return m_gopMetrics;
}

QVector<Anomaly> StreamDiagnosticSession::getAnomalies() const {
    QMutexLocker locker(&m_dataMutex);
    return m_anomalies;
}

void StreamDiagnosticSession::addSignalingRecord(const SignalingRecord& record) {
    {
        QMutexLocker locker(&m_dataMutex);
        m_signalingRecords.append(record);
        if (m_signalingRecords.size() > MAX_RECORDS) m_signalingRecords.removeFirst();
    }
    emit dataUpdated();
}

void StreamDiagnosticSession::setSDPInfo(const SDPInfo& sdpInfo) {
    {
        QMutexLocker locker(&m_dataMutex);
        m_sdpInfo = sdpInfo;
    }
    emit dataUpdated();
}

void StreamDiagnosticSession::updateRTPStats(const RTPStats& stats) {
    {
        QMutexLocker locker(&m_dataMutex);
        m_rtpStats = stats;
    }
    emit dataUpdated();
}

void StreamDiagnosticSession::addNaluRecord(const NALUInfo& nalu) {
    {
        QMutexLocker locker(&m_dataMutex);
        m_naluRecords.append(nalu);
        if (m_naluRecords.size() > MAX_RECORDS) m_naluRecords.removeFirst();
    }
    emit dataUpdated();
}

void StreamDiagnosticSession::updateGopMetrics(const GOPMetrics& metrics) {
    {
        QMutexLocker locker(&m_dataMutex);
        m_gopMetrics = metrics;
    }
    emit dataUpdated();
}

void StreamDiagnosticSession::addAnomaly(const Anomaly& anomaly) {
    {
        QMutexLocker locker(&m_dataMutex);
        m_anomalies.append(anomaly);
        if (m_anomalies.size() > MAX_RECORDS) m_anomalies.removeFirst();
    }
    emit dataUpdated();
}

} // namespace nccs
