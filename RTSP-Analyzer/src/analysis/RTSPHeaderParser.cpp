#include "RTSPHeaderParser.h"
#include <QDebug>
#include <QStringList>

namespace nccs {

RTSPHeaderParser::RTSPHeaderParser()
    : m_maxMessageSize(65536)  // 64KB
    , m_parseTimeoutMs(5000)   // 5 seconds
    , m_didTimeout(false)
{
}

void RTSPHeaderParser::setMaxMessageSize(int maxSize)
{
    if (maxSize > 0) {
        m_maxMessageSize = maxSize;
    }
}

int RTSPHeaderParser::getMaxMessageSize() const
{
    return m_maxMessageSize;
}

void RTSPHeaderParser::setParseTimeout(int timeoutMs)
{
    if (timeoutMs > 0) {
        m_parseTimeoutMs = timeoutMs;
    }
}

int RTSPHeaderParser::getParseTimeout() const
{
    return m_parseTimeoutMs;
}

bool RTSPHeaderParser::didTimeout() const
{
    return m_didTimeout;
}

bool RTSPHeaderParser::checkTimeout()
{
    if (m_parseTimer.elapsed() > m_parseTimeoutMs) {
        m_didTimeout = true;
        qWarning() << "RTSP parse timeout after" << m_parseTimer.elapsed() << "ms";
        return true;
    }
    return false;
}

bool RTSPHeaderParser::parseRequestLine(const QString& line, QString& method, QString& url, QString& version)
{
    QString cleanLine = stripLogPrefix(line);
    QStringList parts = cleanLine.split(' ', Qt::SkipEmptyParts);
    if (parts.size() < 3) {
        qWarning() << "Invalid request line:" << cleanLine;
        return false;
    }
    
    method = parts[0].toUpper();
    url = parts[1];
    version = parts[2];
    
    return true;
}

bool RTSPHeaderParser::parseResponseLine(const QString& line, QString& version, int& statusCode, QString& statusText)
{
    QString cleanLine = stripLogPrefix(line);
    QStringList parts = cleanLine.split(' ', Qt::SkipEmptyParts);
    if (parts.size() < 3) {
        qWarning() << "Invalid response line:" << cleanLine;
        return false;
    }
    
    version = parts[0];
    statusCode = parts[1].toInt();
    statusText = parts.mid(2).join(' ');
    
    return true;
}

QMap<QString, QString> RTSPHeaderParser::parseHeaders(const QStringList& lines)
{
    QMap<QString, QString> headers;
    
    for (const QString& line : lines) {
        if (checkTimeout()) {
            return headers;
        }
        
        QString trimmed = trimLine(line);
        
        if (trimmed.isEmpty()) {
            continue;
        }
        
        // Skip if not a header (doesn't contain ':')
        int colonPos = trimmed.indexOf(':');
        if (colonPos == -1) {
            continue;
        }
        
        QString name = trimmed.left(colonPos).trimmed();
        QString value = trimmed.mid(colonPos + 1).trimmed();
        
        if (isValidHeaderName(name)) {
            headers[name] = value;
        }
    }
    
    return headers;
}

SignalingRecord RTSPHeaderParser::parseMessage(const QByteArray& message)
{
    SignalingRecord record;
    m_didTimeout = false;
    m_parseTimer.start();
    
    // Check message size limit
    if (message.size() > m_maxMessageSize) {
        qWarning() << "RTSP message too large:" << message.size() << "bytes (max:" << m_maxMessageSize << ")";
        return record;
    }
    
    if (checkTimeout()) {
        return record;
    }
    
    QString messageStr = QString::fromUtf8(message);
    QStringList lines = messageStr.split('\n', Qt::SkipEmptyParts);
    
    if (lines.isEmpty()) {
        return record;
    }
    
    if (checkTimeout()) {
        return record;
    }
    
    QString firstLine = trimLine(lines[0]);
    
    // Check if request or response
    if (isRequest(message)) {
        QString method, url, version;
        if (parseRequestLine(firstLine, method, url, version)) {
            record.method = method;
            record.direction = "C->S";
            record.statusCode = 0;
        }
    } else if (isResponse(message)) {
        QString version, statusText;
        int statusCode;
        if (parseResponseLine(firstLine, version, statusCode, statusText)) {
            record.statusCode = statusCode;
            record.statusText = statusText;
            record.direction = "S->C";
        }
    }
    
    // Parse headers (skip first line which is the request/response line)
    QStringList headerLines = lines.mid(1);
    record.headers = parseHeaders(headerLines);
    
    // Extract body if present
    int headerEnd = message.indexOf("\r\n\r\n");
    if (headerEnd != -1) {
        record.rawBody = message.mid(headerEnd + 4);
    }
    
    return record;
}

bool RTSPHeaderParser::isRequest(const QByteArray& message)
{
    QString firstLine = stripLogPrefix(QString::fromUtf8(message).split('\n')[0].trimmed());
    
    QStringList methods = {"OPTIONS", "DESCRIBE", "SETUP", "PLAY", "PAUSE", "TEARDOWN", "GET_PARAMETER", "SET_PARAMETER"};
    for (const QString& method : methods) {
        if (firstLine.startsWith(method + " ")) {
            return true;
        }
    }
    
    return false;
}

bool RTSPHeaderParser::isResponse(const QByteArray& message)
{
    QString firstLine = stripLogPrefix(QString::fromUtf8(message).split('\n')[0].trimmed());
    return firstLine.startsWith("RTSP/");
}

QString RTSPHeaderParser::stripLogPrefix(const QString& line)
{
    QString result = line.trimmed();
    // Handle FFmpeg style prefixes: [rtsp @ 0x...] 
    // We look for the first occurrence of a known RTSP method or RTSP/
    static const QStringList markers = {"OPTIONS ", "DESCRIBE ", "SETUP ", "PLAY ", "PAUSE ", "TEARDOWN ", "GET_PARAMETER ", "SET_PARAMETER ", "RTSP/"};
    
    for (const QString& marker : markers) {
        int pos = result.indexOf(marker);
        if (pos != -1) {
            return result.mid(pos).trimmed();
        }
    }
    return result;
}

QString RTSPHeaderParser::trimLine(const QString& line)
{
    return line.trimmed();
}

bool RTSPHeaderParser::isValidHeaderName(const QString& name)
{
    // Header names should be alphanumeric with hyphens
    if (name.isEmpty()) {
        return false;
    }
    
    for (const QChar& c : name) {
        if (!c.isLetter() && !c.isDigit() && c != '-') {
            return false;
        }
    }
    
    return true;
}

} // namespace nccs
