#include "infrastructure/network/HttpClient.h"
#include "infrastructure/logging/Logger.h"

#include <QEventLoop>
#include <QTimer>
#include <QJsonDocument>
#include <QUrl>
#include <QNetworkRequest>
#include <iostream>

namespace nccs {

HttpClient::HttpClient(QObject* parent)
    : QObject(parent)
    , m_manager(new QNetworkAccessManager(this)) {}

HttpClient::~HttpClient() = default;

std::string HttpClient::buildUrl(const std::string& ip, int port, const std::string& path) {
    return "http://" + ip + ":" + std::to_string(port) + path;
}

HttpResult HttpClient::waitForReply(QNetworkReply* reply) {
    HttpResult result;

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    timer.setInterval(5000); // 5 second timeout

    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);

    timer.start();
    loop.exec();

    if (!timer.isActive()) {
        result.message = "Request timeout";
        reply->abort();
        reply->deleteLater();
        return result;
    }

    timer.stop();

    result.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    result.networkError = static_cast<int>(reply->error());

    if (reply->error() == QNetworkReply::NoError) {
        QByteArray data = reply->readAll();
        QJsonDocument doc = QJsonDocument::fromJson(data);
        if (!doc.isNull()) {
            result.data = doc.object();
            // Check "success" field for API success
            if (result.data.contains("success")) {
                result.success = result.data["success"].toBool();
            } else {
                // For GET requests, success is HTTP 200
                result.success = (result.statusCode == 200);
            }
            if (result.data.contains("message")) {
                result.message = result.data["message"].toString().toStdString();
            }
        } else {
            // Not JSON response, treat as success if HTTP 200
            result.success = (result.statusCode == 200);
            result.message = data.toStdString();
        }
    } else {
        result.message = reply->errorString().toStdString();
        QByteArray data = reply->readAll();
        if (!data.isEmpty()) {
            QJsonDocument doc = QJsonDocument::fromJson(data);
            if (!doc.isNull() && doc.object().contains("message")) {
                result.message = doc.object()["message"].toString().toStdString();
            }
        }
    }

    reply->deleteLater();
    return result;
}

HttpResult HttpClient::postJson(const std::string& url, const QJsonObject& json)
{
    HttpResult result;
    result.requestUrl = url;
    QNetworkRequest request(QUrl(QString::fromStdString(url)));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Accept", "application/json");

    QJsonDocument doc(json);
    QByteArray data = doc.toJson();

    // Debug logging
    Logger logger;
    logger.Info("Sending POST request to: " + url);
    logger.Info("Request body size: " + std::to_string(data.size()));

    // Use unified m_manager instead of temporary manager
    QNetworkReply* reply = m_manager->post(request, data);
    result = waitForReply(reply);
    result.requestUrl = url;
    return result;
}

HttpResult HttpClient::putJson(const std::string& url, const QJsonObject& json)
{
    HttpResult result;
    result.requestUrl = url;
    QNetworkRequest request(QUrl(QString::fromStdString(url)));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Accept", "application/json");

    QJsonDocument doc(json);
    QByteArray data = doc.toJson();

    // Debug logging
    Logger logger;
    logger.Info("Sending PUT request to: " + url);
    logger.Info("Request body size: " + std::to_string(data.size()));

    // Use unified m_manager instead of temporary manager
    QNetworkReply* reply = m_manager->put(request, data);
    result = waitForReply(reply);
    result.requestUrl = url;
    return result;
}

