#include "RTSPAnalysisController.h"
#include <QTimer>
#include <QDateTime>

namespace nccs::qml {

RTSPAnalysisController::RTSPAnalysisController(QObject* parent)
    : QObject(parent)
    , m_isAnalyzing(false)
    , m_status("Ready")
    , m_signalingModel(new SignalingRecordModel(this))
    , m_qosData(new QoSDataModel(this))
    , m_scoreData(new ScoreModel(this))
    , m_analyzerThread(new nccs::RTSPAnalyzerThread(this))
{
    connect(m_analyzerThread, &nccs::RTSPAnalyzerThread::signalingRecordCaptured,
            this, &RTSPAnalysisController::onSignalingRecordCaptured);
    connect(m_analyzerThread, &nccs::RTSPAnalyzerThread::sdpParsed,
            this, &RTSPAnalysisController::onSdpParsed);
    connect(m_analyzerThread, &nccs::RTSPAnalyzerThread::rtpStatsUpdated,
            this, &RTSPAnalysisController::onRtpStatsUpdated);
    connect(m_analyzerThread, &nccs::RTSPAnalyzerThread::errorOccurred,
            this, &RTSPAnalysisController::onErrorOccurred);
    connect(m_analyzerThread, &nccs::RTSPAnalyzerThread::analysisStopped,
            this, [this]() {
                m_isAnalyzing = false;
                m_status = "Analysis Stopped";
                emit isAnalyzingChanged();
                emit statusChanged();
            });
}

RTSPAnalysisController::~RTSPAnalysisController() {
    stopAnalysis();
}

void RTSPAnalysisController::setChannelId(const QString& channelId) {
    if (m_channelId != channelId) {
        m_channelId = channelId;
        emit channelIdChanged();
    }
}

void RTSPAnalysisController::setRtspUrl(const QString& url) {
    if (m_rtspUrl != url) {
        m_rtspUrl = url;
        emit rtspUrlChanged();
    }
}

void RTSPAnalysisController::startAnalysis() {
    if (m_isAnalyzing || m_rtspUrl.isEmpty())
        return;

    m_signalingModel->clear();
    m_sdpContent = "";
    m_sequenceData = "";
    emit sdpContentChanged();
    emit sequenceDataChanged();

    m_isAnalyzing = true;
    m_status = "Analyzing...";
    emit isAnalyzingChanged();
    emit statusChanged();

    m_analyzerThread->startAnalysis(m_rtspUrl);
}

void RTSPAnalysisController::stopAnalysis() {
    if (m_isAnalyzing) {
        m_analyzerThread->stopAnalysis();
        m_isAnalyzing = false;
        m_status = "Stopped";
        emit isAnalyzingChanged();
        emit statusChanged();
    }
}

void RTSPAnalysisController::onSignalingRecordCaptured(const nccs::SignalingRecord& record) {
    QString timestamp = QDateTime::fromMSecsSinceEpoch(QDateTime::currentMSecsSinceEpoch()).toString("hh:mm:ss.zzz");
    QString messageType = record.method.isEmpty() ? QString::number(record.statusCode) : record.method;
    
    // Format headers and body for content display
    QString content;
    for (auto it = record.headers.begin(); it != record.headers.end(); ++it) {
        content += it.key() + ": " + it.value() + "\n";
    }
    if (!record.rawBody.isEmpty()) {
        content += "\n" + QString::fromUtf8(record.rawBody);
    }

    m_signalingModel->addRecord(timestamp, record.direction, messageType, content);
    updateSequenceDiagram(record);
}

void RTSPAnalysisController::onSdpParsed(const nccs::SDPInfo& sdpInfo) {
    m_sdpContent = sdpInfo.translatedDescription.isEmpty() ? 
                   sdpInfo.rawLines.join("\n") : 
                   sdpInfo.translatedDescription;
    emit sdpContentChanged();
    
    // Update score based on SDP warnings
    int complianceScore = sdpInfo.hasWarnings ? 80 : 100;
    m_scoreData->updateScores(
        (complianceScore + m_scoreData->transportScore()) / 2,
        complianceScore >= 90 ? "Excellent" : "Good",
        complianceScore,
        m_scoreData->transportScore()
    );
}

void RTSPAnalysisController::onRtpStatsUpdated(const nccs::RTPStats& stats) {
    m_qosData->updateData(
        stats.totalPackets > 0 ? (double)stats.lostPackets / stats.totalPackets * 100.0 : 0.0,
        stats.jitterMs,
        stats.bitrateKbps,
        (int)stats.rttMs
    );

    // Update transport score
    int transportScore = 100;
    if (stats.lostPackets > 0) transportScore -= 10;
    if (stats.jitterMs > 50) transportScore -= 10;
    if (stats.rttMs > 200) transportScore -= 10;
    
    m_scoreData->updateScores(
        (m_scoreData->complianceScore() + transportScore) / 2,
        transportScore >= 90 ? "Excellent" : (transportScore >= 70 ? "Good" : "Fair"),
        m_scoreData->complianceScore(),
        transportScore
    );
}

void RTSPAnalysisController::onErrorOccurred(const QString& error) {
    m_status = "Error: " + error;
    emit statusChanged();
    m_isAnalyzing = false;
    emit isAnalyzingChanged();
}

void RTSPAnalysisController::updateSequenceDiagram(const nccs::SignalingRecord& record) {
    // Generate Mermaid-like sequence diagram string
    // Client -> Server: DESCRIBE
    // Server -->> Client: 200 OK
    
    if (m_sequenceData.isEmpty()) {
        m_sequenceData = "sequenceDiagram\n    participant Client\n    participant Server\n";
    }

    QString line;
    QString messageType = record.method.isEmpty() ? QString::number(record.statusCode) : record.method;
    
    if (record.direction == "C->S") {
        line = QString("    Client->>Server: %1\n").arg(messageType);
    } else {
        line = QString("    Server-->>Client: %1\n").arg(messageType);
    }
    
    m_sequenceData += line;
    emit sequenceDataChanged();
}

SignalingRecordModel::SignalingRecordModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int SignalingRecordModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid())
        return 0;
    return m_records.size();
}

