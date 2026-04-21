#pragma once

#include <QString>
#include <QStringList>
#include <QMap>
#include "analysis/RTSPDataModels.h"

namespace nccs {

class SDPParser
{
public:
    SDPParser();
    ~SDPParser() = default;
    
    // Parse SDP content into structured SDPInfo
    SDPInfo parse(const QString& sdpContent);
    
    // Parse SDP from raw bytes
    SDPInfo parse(const QByteArray& sdpData);
    
    // Get parsing warnings
    QStringList getWarnings() const;
    
    // Check if parsing had warnings
    bool hasWarnings() const;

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
    
    // Codec parsing
    QString parseCodecFromRtpMap(const QString& rtpMap);
    QString parseProfileLevelId(const QString& fmtp);
    QString parseSpropParameterSets(const QString& fmtp);

private:
    QStringList m_warnings;
    bool m_inMediaSection;
    SDPMediaDesc* m_currentMedia;
};

} // namespace nccs
