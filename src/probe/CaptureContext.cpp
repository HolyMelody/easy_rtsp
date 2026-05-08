#include "CaptureContext.h"
#include "ProbeControlCenter.h"
#include <QDir>
#include <QCoreApplication>
#include <QDateTime>
#include <QtEndian>
#include <QJsonDocument>

extern "C" {
#include <libavcodec/avcodec.h>
}

namespace probe {

CaptureContext::CaptureContext(const QString& url, QObject* parent)
    : QObject(parent), m_url(url), m_tshark(new nccs::TSharkProcess(this)) {
    connect(m_tshark, &nccs::TSharkProcess::packetReceived, this, &CaptureContext::onPacketReceived);
    connect(m_tshark, &nccs::TSharkProcess::packetsReceivedBatch, this, [this](const QVector<nccs::TSharkPacket>& batch) {
        for (const auto& pkt : batch) {
            onPacketReceived(pkt);
        }
    });

    connect(m_tshark, &nccs::TSharkProcess::errorOccurred, this, [this](const QString& err) {
        qWarning() << "[CaptureContext] TShark error:" << err;
    });
    m_latencyBuckets.resize(6);
    m_latencyBuckets.fill(0);
}

CaptureContext::~CaptureContext() {
    stop();
}

bool CaptureContext::start(const QString& interfaceName) {
    QString timestamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz");
    m_baseFilePath = QDir(QCoreApplication::applicationDirPath()).filePath(QString("capture_%1").arg(timestamp));
    
    // 初始化索引器
    if (!m_indexer.open(m_baseFilePath)) {
        qWarning() << "Failed to open PacketIndexer at" << m_baseFilePath;
    }

    return m_tshark->startLiveCapture(interfaceName, "", m_baseFilePath + ".pcap");
}

void CaptureContext::setPushLoadFactor(int factor) {
    m_pushLoadFactor = factor;
}

void CaptureContext::stop() {
    m_tshark->stopCapture();
    m_indexer.close();
}

QByteArray CaptureContext::getPacketDetail(quint64 frameId) {
    return m_indexer.getPacketDetail(frameId);
}

protocol::ProbeSummary CaptureContext::currentSummary() {
    protocol::ProbeSummary summary;
    summary.pps = static_cast<double>(m_packetCount);
    summary.bps = static_cast<double>(m_byteCount * 8);
    
    double totalJitter = 0;
    uint64_t totalLost = 0;
    uint64_t totalRtpPackets = 0;
    int activeSsrcs = 0;

    for (auto it = m_ssrcStats.begin(); it != m_ssrcStats.end(); ++it) {
        totalJitter += it.value().currentJitter;
        totalLost += it.value().lostPackets;
        totalRtpPackets += it.value().totalPackets;
        activeSsrcs++;
    }

    summary.jitter = activeSsrcs > 0 ? (totalJitter / activeSsrcs) : 0.0;
    summary.loss_rate = totalRtpPackets > 0 ? (static_cast<double>(totalLost) / (totalRtpPackets + totalLost) * 100.0) : 0.0;
    summary.rtt_ms = m_globalRtt;

    // Diagnosis rules
    m_activeAnomalies.clear();
    qint64 now = QDateTime::currentMSecsSinceEpoch();

    if (m_playReceived && (m_lastRtpTime < m_lastPlayTime)) {
        if (now - m_lastPlayTime > 5000) {
            m_activeAnomalies.append({"Error", "NAT/防火墙拦截", 
                "已收到 PLAY 响应但超过 5 秒未收到 RTP 数据包。", 
                "建议：检查服务端是否支持 UDP 穿透，或尝试在 Setup 时强制使用 TCP 传输模式。"});
        }
    }

    if (m_maxGopMs > 10000) {
        m_activeAnomalies.append({"Warning", "GOP 结构异常", 
            QString("检测到 GOP 长度超过 %.1f 秒，这会严重影响秒开体验。").arg(m_maxGopMs / 1000.0), 
            "建议：调整编码器配置，将 I 帧间隔固定在 2-4 秒之间。"});
    }

    // Reset periodic counters
    m_packetCount = 0;
    m_byteCount = 0;

