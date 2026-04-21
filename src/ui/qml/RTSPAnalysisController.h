#ifndef RTSPANALYSISCONTROLLER_H
#define RTSPANALYSISCONTROLLER_H

#include <QObject>
#include <QAbstractListModel>
#include <QString>
#include <QVector>
#include <QStringList>
#include "analysis/RTSPAnalyzerThread.h"

namespace nccs::qml {

class SignalingRecordModel;
class QoSDataModel;
class ScoreModel;

class RTSPAnalysisController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString channelId READ channelId WRITE setChannelId NOTIFY channelIdChanged)
    Q_PROPERTY(QString rtspUrl READ rtspUrl WRITE setRtspUrl NOTIFY rtspUrlChanged)
    Q_PROPERTY(bool isAnalyzing READ isAnalyzing NOTIFY isAnalyzingChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    
    // Models for UI
    Q_PROPERTY(SignalingRecordModel* signalingModel READ signalingModel CONSTANT)
    Q_PROPERTY(QString sdpContent READ sdpContent NOTIFY sdpContentChanged)
    Q_PROPERTY(QoSDataModel* qosData READ qosData CONSTANT)
    Q_PROPERTY(ScoreModel* scoreData READ scoreData CONSTANT)
    Q_PROPERTY(QString sequenceData READ sequenceData NOTIFY sequenceDataChanged)

public:
    explicit RTSPAnalysisController(QObject* parent = nullptr);
    ~RTSPAnalysisController() override;

    QString channelId() const { return m_channelId; }
    QString rtspUrl() const { return m_rtspUrl; }
    bool isAnalyzing() const { return m_isAnalyzing; }
    QString status() const { return m_status; }

    SignalingRecordModel* signalingModel() const { return m_signalingModel; }
    QString sdpContent() const { return m_sdpContent; }
    QoSDataModel* qosData() const { return m_qosData; }
    ScoreModel* scoreData() const { return m_scoreData; }
    QString sequenceData() const { return m_sequenceData; }

public slots:
    void setChannelId(const QString& channelId);
    void setRtspUrl(const QString& url);
    void startAnalysis();
    void stopAnalysis();

signals:
    void channelIdChanged();
    void rtspUrlChanged();
    void isAnalyzingChanged();
    void statusChanged();
    void sdpContentChanged();
    void sequenceDataChanged();
    void analysisComplete();

private slots:
    void onSignalingRecordCaptured(const nccs::SignalingRecord& record);
    void onSdpParsed(const nccs::SDPInfo& sdpInfo);
    void onRtpStatsUpdated(const nccs::RTPStats& stats);
    void onErrorOccurred(const QString& error);

private:
    void updateSequenceDiagram(const nccs::SignalingRecord& record);

    QString m_channelId;
    QString m_rtspUrl;
    bool m_isAnalyzing;
    QString m_status;

    SignalingRecordModel* m_signalingModel;
    QString m_sdpContent;
    QoSDataModel* m_qosData;
    ScoreModel* m_scoreData;
    QString m_sequenceData;

    nccs::RTSPAnalyzerThread* m_analyzerThread;
};

// Signaling record model
class SignalingRecordModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        TimestampRole = Qt::UserRole + 1,
        DirectionRole,
        MessageTypeRole,
        ContentRole
    };

    explicit SignalingRecordModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

public slots:
    void addRecord(const QString& timestamp, const QString& direction, 
                   const QString& messageType, const QString& content);
    void clear();

private:
    QVector<QStringList> m_records;
};

// QoS data model
class QoSDataModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(qreal packetLoss READ packetLoss NOTIFY dataChanged)
    Q_PROPERTY(qreal jitter READ jitter NOTIFY dataChanged)
    Q_PROPERTY(qreal bitrate READ bitrate NOTIFY dataChanged)
    Q_PROPERTY(int rtt READ rtt NOTIFY dataChanged)

public:
    explicit QoSDataModel(QObject* parent = nullptr);

    qreal packetLoss() const { return m_packetLoss; }
    qreal jitter() const { return m_jitter; }
    qreal bitrate() const { return m_bitrate; }
    int rtt() const { return m_rtt; }

public slots:
    void updateData(qreal packetLoss, qreal jitter, qreal bitrate, int rtt);

signals:
    void dataChanged();

private:
    qreal m_packetLoss;
    qreal m_jitter;
    qreal m_bitrate;
    int m_rtt;
};

// Score model
class ScoreModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(int overallScore READ overallScore NOTIFY scoreChanged)
    Q_PROPERTY(QString scoreCategory READ scoreCategory NOTIFY scoreChanged)
    Q_PROPERTY(int complianceScore READ complianceScore NOTIFY scoreChanged)
    Q_PROPERTY(int transportScore READ transportScore NOTIFY scoreChanged)

public:
    explicit ScoreModel(QObject* parent = nullptr);

    int overallScore() const { return m_overallScore; }
    QString scoreCategory() const { return m_scoreCategory; }
    int complianceScore() const { return m_complianceScore; }
    int transportScore() const { return m_transportScore; }

public slots:
    void updateScores(int overall, const QString& category, int compliance, int transport);

signals:
    void scoreChanged();

private:
    int m_overallScore;
    QString m_scoreCategory;
    int m_complianceScore;
    int m_transportScore;
};

} // namespace nccs::qml

#endif // RTSPANALYSISCONTROLLER_H
