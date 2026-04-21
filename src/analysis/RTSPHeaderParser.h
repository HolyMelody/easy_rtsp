#pragma once

#include <QString>
#include <QMap>
#include <QByteArray>
#include "analysis/RTSPDataModels.h"

namespace nccs {

class RTSPHeaderParser
{
public:
    RTSPHeaderParser();
    ~RTSPHeaderParser() = default;
    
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

private:
    QString trimLine(const QString& line);
    bool isValidHeaderName(const QString& name);
};

} // namespace nccs
