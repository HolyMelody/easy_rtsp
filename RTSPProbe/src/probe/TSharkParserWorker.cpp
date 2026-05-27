#include "TSharkParserWorker.h"
#include "engine/NALUParser.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QDebug>
#include <QDateTime>

namespace nccs {

TSharkParserWorker::TSharkParserWorker(QObject* parent) : QObject(parent) {}

void TSharkParserWorker::processData(const QByteArray& data) {
    if (data.isEmpty()) {
        return;
    }

    if (m_lineBuffer.size() + data.size() > MAX_LINE_BUFFER) {
        qWarning() << "[TSharkParserWorker] Line buffer overflow, dropping buffered partial data";
        m_lineBuffer.clear();
    }
    m_lineBuffer.append(data);

    // --- [NEW] 娴佷腑鏂秴鏃舵鏌?---
    static qint64 lastCheckTime = 0;
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastCheckTime > 500) {
        lastCheckTime = now;
        for (auto it = m_rtpStates.begin(); it != m_rtpStates.end(); ++it) {
            // 濡傛灉 1s 娌℃敹鍒板寘锛屼笖涔嬪墠鏄椿璺冪殑
            if (it.value().initialized && (now - it.value().lastActiveTime > 1000)) {
                TSharkPacket timeoutPkt;
                timeoutPkt.frameNumber = -1;
                timeoutPkt.protocol = "RTP";
                timeoutPkt.isLoss = true;
                timeoutPkt.info = QString("[TIMEOUT] SSRC %1 active stream lost").arg(QString::number(it.key(), 16));
                emit packetParsed(timeoutPkt);
                it.value().initialized = false;
            }
        }
        while (m_rtpStates.size() > MAX_RTP_FLOWS) {
            auto it = m_rtpStates.begin();
            m_rtpStates.erase(it);
        }
    }
    // -------------------------

    // EK format is LINE-BASED. Each line is a separate JSON object.
    while (m_lineBuffer.contains('\n')) {
        int newlineIdx = m_lineBuffer.indexOf('\n');
        QByteArray line = m_lineBuffer.left(newlineIdx).trimmed();
        m_lineBuffer.remove(0, newlineIdx + 1);

        if (line.isEmpty() || line == "[" || line == "]" || line == ",") continue;

        // Skip TShark metadata lines (index lines in EK format)
        if (line.contains("\"index\"") && !line.contains("\"layers\"")) continue;

        QJsonParseError parseError{};
        QJsonDocument doc = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error == QJsonParseError::NoError && doc.isObject()) {
            TSharkPacket pkt = parseSingleJsonObj(doc.object());
            if (pkt.frameNumber > 0) {
                emit packetParsed(pkt);
            }
        }
    }

    if (m_lineBuffer.size() > MAX_LINE_BUFFER) {
        qWarning() << "[TSharkParserWorker] Partial line exceeded limit, resetting buffer";
        m_lineBuffer.clear();
    }
}

void TSharkParserWorker::reset() {
    m_lineBuffer.clear();
    m_rtpStates.clear();
    m_braceDepth = 0;
    m_objectStart = -1;
}