    return summary;
}

void CaptureContext::onPacketReceived(const nccs::TSharkPacket& packet) {
    if (packet.frameNumber <= 0) return; // Ignore invalid frames

    m_packetCount++;
    m_byteCount += packet.rawDetails.size(); // approximate byte count from raw details

    if (packet.protocol.contains("RTP", Qt::CaseInsensitive)) {
        m_lastRtpTime = QDateTime::currentMSecsSinceEpoch();
        if (packet.hasRtp && packet.rtpSsrc != 0) {
            auto& stats = m_ssrcStats[packet.rtpSsrc];
            stats.totalPackets++;
            if (packet.isLoss) stats.lostPackets++;
            
            m_jitterCalculators[packet.rtpSsrc].update(packet.rtpTimestamp, static_cast<uint64_t>(packet.relativeTime * 1000.0));
            double jitter = m_jitterCalculators[packet.rtpSsrc].getJitterMs();
            stats.currentJitter = jitter;

            // Update latency buckets based on jitter/delta as a proxy for network delay distribution
            if (jitter < 10) m_latencyBuckets[0]++;
            else if (jitter < 20) m_latencyBuckets[1]++;
            else if (jitter < 50) m_latencyBuckets[2]++;
            else if (jitter < 100) m_latencyBuckets[3]++;
            else if (jitter < 200) m_latencyBuckets[4]++;
            else m_latencyBuckets[5]++;

            if (packet.rawDetails.contains("rtp_payload")) {
                QByteArray rtpPayload = QByteArray::fromHex(packet.rawDetails.value("rtp_payload").toString().toUtf8());
                nccs::NALUInfo nalu;
                if (m_isH265) {
                    nalu = m_naluParser.parseH265(reinterpret_cast<const uint8_t*>(rtpPayload.constData()), rtpPayload.size(), false, 0);
                } else {
                    nalu = m_naluParser.parseH264(reinterpret_cast<const uint8_t*>(rtpPayload.constData()), rtpPayload.size(), false, 0);
                }
                
                // Physical Diagnosis: SPS/PPS/VPS Fingerprint & Semantic Analysis
                if (nalu.type == nccs::NALUType::VPS) {
                    m_lastVps = nalu.payload;
                    if (!m_lastSps.isEmpty() && !m_lastPps.isEmpty()) {
                        analyzeSpsPpsH265(m_lastVps, m_lastSps, m_lastPps);
                    }
                } else if (nalu.type == nccs::NALUType::SPS) {
                    m_lastSps = nalu.payload;
                    if (m_isH265) {
                        if (!m_lastPps.isEmpty()) {
                            analyzeSpsPpsH265(m_lastVps, m_lastSps, m_lastPps);
                        }
                    } else {
                        if (!m_lastPps.isEmpty()) {
                            analyzeSpsPps(m_lastSps, m_lastPps);
                            ProbeControlCenter* center = qobject_cast<ProbeControlCenter*>(parent());
                            if (center) center->pushMediaInfo(this, m_lastSps, m_lastPps);
                        }
                    }
                } else if (nalu.type == nccs::NALUType::PPS) {
                    m_lastPps = nalu.payload;
                    if (m_isH265) {
                        if (!m_lastSps.isEmpty()) {
                            analyzeSpsPpsH265(m_lastVps, m_lastSps, m_lastPps);
                        }
                    } else {
                        if (!m_lastSps.isEmpty()) {
                            analyzeSpsPps(m_lastSps, m_lastPps);
                            ProbeControlCenter* center = qobject_cast<ProbeControlCenter*>(parent());
                            if (center) center->pushMediaInfo(this, m_lastSps, m_lastPps);
                        }
                    }
                } else if (nalu.type == nccs::NALUType::IDR) {
                    qint64 now = QDateTime::currentMSecsSinceEpoch();
                    if (m_lastIFrameTime > 0) {
                        m_maxGopMs = qMax(m_maxGopMs, static_cast<double>(now - m_lastIFrameTime));
                    }
                    m_lastIFrameTime = now;
                }
            }
        }
    } else if (packet.protocol.contains("RTSP", Qt::CaseInsensitive)) {
        if (packet.info.contains("401 Unauthorized")) {
            m_activeAnomalies.append({"Error", "认证失败", 
                "服务器返回 401 Unauthorized，鉴权令牌无效或已过期。", 
                "建议：检查 RTSP URL 中的用户名密码，或确认服务器支持的鉴权方式（Digest/Basic）。"});
        } else if (packet.info.contains("200 OK") && packet.info.contains("PLAY")) {
            m_playReceived = true;
            m_lastPlayTime = QDateTime::currentMSecsSinceEpoch();
        }
        checkMulticastAnomaly(packet.info);
        detectCodecFromRtsp(packet);
    }

    m_recentPackets.append(packet);
    if (m_recentPackets.size() > 15) m_recentPackets.removeFirst();

    // 存储报文详情到高性能磁盘系统
    // 智能裁剪：Hex字段(含冒号分隔符)保留更多数据以便前端展示，文本字段保持短限制
    auto slimValue = [](const QString& str) -> QString {
        bool isHexField = str.contains(':') && (str.length() < 1 || QString(str[0]).toUpper() >= '0' && QString(str[0]).toUpper() <= 'F');
        // Hex 字段：保留 2048 字符 (~680 字节原始数据，足够展示完整 RTP/RTCP 包)
        // 文本字段：保留 512 字符
        int limit = isHexField ? 2048 : 512;
        if (str.length() > limit) {
            int omittedBytes = isHexField ? (str.length() - limit) / 3 : str.length() - limit;
            return str.left(limit) + "... [Omitted " + QString::number(omittedBytes) + " bytes]";
        }
        return str;
    };

    QJsonObject slimDetails = packet.rawDetails;
    auto keys = slimDetails.keys();
    for (const QString& key : keys) {
        QJsonValue val = slimDetails.value(key);
        if (val.isString()) {
            QString str = val.toString();
            if (str.length() > 512) {
                slimDetails.insert(key, slimValue(str));
            }
        } else if (val.isObject()) {
            // 递归处理嵌套对象 (如 data 节点下的字段)
            QJsonObject subObj = val.toObject();
            auto subKeys = subObj.keys();
            bool modified = false;
            for (const QString& sk : subKeys) {
                if (subObj.value(sk).isString() && subObj.value(sk).toString().length() > 512) {
                    QString s = subObj.value(sk).toString();
                    subObj.insert(sk, slimValue(s));
                    modified = true;
                }
            }
            if (modified) slimDetails.insert(key, subObj);
        }
    }

    QJsonDocument doc(slimDetails);
    if (!doc.isNull()) {
        m_indexer.appendPacket(static_cast<quint64>(packet.frameNumber), doc.toJson(QJsonDocument::Compact));
    }

    // 通知 ControlCenter 广播给所有 Hub 客户端
    m_skipCounter++;
    
    // 获取当前负载状态 (通过 parent Center 统计或本地队列深度)
    // 简化实现：根据负载因子切换模式
    if (m_pushLoadFactor > 90) {
        m_currentMode = PushMode::Sampling;  // Never fully suppress PACKET_INDEX
    } else if (m_pushLoadFactor > 70) {
        m_currentMode = PushMode::Sampling;
    } else {
        m_currentMode = PushMode::Full;
    }

    // 执行采样
    bool shouldPush = true;
    if (m_currentMode == PushMode::Sampling) {
        // 采样模式：每 5 个包推 1 个，除非是关键包 (RTSP/RTCP/I帧)
        bool isCritical = packet.protocol.contains("RTSP", Qt::CaseInsensitive) || 
                          packet.protocol.contains("RTCP", Qt::CaseInsensitive) ||
                          packet.protocol.contains("RTP", Qt::CaseInsensitive);
        if (!isCritical && (m_skipCounter % 5 != 0)) {
            shouldPush = false;
        }
    }

    if (!shouldPush) return;

    // 构造并推送实时 PacketIndex
    protocol::PacketIndex idx;
    idx.frame_id = static_cast<uint64_t>(packet.frameNumber);
    idx.timestamp = packet.relativeTime;
    
    // 安全拷贝 protocol 字段
    QByteArray protoData = packet.protocol.toUtf8();
    memset(idx.protocol, 0, sizeof(idx.protocol));
    memcpy(idx.protocol, protoData.constData(), qMin(protoData.size(), static_cast<qsizetype>(sizeof(idx.protocol) - 1)));

    // 核心优化：如果后端已经识别出 RTP，在索引层也体现出来，避免前端盲推
    if (packet.hasRtp && QString(idx.protocol) == "UDP") {
        QByteArray rtpTag = "RTP";
        memcpy(idx.protocol, rtpTag.constData(), 3);
        idx.protocol[3] = 0;
    }

    // [Sprint 4] 传递报文状态位
    idx.status = 0;
    if (packet.isLoss) idx.status = 1;
    else if (packet.isDisorder) idx.status = 2;
    
    idx.rtp_seq = static_cast<uint16_t>(packet.rtpSeq);

    // 安全拷贝 info 字段
    QByteArray infoData = packet.info.toUtf8();
    memset(idx.info, 0, sizeof(idx.info));
    memcpy(idx.info, infoData.constData(), qMin(infoData.size(), static_cast<qsizetype>(sizeof(idx.info) - 1)));

    // 通知 ControlCenter 广播给所有 Hub 客户端
    ProbeControlCenter* center = qobject_cast<ProbeControlCenter*>(parent());
    if (center) {
        center->broadcastPacketIndex(idx, packet.source, packet.destination, packet.length);
    }
}

void CaptureContext::analyzeSpsPps(const QByteArray& sps, const QByteArray& pps) {
    if (sps.isEmpty()) return;
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!codec) return;
    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    if (!ctx) return;

