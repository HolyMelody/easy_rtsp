#pragma once

#include <QObject>
#include <QUrl>
#include <QDateTime>
#include <QFuture>
#include <QHash>
#include <QJsonObject>
#include <QMutex>

class QTcpServer;
class QTcpSocket;
class QThread;

namespace nccs {

class RTSPAnalysisPage;

class LocalAiChatServer : public QObject
{
    Q_OBJECT
public:
    explicit LocalAiChatServer(RTSPAnalysisPage* page, QObject* parent = nullptr);
    ~LocalAiChatServer() override;

    bool start(quint16 preferredPort = 18080);
    void stop();
    bool isRunning() const;
    QUrl baseUrl() const;

private slots:
    void onWorkerStarted();
    void onWorkerFinished();
    void onNewConnection();

private:
    struct AiRuntimeConfig {
        QString baseUrl;
        QString apiKey;
        QString model;
        int timeoutMs = 15000;
        double temperature = 0.2;
        int maxTokens = 16384;
    };

    struct ChatResult {
        bool ok = false;
        int httpStatus = 0;
        QString statusText;
        QString answer;
        QString error;
        QString providerReason;
        QString endpoint;
        bool timedOut = false;
        QStringList toolTrace;
    };

    struct ChatJob {
        QString id;
        QString question;
        bool done = false;
        ChatResult result;
        QFuture<void> future;
        QDateTime createdAt;
        QDateTime updatedAt;
    };

    QString buildBrowserHistorySummary(const QJsonArray& messages, int maxTurns = 6) const;
    bool fetchRuntimeConfig(AiRuntimeConfig* config, QJsonObject* contextSnapshot) const;
    QJsonObject executeToolOnPage(const QString& toolName,
                                  const QJsonObject& arguments,
                                  bool includeSensitive,
                                  QString* error) const;
    ChatResult runChatPipeline(const QJsonObject& requestJson,
                               const AiRuntimeConfig& runtimeConfig,
                               const QJsonObject& contextSnapshot) const;
    QByteArray parseBodyForPath(const QByteArray& request,
                                QByteArray* method,
                                QByteArray* path,
                                QByteArray* query) const;
    QString createChatJob(const QJsonObject& requestJson,
                          const AiRuntimeConfig& runtimeConfig,
                          const QJsonObject& contextSnapshot,
                          const QString& question);
    QJsonObject chatJobStatus(const QString& jobId) const;
    QByteArray buildHtmlPage() const;
    QByteArray buildResponse(int statusCode,
                             const QByteArray& statusText,
                             const QByteArray& body,
                             const QByteArray& contentType);
    QByteArray routeRequest(const QByteArray& method,
                            const QByteArray& path,
                            const QByteArray& body,
                            const QByteArray& query,
                            int* statusCode,
                            QByteArray* statusText);
    void handleClient(QTcpSocket* socket);

    RTSPAnalysisPage* m_page = nullptr;
    QTcpServer* m_server = nullptr;
    bool m_workerReady = false;
    quint16 m_port = 0;
    mutable QMutex m_chatJobsMutex;
    QHash<QString, ChatJob> m_chatJobs;
};

} // namespace nccs
