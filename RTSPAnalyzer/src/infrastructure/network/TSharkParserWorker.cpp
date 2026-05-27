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
            continue; 
        }

        QJsonParseError parseError{};
        QJsonDocument doc = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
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
        if (val.isArray()) {
            const QJsonArray array = val.toArray();
            if (array.isEmpty()) {
                return {};
            }
            return array.first().toVariant().toString();
        }
        return val.toVariant().toString();
    };

    // Try nested structure (full JSON) first, then flat structure (EK format)
    auto getNestedField = [&](const QString& layerName, const QString& fieldName) -> QString {
        // EK format: fieldName with dots replaced by underscores, e.g. "frame.number" -> "frame_number"
        QString flatKey = QString(fieldName).replace('.', '_');
        
        // 1. Try inside layers[layerName] sub-object (EK nested format)
        //    e.g. layers["frame"]["frame_number"] or layers["frame"]["frame_frame_number"]
        if (layers.contains(layerName)) {
            QJsonObject layer = layers.value(layerName).toObject();
            // Try exact key first
            if (layer.contains(fieldName)) {
                return getFirst(layer.value(fieldName));
            }
            // Try flat key (frame_number)
            if (layer.contains(flatKey)) {
                return getFirst(layer.value(flatKey));
            }
            // Try double-prefixed flat key (frame_frame_number inside frame object)
            QString prefixedKey = layerName + "_" + flatKey;
            if (layer.contains(prefixedKey)) {
                return getFirst(layer.value(prefixedKey));
            }
        }
        // 2. Fallback to flat EK-style key at top level (e.g. layers["frame_number"])
        if (layers.contains(flatKey)) {
            return getFirst(layers.value(flatKey));
        }
        // 3. Try double-prefixed at top level (e.g. layers["frame_frame_number"])
        QString doubleKey = layerName + "_" + flatKey;
        if (layers.contains(doubleKey)) {
            return getFirst(layers.value(doubleKey));
        }
        return "";
    };

    pkt.frameNumber = getNestedField("frame", "frame.number").toInt();
    pkt.relativeTime = getNestedField("frame", "frame.time_relative").toDouble();
    pkt.protocol = getNestedField("frame", "frame.protocols");
    
    // IP handling
    pkt.source = getNestedField("ip", "ip.src");
    pkt.destination = getNestedField("ip", "ip.dst");

    // Sprint 4: Extract UDP/TCP Source Port for stream identification
    QString udpSrc = getNestedField("udp", "udp.srcport");
    if (udpSrc.isEmpty()) udpSrc = getNestedField("tcp", "tcp.srcport");
    pkt.srcPort = udpSrc.toUInt();
    
    // Fix Length: Try multiple common TShark EK field names for length
    QString lenStr = getNestedField("frame", "frame.len");
    if (lenStr.isEmpty()) lenStr = getNestedField("frame", "frame_len");
    if (lenStr.isEmpty()) lenStr = getNestedField("frame", "len");
    pkt.length = lenStr.toUInt();
    
    // RTP handling (nested or flat)
    QString rtpSeqStr = getNestedField("rtp", "rtp.seq");
    QString rtpSsrcStr = getNestedField("rtp", "rtp.ssrc");

    if (!rtpSeqStr.isEmpty() || !rtpSsrcStr.isEmpty()) {
        pkt.hasRtp = true;
        pkt.rtpSeq = (uint32_t)rtpSeqStr.toULong();
        pkt.rtpSsrc = (uint32_t)rtpSsrcStr.toULong();
        
        // [NEW] Sniff for SPS in the Info column as well
        QString rtpRaw = getNestedField("rtp", "rtp.raw");
        if (rtpRaw.isEmpty()) rtpRaw = getFirst(layers.value("rtp_raw"));
        
        if (!rtpRaw.isEmpty() && rtpRaw.length() > 24) {
            QString payloadStart = rtpRaw.mid(24, 2);
            bool ok;
            int firstByte = payloadStart.toInt(&ok, 16);
            if (ok && (firstByte & 0x1F) == 7) {
                pkt.info = "[鉁⊿PS] " + pkt.info;
            }
        }

        // Sprint 4.2: isolate seq continuity tracking by flowKey
        // Prefer SSRC; fallback to transport srcPort when SSRC is missing/0.
        const quint64 flowKey = (pkt.rtpSsrc != 0)
            ? (static_cast<quint64>(1) << 32) | static_cast<quint64>(pkt.rtpSsrc)
            : (static_cast<quint64>(2) << 32) | static_cast<quint64>(pkt.srcPort);

        if (flowKey != 0) {
            // MEMORY FIX: Limit RTP state dictionary to prevent unbounded growth
            const int MAX_RTP_FLOWS = 1000;
            if (m_rtpStates.size() > MAX_RTP_FLOWS) {
                // Evict oldest/least-recently-used entry (simple approach: erase first)
                auto it = m_rtpStates.begin();
                m_rtpStates.erase(it);
                static int evictionCount = 0;
                if (++evictionCount % 100 == 0) {
                    qWarning() << "[TSharkParserWorker] RTP state evictions:" << evictionCount;
                }
            }

            auto& state = m_rtpStates[flowKey];
            if (state.initialized) {
                uint16_t expected = static_cast<uint16_t>(state.lastSeq + 1);
                uint16_t actual = static_cast<uint16_t>(pkt.rtpSeq);

                if (actual != expected) {
                    int16_t diff = static_cast<int16_t>(actual - expected);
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
    
    // Preserve original tshark keys, but also provide compatibility aliases
    // for RTSPAnalysisPage::renderDetailTree which expects layers["frame_raw"] or layers["data"]["data_data_data"]
    
    // 1. Frame RAW mapping
    if (!layers.contains("frame_raw")) {
        // TShark EK mode with -x: 
        // 1. Full hex is usually at layers["frame_raw"]
        // 2. Or inside layers["frame"]["frame_raw"]
        // 3. Or as a flat key "frame_raw" in layers
        QString raw = getNestedField("frame", "frame.raw");
        if (raw.isEmpty()) {
            raw = getNestedField("frame", "frame_raw");
        }
        if (raw.isEmpty() && layers.contains("frame_raw")) {
            raw = getFirst(layers.value("frame_raw"));
        }
        
        if (!raw.isEmpty()) {
            layers.insert("frame_raw", raw);
        }
    }

    // 2. Data mapping (nested structure for HEX view)
    if (!layers.contains("data")) {
        QString dataRaw = getNestedField("data", "data.data");
        if (dataRaw.isEmpty()) {
            dataRaw = getNestedField("data", "data_data");
        }
        
        if (!dataRaw.isEmpty()) {
            QJsonObject dataObj;
            dataObj.insert("data_data_data", dataRaw);
            layers.insert("data", dataObj);
        }
    } else if (layers.value("data").isObject()) {
        // Ensure nested data_data_data exists for RTSPAnalysisPage
        QJsonObject dataObj = layers.value("data").toObject();
        if (!dataObj.contains("data_data_data")) {
            for (const QString& k : dataObj.keys()) {
                if (k.contains("data")) {
                    dataObj.insert("data_data_data", dataObj.value(k));
                    layers.insert("data", dataObj);
                    break;
                }
            }
        }
    } else if (layers.contains("data_data")) {
        // Flat EK fallback
        QJsonObject dataObj;
        dataObj.insert("data_data_data", layers.value("data_data"));
        layers.insert("data", dataObj);
    }

    // DO NOT store rawDetails - causes massive memory leak in long-running captures
    return pkt;
}

} // namespace nccs