    QByteArray extradata;
    const char startCode[] = {0, 0, 0, 1};
    extradata.append(startCode, 4);
    extradata.append(sps);
    if (!pps.isEmpty()) {
        extradata.append(startCode, 4);
        extradata.append(pps);
    }

    ctx->extradata = (uint8_t*)av_mallocz(extradata.size() + AV_INPUT_BUFFER_PADDING_SIZE);
    memcpy(ctx->extradata, extradata.constData(), extradata.size());
    ctx->extradata_size = extradata.size();

    if (avcodec_open2(ctx, codec, nullptr) >= 0) {
        qInfo() << "[FFmpeg] [" << m_url << "] H.264 Profile:" << ctx->profile 
                << "Resolution:" << ctx->width << "x" << ctx->height;
    }
    avcodec_free_context(&ctx);
}

void CaptureContext::analyzeSpsPpsH265(const QByteArray& vps, const QByteArray& sps, const QByteArray& pps) {
    if (sps.isEmpty()) return;
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_HEVC);
    if (!codec) return;
    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    if (!ctx) return;

    QByteArray extradata;
    const char startCode[] = {0, 0, 0, 1};
    if (!vps.isEmpty()) { extradata.append(startCode, 4); extradata.append(vps); }
    extradata.append(startCode, 4);
    extradata.append(sps);
    if (!pps.isEmpty()) { extradata.append(startCode, 4); extradata.append(pps); }

    ctx->extradata = (uint8_t*)av_mallocz(extradata.size() + AV_INPUT_BUFFER_PADDING_SIZE);
    memcpy(ctx->extradata, extradata.constData(), extradata.size());
    ctx->extradata_size = extradata.size();

    if (avcodec_open2(ctx, codec, nullptr) >= 0) {
        qInfo() << "[FFmpeg] [" << m_url << "] H.265 Profile:" << ctx->profile 
                << "Resolution:" << ctx->width << "x" << ctx->height;
    }
    avcodec_free_context(&ctx);
}

