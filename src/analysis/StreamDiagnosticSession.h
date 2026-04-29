#pragma once

#include <QString>
#include <QVector>
#include <QMap>
#include <QSet>
#include <QByteArray>
#include "analysis/RTSPDataModels.h"
#include "analysis/NALUParser.h"
#include "common/Types.h"

namespace nccs {

// 环境健康状态结构体
struct EnvironmentStatus {
    bool tsharkAvailable = false;
    QString tsharkVersion;
    bool npcapAvailable = false;
    bool probeServiceAvailable = false;
    QStringList activeInterfaces;
    QMap<QString, double> interfacePPS; // 网卡名 -> 每秒包数
};

struct StreamDiagnosticSession
{
    // === 信令域 ===
    RTSPSession              sessionInfo;
    QVector<SignalingRecord> signalingRecords;
    SDPInfo                  sdpInfo;

    // === 传输域 ===
    QVector<RTPStats>        qosSamples;           
    ProbeSummary             lastProbeSummary;     

    // === 码流域 ===
    QVector<NALUInfo>        naluRecords;          
    GOPMetrics               gopMetrics;           
    StreamMetadata           streamMetadata;

    // === 环境域 ===
    EnvironmentStatus        envStatus;
    QString                  selectedInterface;

    // === 协议动态池 ===
    QSet<QString>            discoveredProtocols;  
    QMap<QString, uint64_t>  protocolPacketCounts; 

    // === 关联域 ===
    QMap<uint64_t, QByteArray> idrPayloadSamples; // Frame ID -> 256字节样本

    // === 异常域 ===
    QVector<Anomaly>         anomalies;

    void reset() {
        sessionInfo = RTSPSession();
        signalingRecords.clear();
        sdpInfo = SDPInfo();
        qosSamples.clear();
        lastProbeSummary = ProbeSummary();
        naluRecords.clear();
        gopMetrics = GOPMetrics();
        streamMetadata = StreamMetadata();
        idrPayloadSamples.clear();
        anomalies.clear();
        discoveredProtocols.clear();
        protocolPacketCounts.clear();
        envStatus = EnvironmentStatus();
        selectedInterface.clear();
    }
};

} // namespace nccs
