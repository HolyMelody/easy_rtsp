#pragma once

#include <QVector>

#include "analysis/RTSPDataModels.h"

namespace nccs {

struct ComplianceMatrixRow {
    QString dimension;
    QString checkpoint;
    QString standard;
    QString evidence;
    double score = 0.0;
    bool failed = false;
};

struct ComplianceMatrixContext {
    QVector<SignalingRecord> signalingRecords;
    QVector<Anomaly> anomalies;
    SDPInfo sdpInfo;
    QVector<RTPStats> qosSamples;
    QVector<NALUInfo> gopHistory;
    GOPMetrics gopMetrics;
    ComplianceScore compliance;
    TransportHealthScore transport;
    CodecScore codec;
};

QVector<ComplianceMatrixRow> buildComplianceMatrix(const ComplianceMatrixContext& ctx);

} // namespace nccs