void CaptureContext::detectCodecFromRtsp(const nccs::TSharkPacket& packet) {
    // Auto-detect H.265 from SDP in RTSP DESCRIBE response
    if (m_isH265) return; // Already detected
    
    // Check rawDetails for H265/HEVC in rtpmap
    if (packet.rawDetails.contains("rtpmap")) {
        QString rtpmap = packet.rawDetails.value("rtpmap").toString();
        if (rtpmap.contains("H265", Qt::CaseInsensitive) || rtpmap.contains("HEVC", Qt::CaseInsensitive)) {
            m_isH265 = true;
            qInfo() << "[CaptureContext] Auto-detected H.265/HEVC codec from SDP";
        }
    }
    
    // Also check info field for H265
    if (packet.info.contains("H265", Qt::CaseInsensitive) || packet.info.contains("HEVC", Qt::CaseInsensitive)) {
        m_isH265 = true;
        qInfo() << "[CaptureContext] Auto-detected H.265/HEVC codec from RTSP info";
    }
    
    // Check rawDetails for sdp-related fields
    auto keys = packet.rawDetails.keys();
    for (const QString& key : keys) {
        QString val;
        QJsonValue jv = packet.rawDetails.value(key);
        if (jv.isString()) val = jv.toString();
        else if (jv.isObject()) val = QJsonDocument(jv.toObject()).toJson(QJsonDocument::Compact);
        if (val.contains("H265", Qt::CaseInsensitive) || val.contains("HEVC", Qt::CaseInsensitive)) {
            m_isH265 = true;
            qInfo() << "[CaptureContext] Auto-detected H.265/HEVC from field:" << key;
            break;
        }
    }
}

void CaptureContext::checkMulticastAnomaly(const QString& info) {
    if (info.contains("SETUP", Qt::CaseInsensitive) && info.contains("multicast", Qt::CaseInsensitive)) {
        m_activeAnomalies.append({"Warning", "检测到多播协商", 
            "RTSP 客户端或服务器正在尝试通过多播 (Multicast) 传输流。", 
            "建议：若当前网络环境（如公网或未配置 IGMP 的局域网）不支持多播，请在客户端强制选择单播 (Unicast) 模式。"});
    }
}

} // namespace probe
