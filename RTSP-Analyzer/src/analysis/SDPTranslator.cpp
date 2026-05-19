#include "SDPTranslator.h"
#include "analysis/NALUParser.h"
#include <QDebug>

namespace nccs {

SDPTranslator::SDPTranslator()
{
    initializeCodecDictionary();
    initializeProfileDictionary();
    initializeAttributeDictionary();
}

QString SDPTranslator::translate(const SDPInfo& sdpInfo)
{
    QString result;
    
    result += translateSessionInfo(sdpInfo);
    result += translateMediaStreams(sdpInfo);
    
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
    QString result;
    
    result += QString::fromUtf8("=== SDP 会话信息 ===\n");
    
    if (!info.sessionName.isEmpty()) {
        result += QString::fromUtf8("会话名称: %1\n").arg(info.sessionName);
    }
    if (!info.origin.isEmpty()) {
        result += QString::fromUtf8("来源: %1\n").arg(info.origin);
    }
    if (!info.connectionAddr.isEmpty()) {
        result += QString::fromUtf8("连接地址: %1\n").arg(info.connectionAddr);
    }
    if (!info.sessionInfo.isEmpty()) {
        result += QString::fromUtf8("会话描述: %1\n").arg(info.sessionInfo);
    }
    
    return result;
}

QString SDPTranslator::translateMediaStreams(const SDPInfo& info)
{
    QString result;
    
    result += QString::fromUtf8("\n=== 媒体流 (%1) ===\n").arg(info.mediaStreams.size());
    
    for (int i = 0; i < info.mediaStreams.size(); ++i) {
        result += QString::fromUtf8("\n--- 流 %1 ---\n").arg(i + 1);
        result += translateSingleMedia(info.mediaStreams[i]);
    }
    
    return result;
}

QString SDPTranslator::translateSingleMedia(const SDPMediaDesc& media)
{
    QString result;
    
    // Media type and transport
    result += QString::fromUtf8("媒体类型: %1\n").arg(media.mediaType);
    result += QString::fromUtf8("传输协议: %1\n").arg(translateTransportInfo(media.transport));
    result += QString::fromUtf8("负载类型: %1\n").arg(media.payloadType);
    
    // Codec
    if (!media.codec.isEmpty()) {
        result += QString::fromUtf8("编码格式: %1\n").arg(translateCodec(media.codec));
    }
    
    // Clock rate
    if (media.clockRate > 0) {
        result += QString::fromUtf8("时钟频率: %1 Hz\n").arg(media.clockRate);
    }
    
    // Profile Level ID
    if (!media.profileLevelId.isEmpty()) {
        result += QString::fromUtf8("配置档位: %1\n").arg(translateProfileLevelId(media.profileLevelId));
    }
    
    // Port
    if (media.port > 0) {
        result += QString::fromUtf8("端口: %1\n").arg(media.port);
    }
    
    // Control / declaration separation
    if (!media.controlUrl.isEmpty()) {
        result += QString::fromUtf8("控制声明: %1\n").arg(media.controlUrl);
    }

    if (!media.spropParameterSets.isEmpty() || media.attributes.contains("sprop-vps")
        || media.attributes.contains("sprop-sps") || media.attributes.contains("sprop-pps")) {
        result += QString::fromUtf8("参数集声明: SDP 声明参考，不能替代 in-band 命中\n");
    }

    // SPS/PPS deep analysis
    bool isH264 = media.codec.toUpper().contains("H264") || media.codec.toUpper().contains("AVC");
    bool isH265 = media.codec.toUpper().contains("H265") || media.codec.toUpper().contains("HEVC");
    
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
            result += QString::fromUtf8("✓ SPS 深度解析:\n");
            result += QString::fromUtf8("  · 物理分辨率: %1 x %2\n").arg(deepInfo.width).arg(deepInfo.height);
            result += QString::fromUtf8("  · 配置档 (Profile): %1\n").arg(deepInfo.profile);
            result += QString::fromUtf8("  · 等级 (Level): %1\n").arg(deepInfo.level);
            if (!deepInfo.extra.isEmpty()) {
                for (auto it = deepInfo.extra.begin(); it != deepInfo.extra.end(); ++it) {
                    result += QString::fromUtf8("  · %1: %2\n").arg(it.key(), it.value());
                }
            }
        }
    }

    if (!media.spropParameterSets.isEmpty()) {
        result += QString::fromUtf8("Sprop 声明值: %1\n").arg(formatBytes(media.spropParameterSets));
    }

    // H.265 Specific Attributes Display
    if (isH265) {
        if (media.attributes.contains("sprop-vps")) result += QString::fromUtf8("VPS 声明值: %1\n").arg(formatBytes(media.attributes["sprop-vps"]));
        if (media.attributes.contains("sprop-sps")) result += QString::fromUtf8("SPS 声明值: %1\n").arg(formatBytes(media.attributes["sprop-sps"]));
        if (media.attributes.contains("sprop-pps")) result += QString::fromUtf8("PPS 声明值: %1\n").arg(formatBytes(media.attributes["sprop-pps"]));
    }
    
    // Media attributes
    if (!media.attributes.isEmpty()) {
        result += QString::fromUtf8("媒体原始属性\n");
        for (auto it = media.attributes.begin(); it != media.attributes.end(); ++it) {
            // Skip already processed HEVC fields to avoid redundancy
            if (it.key().startsWith("sprop-")) continue;
            result += QString::fromUtf8("  · %1\n").arg(translateAttribute(it.key(), it.value()).trimmed());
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
        return QString::fromUtf8("H.264/AVC (高级视频编码)");
    } else if (upperCodec.contains("H265") || upperCodec.contains("HEVC")) {
        return QString::fromUtf8("H.265/HEVC (高效视频编码)");
    } else if (upperCodec.contains("VP8")) {
        return QString::fromUtf8("VP8 (Google 视频编码)");
    } else if (upperCodec.contains("VP9")) {
        return QString::fromUtf8("VP9 (Google 下一代视频编码)");
    } else if (upperCodec.contains("AV1")) {
        return QString::fromUtf8("AV1 (开源视频编码)");
    } else if (upperCodec.contains("PCMU") || upperCodec.contains("G711ULAW")) {
        return QString::fromUtf8("G.711 mu-law (音频编码)");
    } else if (upperCodec.contains("PCMA") || upperCodec.contains("G711ALAW")) {
        return QString::fromUtf8("G.711 A-law (音频编码)");
    } else if (upperCodec.contains("OPUS")) {
        return QString::fromUtf8("Opus (现代音频编码)");
    } else if (upperCodec.contains("AAC")) {
        return QString::fromUtf8("AAC (高级音频编码)");
    }
    
    return QString::fromUtf8("%1 (未知编码格式)").arg(codec);
}