void HttpClient::postJsonAsync(const std::string& url, const QJsonObject& json)
{
    QNetworkRequest request(QUrl(QString::fromStdString(url)));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Accept", "application/json");

    QJsonDocument doc(json);
    QByteArray data = doc.toJson();

    // Debug logging
    Logger logger;
    logger.Info("Sending POST request to: " + url);
    logger.Info("Request body size: " + std::to_string(data.size()));

    // Use unified m_manager instead of temporary manager
    QNetworkReply* reply = m_manager->post(request, data);

    connect(reply, &QNetworkReply::finished, this, [this, reply, url]() {
        HttpResult result;
        result.requestUrl = url;
        result.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        result.networkError = static_cast<int>(reply->error());

        if (reply->error() == QNetworkReply::NoError) {
            QByteArray data = reply->readAll();
            QJsonDocument doc = QJsonDocument::fromJson(data);
            if (!doc.isNull()) {
                result.data = doc.object();
                if (result.data.contains("success")) {
                    result.success = result.data["success"].toBool();
                } else {
                    result.success = (result.statusCode == 200);
                }
                if (result.data.contains("message")) {
                    result.message = result.data["message"].toString().toStdString();
                }
            } else {
                result.success = (result.statusCode == 200);
                result.message = data.toStdString();
            }
        } else {
            result.message = reply->errorString().toStdString();
            QByteArray data = reply->readAll();
            if (!data.isEmpty()) {
                QJsonDocument doc = QJsonDocument::fromJson(data);
                if (!doc.isNull() && doc.object().contains("message")) {
                    result.message = doc.object()["message"].toString().toStdString();
                }
            }
        }

        reply->deleteLater();
        emit requestFinished(result);
    });
}

void HttpClient::putJsonAsync(const std::string& url, const QJsonObject& json)
{
    QNetworkRequest request(QUrl(QString::fromStdString(url)));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Accept", "application/json");

    QJsonDocument doc(json);
    QByteArray data = doc.toJson();

    // Debug logging
    Logger logger;
    logger.Info("Sending PUT request to: " + url);
    logger.Info("Request body size: " + std::to_string(data.size()));

    // Use unified m_manager instead of temporary manager
    QNetworkReply* reply = m_manager->put(request, data);

    connect(reply, &QNetworkReply::finished, this, [this, reply, url]() {
        HttpResult result;
        result.requestUrl = url;
        result.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        result.networkError = static_cast<int>(reply->error());

        if (reply->error() == QNetworkReply::NoError) {
            QByteArray data = reply->readAll();
            QJsonDocument doc = QJsonDocument::fromJson(data);
            if (!doc.isNull()) {
                result.data = doc.object();
                if (result.data.contains("success")) {
                    result.success = result.data["success"].toBool();
                } else {
                    result.success = (result.statusCode == 200);
                }
                if (result.data.contains("message")) {
                    result.message = result.data["message"].toString().toStdString();
                }
            } else {
                result.success = (result.statusCode == 200);
                result.message = data.toStdString();
            }
        } else {
            result.message = reply->errorString().toStdString();
            QByteArray data = reply->readAll();
            if (!data.isEmpty()) {
                QJsonDocument doc = QJsonDocument::fromJson(data);
                if (!doc.isNull() && doc.object().contains("message")) {
                    result.message = doc.object()["message"].toString().toStdString();
                }
            }
        }

        reply->deleteLater();
        emit requestFinished(result);
    });
}

void HttpClient::getAsync(const std::string& url)
{
    QNetworkRequest request(QUrl(QString::fromStdString(url)));
    request.setRawHeader("Accept", "application/json");

    // Use unified m_manager
    QNetworkReply* reply = m_manager->get(request);

    connect(reply, &QNetworkReply::finished, this, [this, reply, url]() {
        HttpResult result;
        result.requestUrl = url;
        result.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        result.networkError = static_cast<int>(reply->error());

        if (reply->error() == QNetworkReply::NoError) {
            QByteArray data = reply->readAll();
            QJsonDocument doc = QJsonDocument::fromJson(data);
            if (!doc.isNull()) {
                result.data = doc.object();
                if (result.data.contains("success")) {
                    result.success = result.data["success"].toBool();
                } else {
                    result.success = (result.statusCode == 200);
                }
                if (result.data.contains("message")) {
                    result.message = result.data["message"].toString().toStdString();
                }
            } else {
                result.success = (result.statusCode == 200);
                result.message = data.toStdString();
            }
        } else {
            result.message = reply->errorString().toStdString();
            QByteArray data = reply->readAll();
            if (!data.isEmpty()) {
                QJsonDocument doc = QJsonDocument::fromJson(data);
                if (!doc.isNull() && doc.object().contains("message")) {
                    result.message = doc.object()["message"].toString().toStdString();
                }
            }
        }

        reply->deleteLater();
        emit requestFinished(result);
    });
}

