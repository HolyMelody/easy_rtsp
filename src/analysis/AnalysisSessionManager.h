#pragma once

#include <QObject>
#include <QMutex>
#include "analysis/StreamDiagnosticSession.h"

namespace nccs {

class AnalysisSessionManager : public QObject
{
    Q_OBJECT

public:
    explicit AnalysisSessionManager(QObject* parent = nullptr);
    ~AnalysisSessionManager() override;

    // === 数据写入 (后端信号驱动) ===
    void appendSignalingRecord(const SignalingRecord& record);
    void updateSDPInfo(const SDPInfo& sdpInfo);
    void appendQoSSample(const RTPStats& stats);
    void appendNALURecord(const NALUInfo& info);
    void updateGopMetrics(const GOPMetrics& metrics);
    void appendAnomaly(const Anomaly& anomaly);
    void trackNewProtocol(const QString& protocol, uint32_t count = 1);
    void updateEnvironmentStatus(const EnvironmentStatus& status);
    void setSelectedInterface(const QString& interfaceName);

    // === 数据读取 ===
    const StreamDiagnosticSession& session() const { return m_session; }
    void reset();

signals:
    void sessionDataChanged();
    void signalingRecordAppended(const SignalingRecord& record);
    void sdpInfoUpdated(const SDPInfo& sdpInfo);
    void qosSampleAppended(const RTPStats& stats);
    void naluRecordAppended(const NALUInfo& info);
    void gopMetricsUpdated(const nccs::GOPMetrics& metrics);
    void protocolPoolUpdated(const QSet<QString>& allProtocols);
    void environmentStatusChanged(const nccs::EnvironmentStatus& status);
    void sessionReset();

private:
    StreamDiagnosticSession m_session;
    mutable QMutex m_mutex;
    static const int MAX_SIGNALING_RECORDS = 1000;
    static const int MAX_QOS_SAMPLES = 100;
};

} // namespace nccs
