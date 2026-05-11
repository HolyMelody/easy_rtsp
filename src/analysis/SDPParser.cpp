#include "SDPParser.h"
#include <QDebug>
#include <QStringList>

namespace nccs {

SDPParser::SDPParser()
    : m_warnings()
    , m_inMediaSection(false)
    , m_currentMedia(nullptr)
    , m_maxLineCount(1000)      // Default 1000 lines
    , m_parseTimeoutMs(5000)   // Default 5 seconds
    , m_didTimeout(false)
{
}

void SDPParser::setMaxLineCount(int maxLines)
{
    if (maxLines > 0) {
        m_maxLineCount = maxLines;
    }
}

int SDPParser::getMaxLineCount() const
{
    return m_maxLineCount;
}

void SDPParser::setParseTimeout(int timeoutMs)
{
    if (timeoutMs > 0) {
        m_parseTimeoutMs = timeoutMs;
    }
}

int SDPParser::getParseTimeout() const
{
    return m_parseTimeoutMs;
}

bool SDPParser::didTimeout() const
{
    return m_didTimeout;
}

bool SDPParser::checkTimeout()
{
    if (m_parseTimer.elapsed() > m_parseTimeoutMs) {
        m_didTimeout = true;
        qWarning() << "SDP parse timeout after" << m_parseTimer.elapsed() << "ms";
        return true;
    }
    return false;
}

SDPInfo SDPParser::parse(const QString& sdpContent)
{
    SDPInfo info;
    m_warnings.clear();
    m_inMediaSection = false;
    m_currentMedia = nullptr;
    m_didTimeout = false;
    m_parseTimer.start();
    
    QStringList lines = sdpContent.split('\n', Qt::SkipEmptyParts);
    
    // Check line count limit
    if (lines.size() > m_maxLineCount) {
        qWarning() << "SDP has too many lines:" << lines.size() << "(max:" << m_maxLineCount << ")";
        addWarning("SDP exceeds maximum line count, truncating");
        lines = lines.mid(0, m_maxLineCount);
    }
    
    info.rawLines = lines;
    
    int lineIndex = 0;
    for (const QString& line : lines) {
        lineIndex++;
        
        if (checkTimeout()) {
            return info;
        }
        
        QString trimmed = line.trimmed();
        
        if (trimmed.isEmpty()) {
            continue;
        }
        
        if (trimmed.length() < 2) {
            continue; // Invalid SDP line (must be at least 2 chars: type=value)
        }
        
        QString type = trimmed.left(1);
        QString value = trimmed.mid(2).trimmed(); // Skip 't=' or 'v='
        
        switch (type.at(0).toLatin1()) {
            case 'v':
                parseProtocolVersion(value, info);
                break;
            case 'o':
                parseOrigin(value, info);
                break;
            case 's':
                parseSessionName(value, info);
                break;
            case 'c':
                parseConnectionInfo(value, info);
                break;
            case 't':
                parseTiming(value, info);
                break;
            case 'm':
                parseMediaDescription(value, info);
                break;
            case 'a':
                parseAttribute(value, info, m_inMediaSection);
                break;
            default:
                // Unknown or optional field - store as attribute
                if (!isStandardAttribute(type)) {
                    info.attributes[type] = value;
                }
                break;
        }
    }
    
    // Fault tolerance: Check for missing required fields
    if (info.sessionName.isEmpty()) {
        info.sessionName = "Unnamed Session";
        addWarning("Missing required 's=' field, using default value");
        info.hasWarnings = true;
    }
    
    if (info.origin.isEmpty()) {
        info.origin = "-";
        addWarning("Missing required 'o=' field, using default value");
        info.hasWarnings = true;
    }
    
    info.warnings = m_warnings;
    info.hasWarnings = !m_warnings.isEmpty();
    
    return info;
}

SDPInfo SDPParser::parse(const QByteArray& sdpData)
{
    return parse(QString::fromUtf8(sdpData));
}

QStringList SDPParser::getWarnings() const
{
    return m_warnings;
}

bool SDPParser::hasWarnings() const
{
    return !m_warnings.isEmpty();
}

void SDPParser::parseProtocolVersion(const QString& line, SDPInfo& info)
{
    // v=0
    Q_UNUSED(line);
    // Version is always 0 for SDP
}

void SDPParser::parseOrigin(const QString& line, SDPInfo& info)
{
    // o=username session-id version nettype addrtype addr
    // Example: o=- 1234567890 1234567890 IN IP4 192.168.1.100
    info.origin = line;
}

void SDPParser::parseSessionName(const QString& line, SDPInfo& info)
{
    // s=session-name
    info.sessionName = line;
}

void SDPParser::parseConnectionInfo(const QString& line, SDPInfo& info)
{
    // c=nettype addrtype connection-address
    // Example: c=IN IP4 0.0.0.0
    info.connectionAddr = line;
}

void SDPParser::parseTiming(const QString& line, SDPInfo& info)
{
    // t=start-time stop-time
    // Example: t=0 0
    Q_UNUSED(line);
    // Store if needed later
}

void SDPParser::parseMediaDescription(const QString& line, SDPInfo& info)
{
    // m=media port transport payload-list
    // Example: m=video 0 RTP/AVP 96
    // Example: m=audio 0 RTP/AVP 97
    
    m_inMediaSection = true;
    
    QStringList parts = line.split(' ', Qt::SkipEmptyParts);
    if (parts.size() < 4) {
        addWarning(QString("Invalid media description: %1").arg(line));
        return;
    }
    
    SDPMediaDesc media;
    media.mediaType = parts[0]; // video or audio
    media.port = parts[1].toInt();  // 0 = RTSP controlled
    media.transport = parts[2];     // RTP/AVP, RTP/AVP/TCP etc.
    
    // Parse payload types
    QStringList payloadStrs = parts.mid(3);
    if (!payloadStrs.isEmpty()) {
        media.payloadType = payloadStrs[0].toInt();
    }
    
    info.mediaStreams.append(media);
    m_currentMedia = &info.mediaStreams.last();
}

void SDPParser::parseAttribute(const QString& line, SDPInfo& info, bool inMediaSection)
{
    // a=attribute:value or a=attribute
    // Example: a=rtpmap:96 H264/90000
    // Example: a=fmtp:96 profile-level-id=640029
    
    if (inMediaSection && m_currentMedia) {
        // Media-level attribute
        if (line.startsWith("rtpmap:")) {
            parseRtpMapAttribute(line.mid(7), *m_currentMedia);
        } else if (line.startsWith("fmtp:")) {
            parseFmtpAttribute(line.mid(5), *m_currentMedia);
        } else if (line.startsWith("control:")) {
            parseControlAttribute(line.mid(8), info, true);
        } else {
            // Store other attributes
            int colonIdx = line.indexOf(':');
            if (colonIdx != -1) {
                m_currentMedia->attributes[line.left(colonIdx)] = line.mid(colonIdx + 1);
            } else {
                m_currentMedia->attributes[line] = "";
            }
        }
    } else {
        // Session-level attribute
        if (line.startsWith("control:")) {
            parseControlAttribute(line.mid(8), info, false);
        } else {
            int colonIdx = line.indexOf(':');
            if (colonIdx != -1) {
                info.attributes[line.left(colonIdx)] = line.mid(colonIdx + 1);
            } else {
                info.attributes[line] = "";
            }
        }
    }
}

void SDPParser::parseRtpMapAttribute(const QString& value, SDPMediaDesc& media)
{
    // rtpmap:payload-type encoding-name/clock-rate[/encoding-params]
    // Example: 96 H264/90000
    
    QStringList parts = value.split(' ', Qt::SkipEmptyParts);
    if (parts.size() < 2) {
        addWarning(QString("Invalid rtpmap attribute: %1").arg(value));
        return;
    }
    
    // parts[0] is payload type (already set from m= line)
    QString codecInfo = parts[1];
    
    QStringList codecParts = codecInfo.split('/');
    if (codecParts.size() >= 2) {
        media.codec = codecParts[0];
        media.clockRate = codecParts[1].toInt();
    }
}

void SDPParser::parseFmtpAttribute(const QString& value, SDPMediaDesc& media)
{
    // fmtp:payload-type parameter=value;parameter=value...
    // Example: 96 profile-level-id=640029;sprop-parameter-sets=Z2...
    
    QStringList parts = value.split(' ', Qt::SkipEmptyParts);
    if (parts.size() < 2) {
        return;
    }
    
    QString params = parts.mid(1).join(' ');
    QStringList paramList = params.split(';');

    for (const QString& p : paramList) {
        QString trimmed = p.trimmed();
        int eqIdx = trimmed.indexOf('=');
        if (eqIdx == -1) continue;

        QString key = trimmed.left(eqIdx).toLower();
        QString val = trimmed.mid(eqIdx + 1);

        // Store all fmtp parameters in attributes for deep analysis
        media.attributes[key] = val;

        // Legacy/Direct Mapping
        if (key == "profile-level-id") {
            media.profileLevelId = val.toUpper();
            qDebug() << "[SDPParser] profile-level-id raw=" << val << "normalized=" << media.profileLevelId;
        }
        else if (key == "sprop-parameter-sets") {
            media.spropParameterSets = val;
            qDebug() << "[SDPParser] sprop-parameter-sets length=" << val.length();
        }
        // H.265 HEVC Mapping
        else if (key == "sprop-vps") media.attributes["sprop-vps"] = val;
        else if (key == "sprop-sps") media.attributes["sprop-sps"] = val;
        else if (key == "sprop-pps") media.attributes["sprop-pps"] = val;
    }

    // Fallback for H264 sprop-parameter-sets (ensure it's set even if not using attributes map elsewhere)
    if (media.spropParameterSets.isEmpty() && media.attributes.contains("sprop-parameter-sets")) {
        media.spropParameterSets = media.attributes["sprop-parameter-sets"];
    }
}

void SDPParser::parseControlAttribute(const QString& value, SDPInfo& info, bool inMediaSection)
{
    // control:trackID=1 or control:* or control:rtsp://...
    if (inMediaSection && m_currentMedia) {
        m_currentMedia->controlUrl = value.trimmed();
    }
    Q_UNUSED(info);
}

void SDPParser::addWarning(const QString& warning)
{
    m_warnings.append(warning);
}

QString SDPParser::getDefaultValueForMissingField(const QString& fieldName)
{
    if (fieldName == "s") {
        return "Unnamed Session";
    } else if (fieldName == "o") {
        return "-";
    } else if (fieldName == "c") {
        return "IN IP4 0.0.0.0";
    }
    return "";
}

bool SDPParser::isStandardAttribute(const QString& attrName)
{
    // Standard SDP attributes
    QStringList standardAttrs = {"v", "o", "s", "i", "u", "e", "p", "c", "b", "t", "r", "z", "k", "a", "m"};
    return standardAttrs.contains(attrName);
}

QString SDPParser::parseCodecFromRtpMap(const QString& rtpMap)
{
    QStringList parts = rtpMap.split('/');
    if (!parts.isEmpty()) {
        return parts[0];
    }
    return "";
}

QString SDPParser::parseProfileLevelId(const QString& fmtp)
{
    // profile-level-id=XXXXXX
    QStringList params = fmtp.split(';');
    for (const QString& param : params) {
        if (param.trimmed().startsWith("profile-level-id=")) {
            QStringList kv = param.split('=');
            if (kv.size() >= 2) {
                return kv[1].trimmed();
            }
        }
    }
    return "";
}

QString SDPParser::parseSpropParameterSets(const QString& fmtp)
{
    // sprop-parameter-sets=BASE64_DATA
    QStringList params = fmtp.split(';');
    for (const QString& param : params) {
        if (param.trimmed().startsWith("sprop-parameter-sets=")) {
            QStringList kv = param.split('=');
            if (kv.size() >= 2) {
                return kv[1].trimmed();
            }
        }
    }
    return "";
}

} // namespace nccs
