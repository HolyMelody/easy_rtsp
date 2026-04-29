#pragma once

#include <QObject>
#include <QString>
#include <QVector>
#include <QMutex>
#include "analysis/RTSPDataModels.h"
#include "common/Types.h"

namespace nccs {

/**
 * @brief StreamDiagnosticSession holds all diagnostic data for a single RTSP stream.
 * Acts as a container for cross-component data unification.
 */
class StreamDiagnosticSession : public QObject {
    Q_OBJECT

public:
    explicit StreamDiagnosticSession(const QString& url, QObject* parent = nullptr);
    virtual ~StreamDiagnosticSession() = default;

    QString getUrl() const { return m_url; }

    // Data Accessors
    QVector<SignalingRecord> getSignalingRecords() const;
    SDPInfo getSDPInfo() const;
    RTPStats getRTPStats() const;
    QVector<NALUInfo> getNaluRecords() const;
    GOPMetrics getGopMetrics() const;
    QVector<Anomaly> getAnomalies() const;

    // Data Updaters (Internal use or from providers)
    void addSignalingRecord(const SignalingRecord& record);
    void setSDPInfo(const SDPInfo& sdpInfo);
    void updateRTPStats(const RTPStats& stats);
    void addNaluRecord(const NALUInfo& nalu);
    void updateGopMetrics(const GOPMetrics& metrics);
    void addAnomaly(const Anomaly& anomaly);

signals:
    void dataUpdated(); // Emitted when any major data changed

private:
    QString m_url;
    mutable QMutex m_dataMutex;

    QVector<SignalingRecord> m_signalingRecords;
    SDPInfo m_sdpInfo;
    RTPStats m_rtpStats;
    QVector<NALUInfo> m_naluRecords;
    GOPMetrics m_gopMetrics;
    QVector<Anomaly> m_anomalies;

    static const int MAX_RECORDS = 1000;
};

} // namespace nccs