TSharkPacket TSharkParserWorker::parseSingleJsonObj(const QJsonObject& obj) {
    TSharkPacket pkt;
    pkt.frameNumber = -1;

    QJsonObject layers = obj;
    if (obj.contains("layers")) {
        layers = obj.value("layers").toObject();
    }

    auto getFirst = [](const QJsonValue& val) -> QString {
        if (val.isArray()) return val.toArray().first().toString();
        return val.toString();
    };

    // TShark 4.x EK format: fields are nested under protocol objects
    // e.g. layers = { "frame": { "frame_frame_number": "1", ... }, "ip": { "ip_ip_src": "192.168.2.241", ... }, ... }
    // We need to look inside each protocol sub-object for the double-prefixed keys.

    // Helper: find a field value by searching all protocol sub-objects
    // Tries double-prefixed key first, then single-prefix as fallback
    auto findField = [&](const QString& protocolKey, const QString& doubleKey, const QString& singleKey) -> QString {
        // Try nested: layers.protocolKey.doubleKey
        if (layers.contains(protocolKey)) {
            QJsonObject protoObj = layers.value(protocolKey).toObject();
            if (protoObj.contains(doubleKey)) return getFirst(protoObj.value(doubleKey));
            if (protoObj.contains(singleKey)) return getFirst(protoObj.value(singleKey));
        }
        // Try flat: layers.doubleKey or layers.singleKey (older TShark versions)
        if (layers.contains(doubleKey)) return getFirst(layers.value(doubleKey));
        if (layers.contains(singleKey)) return getFirst(layers.value(singleKey));
        return QString();
    };

    // Frame fields
    pkt.frameNumber = findField("frame", "frame_frame_number", "frame_number").toInt();
    pkt.relativeTime = findField("frame", "frame_frame_time_relative", "frame_time_relative").toDouble();
    
    // Protocol: extract highest-level protocol from the colon-separated stack
    // e.g. "eth:ethertype:ip:tcp:rtp" 鈫?"RTP", "eth:ethertype:ip:tcp:rtsp" 鈫?"RTSP"
    QString protoStack = findField("frame", "frame_frame_protocols", "frame_protocols");
    if (!protoStack.isEmpty()) {
        QStringList parts = protoStack.split(":");
        QString topProto = parts.last().toLower();
        // Normalize common protocol names to user-friendly display
        if (topProto == "rtp") pkt.protocol = "RTP";
        else if (topProto == "rtcp") pkt.protocol = "RTCP";
        else if (topProto == "rtsp") pkt.protocol = "RTSP";
        else if (topProto == "tcp") pkt.protocol = "TCP";
        else if (topProto == "udp") pkt.protocol = "UDP";
        else if (topProto == "ip") pkt.protocol = "IP";
        else if (topProto == "icmp") pkt.protocol = "ICMP";
        else if (topProto == "dns") pkt.protocol = "DNS";
        else if (topProto == "http") pkt.protocol = "HTTP";
        else if (topProto == "sdp") pkt.protocol = "SDP";
        else if (topProto == "h264" || topProto == "h265") pkt.protocol = topProto.toUpper();
        else pkt.protocol = topProto.toUpper();
    }

    // IP fields
    pkt.source = findField("ip", "ip_ip_src", "ip_src");
    pkt.destination = findField("ip", "ip_ip_dst", "ip_dst");

    // Frame length
    pkt.length = findField("frame", "frame_frame_len", "frame_len").toUInt();

    // RTP handling
    if (layers.contains("rtp") || layers.contains("rtp_seq") || layers.contains("rtp_ssrc") || layers.contains("rtp_timestamp")) {
        pkt.hasRtp = true;
        pkt.rtpSeq = (uint32_t)findField("rtp", "rtp_rtp_seq", "rtp_seq").toULong();
        pkt.rtpSsrc = (uint32_t)findField("rtp", "rtp_rtp_ssrc", "rtp_ssrc").toULong();
        pkt.rtpTimestamp = (uint32_t)findField("rtp", "rtp_rtp_timestamp", "rtp_timestamp").toULong();

        // [NEW] Deep Analysis for H.264 SPS in RTP Payload
        QString rtpRaw = findField("rtp", "rtp_rtp_payload", "rtp_payload");
        if (rtpRaw.isEmpty()) rtpRaw = findField("rtp", "rtp_rtp_raw", "rtp_raw");

        // Store hex payload for downstream NALU parsing (avoids carrying full rawDetails)
        pkt.rtpPayloadHex = rtpRaw;

        if (!rtpRaw.isEmpty()) {
            QByteArray payload = QByteArray::fromHex(rtpRaw.toUtf8().replace(":", ""));
            if (payload.size() > 0) {
                // If rtp_raw is used, skip 12 bytes RTP header
                int offset = (rtpRaw.contains("rtp_raw") || rtpRaw.length() > payload.size() * 2) ? 12 : 0;
                if (payload.size() > offset) {
                    uint8_t firstByte = (uint8_t)payload[offset];
                    if ((firstByte & 0x1F) == 7) { // NAL Type 7 = SPS
                        pkt.info = "[鉁⊿PS] " + pkt.info;
                        // Trigger SPS deep parse
                        MediaStreamInfo spsInfo = NALUParser::parseSPS(payload.mid(offset));
                        if (spsInfo.width > 0) {
                            pkt.info += QString(" (%1x%2)").arg(spsInfo.width).arg(spsInfo.height);
                        }
                    } else if ((firstByte & 0x1F) == 5) {
                        pkt.info = "[IDR] " + pkt.info;
                    }
                }
            }
        }

        if (pkt.rtpSsrc != 0) {
            auto& state = m_rtpStates[pkt.rtpSsrc];
            if (state.initialized) {
                uint16_t expected = (uint16_t)(state.lastSeq + 1);
                uint16_t actual = (uint16_t)pkt.rtpSeq;

                if (actual != expected) {
                    int16_t diff = (int16_t)(actual - expected);
                    
                    // 1. 涔卞簭鍒ゅ畾: 搴忓彿鍥為€€鍦?100 浠ュ唴 (int16 璐熸暟)
                    if (diff < 0 && diff > -100) {
                        pkt.isDisorder = true;
                        pkt.info += QString(" [Disorder: expect %1, got %2]").arg(expected).arg(actual);
                    } 
                    // 2. 涓㈠寘鍒ゅ畾: 搴忓彿璺宠穬鍦ㄦ鍚戣寖鍥村唴
                    else if (diff > 0) {
                        pkt.isLoss = true;
                        int missing = diff;
                        pkt.info += QString(" [Loss: %1 packets]").arg(missing);
                        qDebug() << "[PROBE] RTP Loss Detected: SSRC=" << QString::number(pkt.rtpSsrc, 16) 
                                 << "expected=" << expected << "actual=" << actual << "missing=" << missing;
                    }
                    // 3. 澶ц寖鍥磋烦璺冨垽瀹?(鍙兘鏄祦閲嶅惎鎴栦弗閲嶄涪鍖?
                    else if (diff <= -100 || diff > 1000) {
                        pkt.isLoss = true;
                        pkt.info += " [Stream Gap/Reset]";
                    }
                }
            }
            state.lastSeq = pkt.rtpSeq;
            state.initialized = true;
            state.lastActiveTime = QDateTime::currentMSecsSinceEpoch();
        }
    }

    // Info column: TShark 4.x EK may not include _ws_col_Info without -e flag.
    // Try multiple key variants, then fall back to protocol-specific info.
    QString infoCol = findField("_ws", "_ws_col_Info", "_ws_col_info");
    if (!infoCol.isEmpty()) {
        pkt.info = infoCol;
    } else {
        // Build info from protocol-specific fields
        QStringList infoParts;
        if (layers.contains("rtsp")) {
            QJsonObject rtspObj = layers.value("rtsp").toObject();
            QString method = getFirst(rtspObj.value("rtsp_rtsp_method"));
            QString uri = getFirst(rtspObj.value("rtsp_rtsp_request_uri"));
            QString code = getFirst(rtspObj.value("rtsp_rtsp_status_code"));
            QString cseq = getFirst(rtspObj.value("rtsp_rtsp_cseq"));
            if (!method.isEmpty()) infoParts << method;
            if (!uri.isEmpty()) infoParts << uri;
            if (!code.isEmpty()) infoParts << code;
            if (!cseq.isEmpty()) infoParts << ("CSeq:" + cseq);
        }
        if (layers.contains("tcp")) {
            QJsonObject tcpObj = layers.value("tcp").toObject();
            QString srcPort = getFirst(tcpObj.value("tcp_tcp_srcport"));
            QString dstPort = getFirst(tcpObj.value("tcp_tcp_dstport"));
            QString flags = getFirst(tcpObj.value("tcp_tcp_flags_str"));
            QString seq = getFirst(tcpObj.value("tcp_tcp_seq"));
            if (!srcPort.isEmpty() && !dstPort.isEmpty()) {
                infoParts << QString("%1 鈫?%2").arg(srcPort, dstPort);
            }
            if (!flags.isEmpty()) infoParts << flags;
            if (infoParts.isEmpty() && !seq.isEmpty()) infoParts << ("Seq=" + seq);
        }
        if (pkt.hasRtp) {
            infoParts << QString("Seq=%1 SSRC=%2").arg(pkt.rtpSeq).arg(pkt.rtpSsrc, 0, 16);
        }
        pkt.info = infoParts.join(" ");
    }
    
    pkt.rawDetails = layers;
    return pkt;
}

} // namespace nccs
