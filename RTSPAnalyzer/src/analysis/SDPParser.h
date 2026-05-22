#pragma once

#include <QString>
#include <QStringList>
#include <QMap>
#include <QElapsedTimer>
#include "analysis/RTSPDataModels.h"

namespace nccs {

class SDPParser
{
public:
    SDPParser();
    ~SDPParser() = default;
    
    // Set maximum line count (default 1000)
    void setMaxLineCount(int maxLines);
    int getMaxLineCount() const;
    
    // Set parse timeout in milliseconds (default 5000ms)
    void setParseTimeout(int timeoutMs);
    int getParseTimeout() const;
    
    // Parse SDP content into structured SDPInfo
    SDPInfo parse(const QString& sdpContent);
    
    // Parse SDP from raw bytes
    SDPInfo parse(const QByteArray& sdpData);
    
    // Get parsing warnings
    QStringList getWarnings() const;
    
    // Check if parsing had warnings
    bool hasWarnings() const;
    
    // Check if last parse timed out
    bool didTimeout() const;

private:
    // Parse individual SDP lines
    void parseProtocolVersion(const QString& line, SDPInfo& info);
    void parseOrigin(const QString& line, SDPInfo& info);
    void parseSessionName(const QString& line, SDPInfo& info);
    void parseConnectionInfo(const QString& line, SDPInfo& info);
    void parseTiming(const QString& line, SDPInfo& info);
    void parseMediaDescription(const QString& line, SDPInfo& info);
    void parseAttribute(const QString& line, SDPInfo& info, bool inMediaSection);
    
    // Parse media-specific attributes
    void parseRtpMapAttribute(const QString& value, SDPMediaDesc& media);
    void parseFmtpAttribute(const QString& value, SDPMediaDesc& media);
    void parseControlAttribute(const QString& value, SDPInfo& info, bool inMediaSection);
    
    // Fault tolerance helpers
    void addWarning(const QString& warning);
    QString getDefaultValueForMissingField(const QString& fieldName);
    bool isStandardAttribute(const QString& attrName);
    bool checkTimeout();
    
    // Codec parsing
    QString parseCodecFromRtpMap(const QString& rtpMap);
    QString parseProfileLevelId(const QString& fmtp);
    QString parseSpropParameterSets(const QString& fmtp);

private:
    QStringList m_warnings;
    bool m_inMediaSection;
    SDPMediaDesc* m_currentMedia;
    int m_maxLineCount;      // Default 1000 lines
    int m_parseTimeoutMs;    // Default 5000ms
    bool m_didTimeout;
    QElapsedTimer m_parseTimer;
};

} // namespace nccs
