#pragma once

#include <QString>
#include <QStringList>
#include <QMap>
#include "analysis/RTSPDataModels.h"

namespace nccs {

class SDPTranslator
{
public:
    SDPTranslator();
    ~SDPTranslator() = default;
    
    // Translate SDPInfo to human-readable Chinese description
    QString translate(const SDPInfo& sdpInfo);
    
    // Get translation warnings
    QStringList getWarnings() const;
    
    // Check if translation had warnings
    bool hasWarnings() const;

private:
    // Translation helpers
    QString translateSessionInfo(const SDPInfo& info);
    QString translateMediaStreams(const SDPInfo& info);
    QString translateSingleMedia(const SDPMediaDesc& media);
    QString translateCodec(const QString& codec);
    QString translateProfileLevelId(const QString& profileLevelId);
    QString translateTransportInfo(const QString& transport);
    QString translateAttribute(const QString& key, const QString& value);
    
    // Codec and parameter dictionaries
    void initializeCodecDictionary();
    void initializeProfileDictionary();
    void initializeAttributeDictionary();
    
    // Utility functions
    QString formatBytes(const QString& base64Data);
    QString getCodecDescription(const QString& codec);
    QString getProfileDescription(const QString& codec, const QString& profileLevelId);

private:
    QStringList m_warnings;
    QMap<QString, QString> m_codecDict;
    QMap<QString, QString> m_profileDict;
    QMap<QString, QString> m_attributeDict;
};

} // namespace nccs
