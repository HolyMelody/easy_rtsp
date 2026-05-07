#include "SDPTranslator.h"
#include "NALUParser.h"
#include <QDebug>
#include <QStringList>
#include <QRegularExpression>

namespace nccs {

SDPTranslator::SDPTranslator()
{
    initializeCodecDictionary();
    initializeProfileDictionary();
    initializeAttributeDictionary();
}

QString SDPTranslator::translate(const SDPInfo& sdpInfo)
{
    m_warnings.clear();
    
    QString result;
    result += "=== SDP 协议解析报告 ===\n\n";
    
    // Session information
    result += translateSessionInfo(sdpInfo);
    result += "\n";
    
    // Media streams
    result += translateMediaStreams(sdpInfo);
    result += "\n";
    
    // Attributes and warnings
    if (!sdpInfo.attributes.isEmpty()) {
        result += "=== 会话级别属性 ===\n";
        for (auto it = sdpInfo.attributes.begin(); it != sdpInfo.attributes.end(); ++it) {
            result += translateAttribute(it.key(), it.value());
        }
        result += "\n";
    }
    
    if (sdpInfo.hasWarnings || !m_warnings.isEmpty()) {
        result += "=== 解析警告 ===\n";
        for (const QString& warning : sdpInfo.warnings) {
            result += QString("⚠️ %1\n").arg(warning);
        }
        for (const QString& warning : m_warnings) {
            result += QString("🔧 %1\n").arg(warning);
        }
        result += "\n";
    }
    
    return result;
}

QStringList SDPTranslator::getWarnings() const
{
    return m_warnings;
}

bool SDPTranslator::hasWarnings() const
{
    return !m_warnings.isEmpty();
}

QString SDPTranslator::translateSessionInfo(const SDPInfo& info)
{
    QString session;
    session += "=== 会话信息 ===\n";
    session += QString("会话名称: %1\n").arg(info.sessionName);
    session += QString("发起者: %1\n").arg(info.origin);
    
    if (!info.connectionAddr.isEmpty()) {
        // Parse connection address
        QStringList parts = info.connectionAddr.split(' ');
        if (parts.size() >= 3) {
            QString netType = parts[0];
            QString addrType = parts[1];
            QString address = parts[2];
            
            QString netTypeDesc = (netType == "IN") ? "互联网" : netType;
            QString addrTypeDesc = (addrType == "IP4") ? "IPv4" : 
                                  (addrType == "IP6") ? "IPv6" : addrType;
            
            session += QString("连接地址: %1 (%2 %3)\n").arg(address, netTypeDesc, addrTypeDesc);
        } else {
            session += QString("连接地址: %1\n").arg(info.connectionAddr);
        }
    }
    
    return session;
}

QString SDPTranslator::translateMediaStreams(const SDPInfo& info)
{
    QString media;
    media += "=== 媒体流信息 ===\n";
    
    if (info.mediaStreams.isEmpty()) {
        media += "❌ 未找到媒体流描述\n";
        return media;
    }
    
    for (int i = 0; i < info.mediaStreams.size(); ++i) {
        media += QString("--- 媒体流 %1 ---\n").arg(i + 1);
        media += translateSingleMedia(info.mediaStreams[i]);
        media += "\n";
    }
    
    return media;
}

QString SDPTranslator::translateSingleMedia(const SDPMediaDesc& media)
{
    QString result;
    
    // Media type
    QString mediaTypeDesc = (media.mediaType == "video") ? "视频" :
                           (media.mediaType == "audio") ? "音频" : media.mediaType;
    result += QString("媒体类型: %1\n").arg(mediaTypeDesc);
    
    // Payload type
    result += QString("载荷类型: %1\n").arg(media.payloadType);
    
    // Codec information
    bool isH265 = media.codec.toUpper().contains("H265") || media.codec.toUpper().contains("HEVC");
    bool isH264 = media.codec.toUpper().contains("H264") || media.codec.toUpper().contains("AVC");

    if (!media.codec.isEmpty()) {
        result += QString("编码格式: %1\n").arg(translateCodec(media.codec));
        result += QString("时钟频率: %1 Hz\n").arg(media.clockRate);
    }
    
    // H.264/H.265 specific parameters
    if (!media.profileLevelId.isEmpty()) {
        result += QString("配置档等级: %1\n").arg(translateProfileLevelId(media.profileLevelId));
    }
    
    // Decode SPS for deep semantics if available
    QString spsBase64;
    if (isH265 && media.attributes.contains("sprop-sps")) {
        spsBase64 = media.attributes["sprop-sps"];
    } else if (isH264 && !media.spropParameterSets.isEmpty()) {
        spsBase64 = media.spropParameterSets.split(',').first();
    }

    if (!spsBase64.isEmpty()) {
        QByteArray spsData = QByteArray::fromBase64(spsBase64.toUtf8());
        MediaStreamInfo deepInfo = NALUParser::parseSPS(spsData);
        if (deepInfo.width > 0) {
            result += QString("✨ SPS 深度解析:\n");
            result += QString("  • 物理分辨率: %1 x %2\n").arg(deepInfo.width).arg(deepInfo.height);
            result += QString("  • 配置档 (Profile): %1\n").arg(deepInfo.profile);
            result += QString("  • 等级 (Level): %1\n").arg(deepInfo.level);
            if (!deepInfo.extra.isEmpty()) {
                for (auto it = deepInfo.extra.begin(); it != deepInfo.extra.end(); ++it) {
                    result += QString("  • %1: %2\n").arg(it.key(), it.value());
                }
            }
        }
    }

    if (!media.spropParameterSets.isEmpty()) {
        result += QString("参数集 (Sprop): %1\n").arg(formatBytes(media.spropParameterSets));
    }

    // H.265 Specific Attributes Display
    if (isH265) {
        if (media.attributes.contains("sprop-vps")) result += QString("VPS 原始数据: %1\n").arg(formatBytes(media.attributes["sprop-vps"]));
        if (media.attributes.contains("sprop-sps")) result += QString("SPS 原始数据: %1\n").arg(formatBytes(media.attributes["sprop-sps"]));
        if (media.attributes.contains("sprop-pps")) result += QString("PPS 原始数据: %1\n").arg(formatBytes(media.attributes["sprop-pps"]));
    }
    
    // Media attributes
    if (!media.attributes.isEmpty()) {
        result += "媒体原始属性:\n";
        for (auto it = media.attributes.begin(); it != media.attributes.end(); ++it) {
            // Skip already processed HEVC fields to avoid redundancy
            if (it.key().startsWith("sprop-")) continue;
            result += QString("  • %1: %2\n").arg(translateAttribute(it.key(), it.value()).trimmed());
        }
    }
    
    return result;
}

QString SDPTranslator::translateCodec(const QString& codec)
{
    QString upperCodec = codec.toUpper();
    if (m_codecDict.contains(upperCodec)) {
        return m_codecDict[upperCodec];
    }
    
    // Common codec patterns
    if (upperCodec.contains("H264") || upperCodec.contains("AVC")) {
        return "H.264/AVC (高级视频编码)";
    } else if (upperCodec.contains("H265") || upperCodec.contains("HEVC")) {
        return "H.265/HEVC (高效视频编码)";
    } else if (upperCodec.contains("VP8")) {
        return "VP8 (Google 视频编码)";
    } else if (upperCodec.contains("VP9")) {
        return "VP9 (Google 下一代视频编码)";
    } else if (upperCodec.contains("AV1")) {
        return "AV1 (开源视频编码)";
    } else if (upperCodec.contains("PCMU") || upperCodec.contains("G711ULAW")) {
        return "G.711 μ-law (音频编码)";
    } else if (upperCodec.contains("PCMA") || upperCodec.contains("G711ALAW")) {
        return "G.711 A-law (音频编码)";
    } else if (upperCodec.contains("OPUS")) {
        return "Opus (现代音频编码)";
    } else if (upperCodec.contains("AAC")) {
        return "AAC (高级音频编码)";
    }
    
    return QString("%1 (未知编码格式)").arg(codec);
}

QString SDPTranslator::translateProfileLevelId(const QString& profileLevelId)
{
    if (profileLevelId.isEmpty()) {
        return "未指定";
    }
    
    // H.264 profile-level-id translation
    if (profileLevelId.length() == 6) {
        QString profileHex = profileLevelId.left(2);
        QString levelHex = profileLevelId.right(2);
        
        QString profileDesc;
        if (profileHex == "42") {
            profileDesc = "Baseline Profile";
        } else if (profileHex == "4D") {
            profileDesc = "Main Profile";
        } else if (profileHex == "58") {
            profileDesc = "Extended Profile";
        } else if (profileHex == "64") {
            profileDesc = "High Profile";
        } else if (profileHex == "6E") {
            profileDesc = "High 10 Profile";
        } else if (profileHex == "7A") {
            profileDesc = "High 4:2:2 Profile";
        } else if (profileHex == "F4") {
            profileDesc = "High 4:4:4 Predictive Profile";
        } else {
            profileDesc = QString("Profile 0x%1").arg(profileHex);
        }
        
        QString levelDesc;
        bool ok;
        int level = levelHex.toInt(&ok, 16);
        if (ok && level > 0) {
            levelDesc = QString("Level %1.%2").arg(level / 10).arg(level % 10);
        } else {
            levelDesc = QString("Level 0x%1").arg(levelHex);
        }
        
        return QString("%1, %2").arg(profileDesc, levelDesc);
    }
    
    return QString("%1 (自定义配置)").arg(profileLevelId);
}

QString SDPTranslator::translateTransportInfo(const QString& transport)
{
    if (transport == "RTP/AVP") {
        return "RTP/AVP (传统 RTP 传输)";
    } else if (transport == "RTP/AVPF") {
        return "RTP/AVPF (带反馈的 RTP 传输)";
    } else if (transport == "RTP/SAVP") {
        return "RTP/SAVP (安全 RTP 传输)";
    } else if (transport == "RTP/SAVPF") {
        return "RTP/SAVPF (安全带反馈的 RTP 传输)";
    }
    return transport;
}

QString SDPTranslator::translateAttribute(const QString& key, const QString& value)
{
    QString attrKey = key;
    if (attrKey.contains(':')) {
        attrKey = attrKey.split(':')[0];
    }
    
    if (m_attributeDict.contains(attrKey)) {
        return QString("%1: %2").arg(m_attributeDict[attrKey], value);
    }
    
    // Common attributes
    if (attrKey == "rtpmap") {
        return QString("RTP 载荷映射: %1").arg(value);
    } else if (attrKey == "fmtp") {
        return QString("格式参数: %1").arg(value);
    } else if (attrKey == "control") {
        return QString("控制地址: %1").arg(value);
    } else if (attrKey == "range") {
        return QString("播放范围: %1").arg(value);
    } else if (attrKey == "tool") {
        return QString("生成工具: %1").arg(value);
    }
    
    return QString("%1: %2").arg(key, value);
}

void SDPTranslator::initializeCodecDictionary()
{
    m_codecDict["H264"] = "H.264/AVC (高级视频编码)";
    m_codecDict["H265"] = "H.265/HEVC (高效视频编码)";
    m_codecDict["HEVC"] = "H.265/HEVC (高效视频编码)";
    m_codecDict["VP8"] = "VP8 (Google 视频编码)";
    m_codecDict["VP9"] = "VP9 (Google 下一代视频编码)";
    m_codecDict["AV1"] = "AV1 (开源视频编码)";
    m_codecDict["PCMU"] = "G.711 μ-law (音频编码)";
    m_codecDict["PCMA"] = "G.711 A-law (音频编码)";
    m_codecDict["OPUS"] = "Opus (现代音频编码)";
    m_codecDict["AAC"] = "AAC (高级音频编码)";
    m_codecDict["MPEG4"] = "MPEG-4 视频";
    m_codecDict["MP4V-ES"] = "MPEG-4 基本流视频";
    m_codecDict["MP4A-LATM"] = "MPEG-4 音频 (LATM 封装)";
    m_codecDict["L16"] = "PCM 16位线性音频";
    m_codecDict["L8"] = "PCM 8位线性音频";
    m_codecDict["G722"] = "G.722 宽带音频编码";
    m_codecDict["G726"] = "G.726 音频编码";
    m_codecDict["ILBC"] = "iLBC 互联网低码率音频编码";
}

void SDPTranslator::initializeProfileDictionary()
{
    // H.264 Profiles
    m_profileDict["42"] = "Baseline Profile (基础档)";
    m_profileDict["4D"] = "Main Profile (主要档)";
    m_profileDict["58"] = "Extended Profile (扩展档)";
    m_profileDict["64"] = "High Profile (高档)";
    m_profileDict["6E"] = "High 10 Profile (高档 10位)";
    m_profileDict["7A"] = "High 4:2:2 Profile (高档 4:2:2)";
    m_profileDict["F4"] = "High 4:4:4 Predictive Profile (高档 4:4:4 预测)";
    
    // Common levels
    m_profileDict["09"] = "Level 1.0";
    m_profileDict["0B"] = "Level 1.1";
    m_profileDict["0D"] = "Level 1.2";
    m_profileDict["0F"] = "Level 1.3";
    m_profileDict["11"] = "Level 2.0";
    m_profileDict["13"] = "Level 2.1";
    m_profileDict["15"] = "Level 2.2";
    m_profileDict["17"] = "Level 3.0";
    m_profileDict["1B"] = "Level 3.1";
    m_profileDict["1D"] = "Level 3.2";
    m_profileDict["1F"] = "Level 4.0";
}

void SDPTranslator::initializeAttributeDictionary()
{
    m_attributeDict["rtpmap"] = "RTP 载荷映射";
    m_attributeDict["fmtp"] = "格式参数";
    m_attributeDict["control"] = "控制地址";
    m_attributeDict["range"] = "播放范围";
    m_attributeDict["tool"] = "生成工具";
    m_attributeDict["type"] = "媒体类型";
    m_attributeDict["charset"] = "字符集";
    m_attributeDict["lang"] = "语言";
    m_attributeDict["framerate"] = "帧率";
    m_attributeDict["quality"] = "质量";
    m_attributeDict["orientation"] = "方向";
}

QString SDPTranslator::formatBytes(const QString& base64Data)
{
    if (base64Data.length() > 50) {
        return QString("%1... (长度: %2 字符)").arg(base64Data.left(50), QString::number(base64Data.length()));
    }
    return base64Data;
}

QString SDPTranslator::getCodecDescription(const QString& codec)
{
    return translateCodec(codec);
}

QString SDPTranslator::getProfileDescription(const QString& codec, const QString& profileLevelId)
{
    if (codec.toUpper().contains("H264")) {
        return translateProfileLevelId(profileLevelId);
    }
    return profileLevelId;
}

} // namespace nccs
