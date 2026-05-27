#pragma once

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QVariant>
#include <QVector>

#include "analysis/RTSPDataModels.h"
#include "analysis/AudioVideoSyncModels.h"

namespace nccs {

class CodecScorer;
class ComplianceScorer;
class PacketIndexManager;
class RTSPAnalyzerThread;
class TransportHealthScorer;

class AiEvidenceProvider
{
public:
    struct SessionSnapshot {
        QString targetUrl;
        QString redactedTargetUrl;
        QString activeUrl;
        QString redactedActiveUrl;
        QString statusText;
        QString liveFingerprintSummary;
        QString signalingShadowLog;
        QString lastTabName;
        bool isAnalyzing = false;
        qint64 sessionStartTimeMs = 0;
        qint64 lastContextPreviewRefreshMs = 0;
        bool contextDirty = true;
        int activeProviderIndex = -1;
        int chatMessageCount = 0;

        RTSPAnalyzerThread* analyzer = nullptr;
        ComplianceScorer* complianceScorer = nullptr;
        TransportHealthScorer* transportScorer = nullptr;
        CodecScorer* codecScorer = nullptr;
        PacketIndexManager* packetManager = nullptr;

        QVector<RTPStats> qosSamples;
        QVector<NALUInfo> gopHistory;
        SDPInfo lastSdpInfo;
        QMap<QString, double> protocolDistribution;
        QVector<QString> anomalySnapshots;
        QVector<DiagnosticEvent> diagnosticEvents;
        QVariantList contextEvents;
        AudioStreamInfo audioStreamInfo;
        AudioVideoSyncMetrics audioVideoSyncMetrics;
        QVector<AudioVideoSyncSample> audioVideoSyncHistory;
    };

    explicit AiEvidenceProvider(SessionSnapshot snapshot);

    QJsonObject buildContextSnapshot(bool includeSensitive) const;
    QJsonObject executeToolCall(const QString& toolName,
                                const QJsonObject& arguments,
                                bool includeSensitive,
                                QString* error = nullptr) const;

private:
    SessionSnapshot m_snapshot;
};

} // namespace nccs
