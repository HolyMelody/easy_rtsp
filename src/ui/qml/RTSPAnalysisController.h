#ifndef RTSPANALYSISCONTROLLER_H
#define RTSPANALYSISCONTROLLER_H

#include <QObject>
#include <QAbstractListModel>
#include <QString>

namespace nccs::qml {

class RTSPAnalysisController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString channelId READ channelId WRITE setChannelId NOTIFY channelIdChanged)
    Q_PROPERTY(QString rtspUrl READ rtspUrl WRITE setRtspUrl NOTIFY rtspUrlChanged)
    Q_PROPERTY(bool isAnalyzing READ isAnalyzing NOTIFY isAnalyzingChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)

public:
    explicit RTSPAnalysisController(QObject* parent = nullptr);

    QString channelId() const { return m_channelId; }
    QString rtspUrl() const { return m_rtspUrl; }
    bool isAnalyzing() const { return m_isAnalyzing; }
    QString status() const { return m_status; }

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
    void analysisComplete();

private:
    QString m_channelId;
    QString m_rtspUrl;
    bool m_isAnalyzing;
    QString m_status;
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
