#pragma once

#include <QString>
#include <QMap>
#include <QByteArray>
#include <QElapsedTimer>
#include "analysis/RTSPDataModels.h"

namespace nccs {

class RTSPHeaderParser
{
public:
    RTSPHeaderParser();
    ~RTSPHeaderParser() = default;
    
    // Set maximum message size (default 64KB)
    void setMaxMessageSize(int maxSize);
    int getMaxMessageSize() const;
    
    // Set parse timeout in milliseconds (default 5000ms)
    void setParseTimeout(int timeoutMs);
    int getParseTimeout() const;
    
    // Parse RTSP request line (e.g., "OPTIONS rtsp://... RTSP/1.0")
    bool parseRequestLine(const QString& line, QString& method, QString& url, QString& version);
    
    // Parse RTSP response line (e.g., "RTSP/1.0 200 OK")
    bool parseResponseLine(const QString& line, QString& version, int& statusCode, QString& statusText);
    
    // Parse RTSP headers (key-value pairs)
    QMap<QString, QString> parseHeaders(const QStringList& lines);
    
    // Parse complete RTSP message into SignalingRecord
    SignalingRecord parseMessage(const QByteArray& message);
    
    // Check if message is a request or response
    bool isRequest(const QByteArray& message);
    bool isResponse(const QByteArray& message);
    
    // Check if last parse timed out
    bool didTimeout() const;

private:
    QString trimLine(const QString& line);
    bool isValidHeaderName(const QString& name);
    bool checkTimeout();
    
    int m_maxMessageSize;  // Default 64KB (65536 bytes)
    int m_parseTimeoutMs;  // Default 5000ms
    bool m_didTimeout;
    QElapsedTimer m_parseTimer;

    QString stripLogPrefix(const QString& line);
};

} // namespace nccs
