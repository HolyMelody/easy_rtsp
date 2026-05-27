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

namespace {
constexpr qint64 kMaxSsrcStateAgeMs = 60 * 1000;
constexpr int kMaxActiveAnomalies = 32;
}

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
    
    // 鍒濆鍖栫储寮曞櫒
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
            m_activeAnomalies.append({"Error", "NAT/firewall RTP blocked",
                "PLAY response was received, but no RTP packets arrived within 5 seconds.",
                "Check UDP traversal support or force TCP transport in SETUP."});
        }
    }

    if (m_maxGopMs > 10000) {
        m_activeAnomalies.append({"Warning", "Abnormal GOP structure",
            QString("Detected GOP length above %1 seconds, which can delay stream startup.").arg(m_maxGopMs / 1000.0, 0, 'f', 1),
            "Tune encoder settings and keep IDR interval around 2-4 seconds."});
    }

    // Reset periodic counters
    m_packetCount = 0;
    m_byteCount = 0;

    for (auto it = m_ssrcStats.begin(); it != m_ssrcStats.end(); ) {
        if (it.value().lastSeenMs > 0 && now - it.value().lastSeenMs > kMaxSsrcStateAgeMs) {
            m_jitterCalculators.remove(it.key());
            it = m_ssrcStats.erase(it);
        } else {
            ++it;
        }
    }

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
            stats.lastSeenMs = QDateTime::currentMSecsSinceEpoch();
            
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

            if (!packet.rtpPayloadHex.isEmpty()) {
                QByteArray rtpPayload = QByteArray::fromHex(packet.rtpPayloadHex.toUtf8().replace(":", ""));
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
            m_activeAnomalies.append({"Error", "Authentication failed",
                "Server returned 401 Unauthorized. Credentials may be invalid or expired.",
                "Check the RTSP URL username/password and supported auth mode."});
            if (m_activeAnomalies.size() > kMaxActiveAnomalies) m_activeAnomalies.removeFirst();
        } else if (packet.info.contains("200 OK") && packet.info.contains("PLAY")) {
            m_playReceived = true;
            m_lastPlayTime = QDateTime::currentMSecsSinceEpoch();
        }
        checkMulticastAnomaly(packet.info);
        detectCodecFromRtsp(packet);
    }

    m_recentPackets.append(packet);
    if (m_recentPackets.size() > 15) m_recentPackets.removeFirst();

    // 瀛樺偍鎶ユ枃璇︽儏鍒伴珮鎬ц兘纾佺洏绯荤粺
    // 鏅鸿兘瑁佸壀锛欻ex瀛楁(鍚啋鍙峰垎闅旂)淇濈暀鏇村鏁版嵁浠ヤ究鍓嶇灞曠ず锛屾枃鏈瓧娈典繚鎸佺煭闄愬埗
    // Build minimal JSON for disk storage (rawDetails is stripped in pipeline)
    {
        QJsonObject detail;
        detail["frame"] = packet.frameNumber;
        detail["time"] = packet.relativeTime;
        detail["protocol"] = packet.protocol;
        detail["src"] = packet.source;
        detail["dst"] = packet.destination;
        detail["len"] = static_cast<int>(packet.length);
        detail["info"] = packet.info;
        if (packet.hasRtp) {
            detail["rtp_seq"] = static_cast<int>(packet.rtpSeq);
            detail["rtp_ssrc"] = QString::number(packet.rtpSsrc, 16);
            detail["rtp_ts"] = static_cast<double>(packet.rtpTimestamp);
        }
        if (packet.isLoss) detail["loss"] = true;
        if (packet.isDisorder) detail["disorder"] = true;
        if (!packet.rtpPayloadHex.isEmpty()) {
            detail["rtp_payload"] = packet.rtpPayloadHex.left(4096);
        }

        QJsonDocument doc(detail);
        m_indexer.appendPacket(static_cast<quint64>(packet.frameNumber), doc.toJson(QJsonDocument::Compact));
    }

    // Track packet push sampling.
    m_skipCounter++;
    
    // 鑾峰彇褰撳墠璐熻浇鐘舵€?(閫氳繃 parent Center 缁熻鎴栨湰鍦伴槦鍒楁繁搴?
    // 绠€鍖栧疄鐜帮細鏍规嵁璐熻浇鍥犲瓙鍒囨崲妯″紡
    if (m_pushLoadFactor > 90) {
        m_currentMode = PushMode::Sampling;  // Never fully suppress PACKET_INDEX
    } else if (m_pushLoadFactor > 70) {
        m_currentMode = PushMode::Sampling;
    } else {
        m_currentMode = PushMode::Full;
    }

    // 鎵ц閲囨牱
    bool shouldPush = true;
    if (m_currentMode == PushMode::Sampling) {
        // 閲囨牱妯″紡锛氭瘡 5 涓寘鎺?1 涓紝闄ら潪鏄叧閿寘 (RTSP/RTCP/I甯?
        bool isCritical = packet.protocol.contains("RTSP", Qt::CaseInsensitive) || 
                          packet.protocol.contains("RTCP", Qt::CaseInsensitive) ||
                          packet.protocol.contains("RTP", Qt::CaseInsensitive);
        if (!isCritical && (m_skipCounter % 5 != 0)) {
            shouldPush = false;
        }
    }

    if (!shouldPush) return;

    // 鏋勯€犲苟鎺ㄩ€佸疄鏃?PacketIndex
    protocol::PacketIndex idx;
    idx.frame_id = static_cast<uint64_t>(packet.frameNumber);
    idx.timestamp = packet.relativeTime;
    
    // 瀹夊叏鎷疯礉 protocol 瀛楁
    QByteArray protoData = packet.protocol.toUtf8();
    memset(idx.protocol, 0, sizeof(idx.protocol));
    memcpy(idx.protocol, protoData.constData(), qMin(protoData.size(), static_cast<qsizetype>(sizeof(idx.protocol) - 1)));

    // Preserve RTP in the index when the parser has already detected it.
    if (packet.hasRtp && QString(idx.protocol) == "UDP") {
        QByteArray rtpTag = "RTP";
        memcpy(idx.protocol, rtpTag.constData(), 3);
        idx.protocol[3] = 0;
    }

    // [Sprint 4] 浼犻€掓姤鏂囩姸鎬佷綅
    idx.status = 0;
    if (packet.isLoss) idx.status = 1;
    else if (packet.isDisorder) idx.status = 2;
    
    idx.rtp_seq = static_cast<uint16_t>(packet.rtpSeq);

    // 瀹夊叏鎷疯礉 info 瀛楁
    QByteArray infoData = packet.info.toUtf8();
    memset(idx.info, 0, sizeof(idx.info));
    memcpy(idx.info, infoData.constData(), qMin(infoData.size(), static_cast<qsizetype>(sizeof(idx.info) - 1)));

    // Notify ControlCenter to broadcast the packet index.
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
    // Auto-detect H.265 from protocol or info field (rawDetails is stripped in pipeline)
    if (m_isH265) return; // Already detected

    if (packet.protocol.contains("H265", Qt::CaseInsensitive) ||
        packet.protocol.contains("HEVC", Qt::CaseInsensitive) ||
        packet.info.contains("H265", Qt::CaseInsensitive) ||
        packet.info.contains("HEVC", Qt::CaseInsensitive)) {
        m_isH265 = true;
        qInfo() << "[CaptureContext] Auto-detected H.265/HEVC codec";
    }
}

void CaptureContext::checkMulticastAnomaly(const QString& info) {
    if (info.contains("SETUP", Qt::CaseInsensitive) && info.contains("multicast", Qt::CaseInsensitive)) {
        m_activeAnomalies.append({"Warning", "Multicast transport negotiated",
            "The RTSP client or server is attempting multicast stream transport.",
            "Use unicast transport if the current network does not support multicast or IGMP."});
        if (m_activeAnomalies.size() > kMaxActiveAnomalies) m_activeAnomalies.removeFirst();
    }
}

} // namespace probe
