#include "RTSPAnalysisController.h"
#include <QTimer>

namespace nccs::qml {

RTSPAnalysisController::RTSPAnalysisController(QObject* parent)
    : QObject(parent)
    , m_isAnalyzing(false)
    , m_status("Ready")
{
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
    if (m_isAnalyzing)
        return;

    m_isAnalyzing = true;
    m_status = "Analyzing...";
    emit isAnalyzingChanged();
    emit statusChanged();

    // TODO: Integrate with actual RTSPAnalyzerThread
    // For now, simulate analysis completion
    QTimer::singleShot(1000, this, [this]() {
        m_isAnalyzing = false;
        m_status = "Analysis Complete";
        emit isAnalyzingChanged();
        emit statusChanged();
        emit analysisComplete();
    });
}

void RTSPAnalysisController::stopAnalysis() {
    if (m_isAnalyzing) {
        m_isAnalyzing = false;
        m_status = "Stopped";
        emit isAnalyzingChanged();
        emit statusChanged();
    }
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