QVariant SignalingRecordModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= m_records.size())
        return QVariant();

    const QStringList& record = m_records[index.row()];
    switch (role) {
        case TimestampRole: return record.size() > 0 ? record[0] : "";
        case DirectionRole: return record.size() > 1 ? record[1] : "";
        case MessageTypeRole: return record.size() > 2 ? record[2] : "";
        case ContentRole: return record.size() > 3 ? record[3] : "";
        default: return QVariant();
    }
}

QHash<int, QByteArray> SignalingRecordModel::roleNames() const {
    QHash<int, QByteArray> roles;
    roles[TimestampRole] = "timestamp";
    roles[DirectionRole] = "direction";
    roles[MessageTypeRole] = "messageType";
    roles[ContentRole] = "content";
    return roles;
}

void SignalingRecordModel::addRecord(const QString& timestamp, const QString& direction,
                                     const QString& messageType, const QString& content) {
    beginInsertRows(QModelIndex(), m_records.size(), m_records.size());
    m_records.append({timestamp, direction, messageType, content});
    endInsertRows();
}

void SignalingRecordModel::clear() {
    beginResetModel();
    m_records.clear();
    endResetModel();
}

QoSDataModel::QoSDataModel(QObject* parent)
    : QObject(parent)
    , m_packetLoss(0.0)
    , m_jitter(0.0)
    , m_bitrate(0.0)
    , m_rtt(0)
{
}

void QoSDataModel::updateData(qreal packetLoss, qreal jitter, qreal bitrate, int rtt) {
    m_packetLoss = packetLoss;
    m_jitter = jitter;
    m_bitrate = bitrate;
    m_rtt = rtt;
    emit dataChanged();
}

ScoreModel::ScoreModel(QObject* parent)
    : QObject(parent)
    , m_overallScore(0)
    , m_scoreCategory("Unknown")
    , m_complianceScore(0)
    , m_transportScore(0)
{
}

void ScoreModel::updateScores(int overall, const QString& category, int compliance, int transport) {
    m_overallScore = overall;
    m_scoreCategory = category;
    m_complianceScore = compliance;
    m_transportScore = transport;
    emit scoreChanged();
}

} // namespace nccs::qml
