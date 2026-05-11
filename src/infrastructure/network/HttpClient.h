#pragma once

#include <string>
#include <functional>
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonObject>

namespace nccs {

struct HttpResult {
    bool success{false};
    int statusCode{0};
    int networkError{0};
    std::string requestUrl;
    std::string message;
    QJsonObject data;
};

class HttpClient : public QObject {
    Q_OBJECT

public:
    explicit HttpClient(QObject* parent = nullptr);
    ~HttpClient() override;

    // Device Management APIs
    HttpResult authenticate(const std::string& ip, int httpPort,
                            const std::string& username, const std::string& password);
    HttpResult getPorts(const std::string& ip, int httpPort);

    // Network Configuration APIs
    HttpResult setIpAddress(const std::string& ip, int httpPort,
                            const std::string& newIp,
                            const std::string& gateway,
                            const std::string& subnetMask);

    HttpResult setGateway(const std::string& ip, int httpPort,
                          const std::string& gateway);

    // System Management APIs
    HttpResult syncTime(const std::string& ip, int httpPort, int64_t epochMs);
    HttpResult rebootDevice(const std::string& ip, int httpPort);
    HttpResult factoryReset(const std::string& ip, int httpPort);
    HttpResult resetPassword(const std::string& ip, int httpPort,
                             const std::string& newPassword);

    // Video/OSD APIs
    HttpResult setOsdConfig(const std::string& ip, int httpPort,
                            bool enabled, const std::string& position,
                            bool showTime, bool showDeviceName,
                            const std::string& customText);

    // RTSP APIs
    HttpResult setRtspMode(const std::string& ip, int httpPort,
                           const std::string& mode,
                           const std::string& multicastAddress = "");

    // Generic API call (sync versions - for internal use)
    HttpResult postJson(const std::string& url, const QJsonObject& json);
    HttpResult putJson(const std::string& url, const QJsonObject& json);
    HttpResult get(const std::string& url);

    // Generic API call (async versions - for UI thread)
    void postJsonAsync(const std::string& url, const QJsonObject& json);
    void putJsonAsync(const std::string& url, const QJsonObject& json);
    void getAsync(const std::string& url);

signals:
    void requestFinished(const HttpResult& result);

private:
    QNetworkAccessManager* m_manager{nullptr};

    HttpResult waitForReply(QNetworkReply* reply);
    std::string buildUrl(const std::string& ip, int port, const std::string& path);
};

} // namespace nccs
