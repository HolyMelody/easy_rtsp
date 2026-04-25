#include "TSharkParserWorker.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QDebug>

namespace nccs {

TSharkParserWorker::TSharkParserWorker(QObject* parent) : QObject(parent) {}

void TSharkParserWorker::processData(const QByteArray& data) {
    m_lineBuffer.append(data);

    int newlineIndex = -1;
    while ((newlineIndex = m_lineBuffer.indexOf('\n')) >= 0) {
        QByteArray line = m_lineBuffer.left(newlineIndex).trimmed();
        m_lineBuffer.remove(0, newlineIndex + 1);

        if (line.isEmpty() || line.startsWith("{\"index\"")) {
            continue;
        }

        // Robustness check: Ensure line starts with '{' and ends with '}'
        if (!line.startsWith('{') || !line.endsWith('}')) {
            // If it's a partial JSON, we might have split it incorrectly or it's malformed
            // In EK mode, one line should be one complete object.
            continue; 
        }

        QJsonParseError parseError{};
        QJsonDocument doc = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            // qDebug() << "[TSharkParserWorker] JSON parse error:" << parseError.errorString() << "Line snippet:" << line.left(50);
            continue;
        }

        TSharkPacket pkt = parseSingleJsonObj(doc.object());
        if (pkt.frameNumber > 0) {
            emit packetParsed(pkt);
        }
    }
}

void TSharkParserWorker::reset() {
    m_lineBuffer.clear();
    m_rtpStates.clear();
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

    pkt.frameNumber = getFirst(layers.value("frame_number")).toInt();
    pkt.relativeTime = getFirst(layers.value("frame_time_relative")).toDouble();
    pkt.protocol = getFirst(layers.value("frame_protocols"));
    pkt.source = getFirst(layers.value("ip_src"));
    pkt.destination = getFirst(layers.value("ip_dst"));
    
    // RTP handling
    if (layers.contains("rtp_seq") || layers.contains("rtp_ssrc")) {
        pkt.hasRtp = true;
        pkt.rtpSeq = (uint32_t)getFirst(layers.value("rtp_seq")).toULong();
        pkt.rtpSsrc = (uint32_t)getFirst(layers.value("rtp_ssrc")).toULong();
        
        if (pkt.rtpSsrc != 0) {
            auto& state = m_rtpStates[pkt.rtpSsrc];
            if (state.initialized) {
                uint16_t expected = (uint16_t)(state.lastSeq + 1);
                uint16_t actual = (uint16_t)pkt.rtpSeq;
                
                if (actual != expected) {
                    int16_t diff = (int16_t)(actual - expected);
                    if (diff < 0 && diff > -100) {
                        pkt.isDisorder = true;
                    } else if (diff > 0) {
                        pkt.isLoss = true;
                    }
                }
            }
            state.lastSeq = pkt.rtpSeq;
            state.initialized = true;
        }
    }

    if (layers.contains("_ws_col_Info")) {
        pkt.info = getFirst(layers.value("_ws_col_Info"));
    } else if (layers.contains("_ws_col_info")) {
        pkt.info = getFirst(layers.value("_ws_col_info"));
    } else {
        for (const QString& key : layers.keys()) {
            if (key.contains("info", Qt::CaseInsensitive)) {
                pkt.info = getFirst(layers.value(key));
                break;
            }
        }
    }
    
    pkt.rawDetails = layers;
    return pkt;
}

} // namespace nccs