QString SDPTranslator::translateProfileLevelId(const QString& profileLevelId)
{
    if (profileLevelId.isEmpty()) {
        return QString::fromUtf8("未指定");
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
    
    return QString::fromUtf8("%1 (自定义配置)").arg(profileLevelId);
}

QString SDPTranslator::translateTransportInfo(const QString& transport)
{
    if (transport == "RTP/AVP") {
        return QString::fromUtf8("RTP/AVP (传统 RTP 传输)");
    } else if (transport == "RTP/AVPF") {
        return QString::fromUtf8("RTP/AVPF (带反馈的 RTP 传输)");
    } else if (transport == "RTP/SAVP") {
        return QString::fromUtf8("RTP/SAVP (安全 RTP 传输)");
    } else if (transport == "RTP/SAVPF") {
        return QString::fromUtf8("RTP/SAVPF (安全带反馈的 RTP 传输)");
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
        return QString::fromUtf8("RTP 映射: %1").arg(value);
    } else if (attrKey == "fmtp") {
        return QString::fromUtf8("格式参数: %1").arg(value);
    } else if (attrKey == "control") {
        return QString::fromUtf8("控制地址: %1").arg(value);
    } else if (attrKey == "range") {
        return QString::fromUtf8("播放范围: %1").arg(value);
    } else if (attrKey == "tool") {
        return QString::fromUtf8("生成工具: %1").arg(value);
    }
    
    return QString("%1: %2").arg(key, value);
}

void SDPTranslator::initializeCodecDictionary()
{
    m_codecDict["H264"] = QString::fromUtf8("H.264/AVC (高级视频编码)");
    m_codecDict["H265"] = QString::fromUtf8("H.265/HEVC (高效视频编码)");
    m_codecDict["HEVC"] = QString::fromUtf8("H.265/HEVC (高效视频编码)");
    m_codecDict["VP8"] = QString::fromUtf8("VP8 (Google 视频编码)");
    m_codecDict["VP9"] = QString::fromUtf8("VP9 (Google 下一代视频编码)");
    m_codecDict["AV1"] = QString::fromUtf8("AV1 (开源视频编码)");
    m_codecDict["PCMU"] = QString::fromUtf8("G.711 mu-law (音频编码)");
    m_codecDict["PCMA"] = QString::fromUtf8("G.711 A-law (音频编码)");
    m_codecDict["OPUS"] = QString::fromUtf8("Opus (现代音频编码)");
    m_codecDict["AAC"] = QString::fromUtf8("AAC (高级音频编码)");
    m_codecDict["MPEG4"] = QString::fromUtf8("MPEG-4 视频");
    m_codecDict["MP4V-ES"] = QString::fromUtf8("MPEG-4 基本流视频");
    m_codecDict["MP4A-LATM"] = QString::fromUtf8("MPEG-4 音频 (LATM 封装)");
    m_codecDict["L16"] = QString::fromUtf8("PCM 16位线性音频");
    m_codecDict["L8"] = QString::fromUtf8("PCM 8位线性音频");
    m_codecDict["G722"] = QString::fromUtf8("G.722 宽带音频编码");
    m_codecDict["G726"] = QString::fromUtf8("G.726 音频编码");
    m_codecDict["ILBC"] = QString::fromUtf8("iLBC 互联网低码率音频编码");
}

void SDPTranslator::initializeProfileDictionary()
{
    // H.264 Profiles
    m_profileDict["42"] = QString::fromUtf8("Baseline Profile (基础档)");
    m_profileDict["4D"] = QString::fromUtf8("Main Profile (主要档)");
    m_profileDict["58"] = QString::fromUtf8("Extended Profile (扩展档)");
    m_profileDict["64"] = QString::fromUtf8("High Profile (高档)");
    m_profileDict["6E"] = QString::fromUtf8("High 10 Profile (高档 10位)");
    m_profileDict["7A"] = QString::fromUtf8("High 4:2:2 Profile (高档 4:2:2)");
    m_profileDict["F4"] = QString::fromUtf8("High 4:4:4 Predictive Profile (高档 4:4:4 预测)");
    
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
    m_attributeDict["rtpmap"] = QString::fromUtf8("RTP 映射");
    m_attributeDict["fmtp"] = QString::fromUtf8("格式参数");
    m_attributeDict["control"] = QString::fromUtf8("控制地址");
    m_attributeDict["range"] = QString::fromUtf8("播放范围");
    m_attributeDict["tool"] = QString::fromUtf8("生成工具");
    m_attributeDict["type"] = QString::fromUtf8("媒体类型");
    m_attributeDict["charset"] = QString::fromUtf8("字符集");
    m_attributeDict["lang"] = QString::fromUtf8("语言");
    m_attributeDict["framerate"] = QString::fromUtf8("帧率");
    m_attributeDict["quality"] = QString::fromUtf8("质量");
    m_attributeDict["orientation"] = QString::fromUtf8("方向");
}

QString SDPTranslator::formatBytes(const QString& base64Data)
{
    if (base64Data.length() > 50) {
        return QString::fromUtf8("%1... (长度: %2 字符)").arg(base64Data.left(50), QString::number(base64Data.length()));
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