HttpResult HttpClient::get(const std::string& url) {
    HttpResult result;
    result.requestUrl = url;
    QNetworkRequest request(QUrl(QString::fromStdString(url)));
    request.setRawHeader("Accept", "application/json");

    // Create temporary QNetworkAccessManager in current thread to avoid thread issues
    QNetworkAccessManager tempManager;
    QNetworkReply* reply = tempManager.get(request);
    result = waitForReply(reply);
    result.requestUrl = url;
    return result;
}

HttpResult HttpClient::authenticate(const std::string& ip, int httpPort,
                                     const std::string& username,
                                     const std::string& password) {
    std::string url = buildUrl(ip, httpPort, "/api/v1/device/auth");
    QJsonObject json;
    json["username"] = QString::fromStdString(username);
    json["password"] = QString::fromStdString(password);
    return postJson(url, json);
}

HttpResult HttpClient::getPorts(const std::string& ip, int httpPort) {
    std::string url = buildUrl(ip, httpPort, "/api/v1/network/get_ports");
    return get(url);
}

HttpResult HttpClient::setIpAddress(const std::string& ip, int httpPort,
                                     const std::string& newIp,
                                     const std::string& gateway,
                                     const std::string& subnetMask) {
    // Use the legacy network configuration API (backend confirmed this is the correct endpoint)
    std::string url = buildUrl(ip, httpPort, "/api/v1/network/set_ip");
    QJsonObject json;
    json["ip"] = QString::fromStdString(newIp);
    json["gateway"] = QString::fromStdString(gateway);
    json["subnet_mask"] = QString::fromStdString(subnetMask);
    return postJson(url, json);
}

HttpResult HttpClient::setGateway(const std::string& ip, int httpPort,
                                   const std::string& gateway) {
    std::string url = buildUrl(ip, httpPort, "/api/v1/network/set_gateway");
    QJsonObject json;
    json["gateway"] = QString::fromStdString(gateway);
    return postJson(url, json);
}

HttpResult HttpClient::syncTime(const std::string& ip, int httpPort, int64_t epochMs) {
    std::string url = buildUrl(ip, httpPort, "/api/v1/device/time");
    QJsonObject json;
    json["epochMs"] = epochMs;
    return putJson(url, json);
}

HttpResult HttpClient::rebootDevice(const std::string& ip, int httpPort) {
    std::string url = buildUrl(ip, httpPort, "/api/v1/device/reboot");
    QJsonObject json;
    return postJson(url, json);
}

HttpResult HttpClient::factoryReset(const std::string& ip, int httpPort) {
    std::string url = buildUrl(ip, httpPort, "/api/v1/device/factory-reset");
    QJsonObject json;
    return postJson(url, json);
}

HttpResult HttpClient::resetPassword(const std::string& ip, int httpPort,
                                      const std::string& newPassword) {
    std::string url = buildUrl(ip, httpPort, "/api/v1/device/reset-password");
    QJsonObject json;
    json["newPassword"] = QString::fromStdString(newPassword);
    return postJson(url, json);
}

HttpResult HttpClient::setOsdConfig(const std::string& ip, int httpPort,
                                     bool enabled, const std::string& position,
                                     bool showTime, bool showDeviceName,
                                     const std::string& customText) {
    std::string url = buildUrl(ip, httpPort, "/api/v1/device/video/osd");
    QJsonObject json;
    json["enabled"] = enabled;
    json["position"] = QString::fromStdString(position);
    json["showTime"] = showTime;
    json["showDeviceName"] = showDeviceName;
    json["customText"] = QString::fromStdString(customText);
    return postJson(url, json);
}

HttpResult HttpClient::setRtspMode(const std::string& ip, int httpPort,
                                   const std::string& mode,
                                   const std::string& multicastAddress) {
    std::string url = buildUrl(ip, httpPort, "/api/v1/rtsp/mode");
    QJsonObject json;
    json["mode"] = QString::fromStdString(mode);
    if (!multicastAddress.empty()) {
        json["multicastAddress"] = QString::fromStdString(multicastAddress);
    }
    return postJson(url, json);
}

} // namespace nccs
