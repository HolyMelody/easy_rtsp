#include "ui/qt/PacketDetailPresenter.h"

#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QRegularExpression>
#include <QTextEdit>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include "analysis/RTSPDataModels.h"
#include "infrastructure/network/ProbeClient.h"

namespace nccs {

namespace {

QString getFirstJsonString(const QJsonValue& value)
{
    if (value.isArray()) {
        const QJsonArray array = value.toArray();
        return array.isEmpty() ? QString() : getFirstJsonString(array.first());
    }
    return value.toVariant().toString();
}

QString formatHexDump(const QString& raw)
{
    QString hex = raw;
    hex.remove(QRegularExpression("[^0-9A-Fa-f]"));
    if (hex.isEmpty()) {
        return {};
    }

    QStringList bytes;
    for (int i = 0; i < hex.size(); i += 2) {
        bytes << hex.mid(i, 2).toUpper();
    }

    QStringList lines;
    for (int i = 0; i < bytes.size(); i += 16) {
        lines << bytes.mid(i, 16).join(' ');
    }
    return lines.join('\n');
}

QString stringifyJsonValue(const QJsonValue& value)
{
    switch (value.type()) {
    case QJsonValue::Null:
        return "null";
    case QJsonValue::Bool:
        return value.toBool() ? "true" : "false";
    case QJsonValue::Double:
        return QString::number(value.toDouble());
    case QJsonValue::String:
        return value.toString();
    case QJsonValue::Array:
        return QString("[%1 items]").arg(value.toArray().size());
    case QJsonValue::Object:
        return QString("{%1 keys}").arg(value.toObject().size());
    case QJsonValue::Undefined:
    default:
        return "<undefined>";
    }
}

QString prettifyFieldName(const QString& rawKey)
{
    static const QMap<QString, QString> dictionary = {
        {"method", "Request Method"},
        {"status_code", "Status Code"},
        {"seq", "RTP Sequence"},
        {"timestamp", "RTP Timestamp"},
        {"ssrc", "SSRC Identifier"},
        {"payload", "Payload Type"},
        {"marker", "Marker Bit"},
        {"subprotocol", "RTCP Type"},
        {"src", "Source IP"},
        {"dst", "Destination IP"},
        {"addr", "MAC Address"},
        {"src_resolved", "Source MAC"},
        {"dst_resolved", "Destination MAC"},
        {"time_relative", "Relative Time"},
        {"len", "Frame Length (Bytes)"},
        {"srcport", "Source Port"},
        {"dstport", "Destination Port"},
        {"flags_str", "TCP Flags"}
    };

    const QStringList parts = rawKey.split(QRegularExpression("[\\._]"), Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return rawKey;
    }

    const QString onePart = parts.constLast();
    if (dictionary.contains(onePart)) {
        return dictionary.value(onePart);
    }

    if (parts.size() >= 2) {
        const QString twoParts = parts.at(parts.size() - 2) + "_" + parts.constLast();
        if (dictionary.contains(twoParts)) {
            return dictionary.value(twoParts);
        }
    }

    return rawKey;
}

QString extractSummaryFromLayers(const QJsonObject& layers)
{
    if (layers.contains("rtsp")) {
        const QJsonObject rtsp = layers.value("rtsp").toObject();
        const QString method = getFirstJsonString(rtsp.value("rtsp_rtsp_method"));
        const QString status = getFirstJsonString(rtsp.value("rtsp_rtsp_status_code"));
        if (!method.isEmpty()) {
            return method;
        }
        if (!status.isEmpty()) {
            return "Reply: " + status;
        }
    }
    if (layers.contains("sdp")) {
        return "SDP Description";
    }
    if (layers.contains("rtp")) {
        const QJsonObject rtp = layers.value("rtp").toObject();
        const QString seq = getFirstJsonString(rtp.value("rtp_rtp_seq"));
        if (!seq.isEmpty()) {
            return "RTP Seq=" + seq;
        }
        return "RTP Payload";
    }
    if (layers.contains("rtcp")) {
        return "RTCP Report";
    }
    if (layers.contains("tcp")) {
        const QJsonObject tcp = layers.value("tcp").toObject();
        const QString flags = getFirstJsonString(tcp.value("tcp_tcp_flags_str"));
        if (flags.contains("RST", Qt::CaseInsensitive)) {
            return "TCP [RST]";
        }
        if (flags.contains("FIN", Qt::CaseInsensitive)) {
            return "TCP [FIN]";
        }
        return "TCP Data";
    }
    if (layers.contains("udp")) {
        return "UDP Payload";
    }
    if (layers.contains("data")) {
        return "Data Payload";
    }
    return "Packet Detail";
}

QString repairMangledJson(QString input)
{
    if (!input.startsWith('{') && !input.startsWith('[')) {
        const int firstBrace = qMax(input.indexOf('{'), input.indexOf('['));
        if (firstBrace > 0) {
            input = input.mid(firstBrace);
        }
    }

    int braceDepth = input.count('{') - input.count('}');
    int bracketDepth = input.count('[') - input.count(']');
    while (bracketDepth-- > 0) {
        input += ']';
    }
    while (braceDepth-- > 0) {
        input += '}';
    }
    return input;
}

QJsonObject extractLayersObject(const QJsonValue& value)
{
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        if (object.contains("_source") && object.value("_source").isObject()) {
            const QJsonObject source = object.value("_source").toObject();
            if (source.contains("layers") && source.value("layers").isObject()) {
                return source.value("layers").toObject();
            }
        }
        if (object.contains("layers") && object.value("layers").isObject()) {
            return object.value("layers").toObject();
        }

        const QStringList likelyProtocolKeys = {
            "frame", "eth", "ip", "ipv6", "tcp", "udp", "rtsp", "rtp", "rtcp", "sdp", "data"
        };
        for (const QString& key : likelyProtocolKeys) {
            if (object.contains(key)) {
                return object;
            }
        }

        for (auto it = object.begin(); it != object.end(); ++it) {
            const QJsonObject nested = extractLayersObject(it.value());
            if (!nested.isEmpty()) {
                return nested;
            }
        }
    } else if (value.isArray()) {
        const QJsonArray array = value.toArray();
        for (const QJsonValue& entry : array) {
            const QJsonObject nested = extractLayersObject(entry);
            if (!nested.isEmpty()) {
                return nested;
            }
        }
    }

    return {};
}

void appendProtocolTree(QTreeWidgetItem* parent, const QString& name, const QJsonValue& value)
{
    auto* item = new QTreeWidgetItem(parent);
    item->setText(0, name.isEmpty() ? QString("<root>") : prettifyFieldName(name));

    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        item->setText(1, QString("{%1 keys}").arg(object.size()));
        item->setForeground(0, QColor("#005a9e"));
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (it.key() == "frame_raw" || it.key() == "data_data_data") {
                continue;
            }
            appendProtocolTree(item, it.key(), it.value());
        }
        return;
    }

    if (value.isArray()) {
        const QJsonArray array = value.toArray();
        item->setText(1, QString("[%1 items]").arg(array.size()));
        for (qsizetype i = 0; i < array.size(); ++i) {
            appendProtocolTree(item, QString("[%1]").arg(i), array.at(i));
        }
        return;
    }

    const QString text = stringifyJsonValue(value);
    item->setText(1, text);
    item->setToolTip(0, text);
    item->setToolTip(1, text);
}

QString findHexCandidate(const QJsonValue& value, const QString& currentKey = {})
{
    if (value.isString()) {
        const QString text = value.toString().trimmed();
        const bool keySuggestsRaw = currentKey.contains("raw", Qt::CaseInsensitive) ||
                                    currentKey.contains("data", Qt::CaseInsensitive) ||
                                    currentKey.contains("payload", Qt::CaseInsensitive) ||
                                    currentKey.contains("hex", Qt::CaseInsensitive);
        QString sanitized = text;
        sanitized.remove(QRegularExpression("[^0-9A-Fa-f]"));
        const bool looksHex = QRegularExpression("^[0-9A-Fa-f:\\s]+$").match(text).hasMatch() &&
                              sanitized.size() >= 16;
        if (keySuggestsRaw && looksHex) {
            return value.toString();
        }
        return {};
    }

    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        const QStringList preferredKeys = {"frame_raw", "data_data_data", "data", "payload", "raw"};
        for (const auto& key : preferredKeys) {
            if (object.contains(key)) {
                const QString hit = findHexCandidate(object.value(key), key);
                if (!hit.isEmpty()) {
                    return hit;
                }
            }
        }
        for (auto it = object.begin(); it != object.end(); ++it) {
            const QString hit = findHexCandidate(it.value(), it.key());
            if (!hit.isEmpty()) {
                return hit;
            }
        }
    }

    if (value.isArray()) {
        const QJsonArray array = value.toArray();
        for (const auto& entry : array) {
            const QString hit = findHexCandidate(entry, currentKey);
            if (!hit.isEmpty()) {
                return hit;
            }
        }
    }

    return {};
}

QJsonObject buildSummaryDetailObject(uint64_t uiFrameId, uint64_t backendFrameId, const PacketSummary& packet)
{
    QJsonObject frame;
    frame.insert("frame_frame_number", QString::number(uiFrameId));
    frame.insert("frame_backend_number", QString::number(backendFrameId));
    frame.insert("frame_time_relative", packet.timestamp);
    frame.insert("frame_len", static_cast<int>(packet.length));
    frame.insert("frame_protocols", packet.protocol);
    frame.insert("frame_truth_source", static_cast<int>(packet.truthSource));

    QJsonObject endpoint;
    if (!packet.srcIp.isEmpty()) {
        endpoint.insert("ip_src", packet.srcIp);
    }
    if (!packet.dstIp.isEmpty()) {
        endpoint.insert("ip_dst", packet.dstIp);
    }

    QJsonObject status;
    status.insert("packet_status", static_cast<int>(packet.status));
    status.insert("health_status", static_cast<int>(packet.healthStatus));
    status.insert("has_seq_gap", packet.hasSeqGap);
    status.insert("loss_count", static_cast<int>(packet.lossCount));
    status.insert("is_keep_alive", packet.isKeepAlive);

    QJsonObject layers;
    layers.insert("frame", frame);
    if (!endpoint.isEmpty()) {
        layers.insert("ip", endpoint);
    }
    layers.insert("diagnostic_status", status);
    if (packet.protocol.contains("RTP", Qt::CaseInsensitive) || packet.rtpSeq != 0) {
        QJsonObject rtp;
        rtp.insert("rtp_rtp_seq", static_cast<int>(packet.rtpSeq));
        rtp.insert("video_frame_no", QString::number(packet.videoFrameNo));
        rtp.insert("nalu_type", static_cast<int>(packet.naluType));
        rtp.insert("is_keyframe", packet.isKeyframe);
        rtp.insert("fu_start", packet.fuStart);
        rtp.insert("fu_end", packet.fuEnd);
        rtp.insert("is_complete", packet.isComplete);
        layers.insert("rtp", rtp);
    }
    if (!packet.info.isEmpty()) {
        QJsonObject info;
        info.insert("_ws_col_Info", packet.info);
        layers.insert("summary", info);
    }

    QJsonObject root;
    root.insert("layers", layers);
    return root;
}

QJsonDocument parsePacketDetailJson(const QString& rawJson, bool* repaired, QString* sanitized)
{
    QString cleanJson = rawJson;
    cleanJson.remove(QChar('\0'));
    cleanJson = cleanJson.trimmed();

    if (sanitized) {
        *sanitized = cleanJson;
    }

    if (cleanJson.isEmpty()) {
        return {};
    }

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(cleanJson.toUtf8(), &parseError);
    if (parseError.error == QJsonParseError::NoError) {
        return doc;
    }

    if (cleanJson.startsWith('"') && cleanJson.endsWith('"')) {
        QString unescaped = cleanJson.mid(1, cleanJson.size() - 2);
        unescaped.replace("\\\"", "\"");
        unescaped.replace("\\\\", "\\");
        cleanJson = unescaped.trimmed();
        doc = QJsonDocument::fromJson(cleanJson.toUtf8(), &parseError);
        if (parseError.error == QJsonParseError::NoError) {
            if (repaired) {
                *repaired = true;
            }
            if (sanitized) {
                *sanitized = cleanJson;
            }
            return doc;
        }
    }

    cleanJson = repairMangledJson(cleanJson);
    doc = QJsonDocument::fromJson(cleanJson.toUtf8(), &parseError);
    if (parseError.error == QJsonParseError::NoError) {
        if (repaired) {
            *repaired = true;
        }
        if (sanitized) {
            *sanitized = cleanJson;
        }
        return doc;
    }

    const int firstBrace = cleanJson.indexOf('{');
    const int lastBrace = cleanJson.lastIndexOf('}');
    if (firstBrace >= 0 && lastBrace > firstBrace) {
        const QString sliced = cleanJson.mid(firstBrace, lastBrace - firstBrace + 1);
        doc = QJsonDocument::fromJson(sliced.toUtf8(), &parseError);
        if (parseError.error == QJsonParseError::NoError) {
            if (repaired) {
                *repaired = true;
            }
            if (sanitized) {
                *sanitized = sliced;
            }
            return doc;
        }
    }

    return {};
}

} // namespace

PacketDetailPresenter::PacketDetailPresenter(QObject* parent)
    : QObject(parent)
{
}

void PacketDetailPresenter::attachViews(QTreeWidget* protocolTree, QTextEdit* hexView, QTextEdit* probeLogView)
{
    m_protocolTree = protocolTree;
    m_hexView = hexView;
    m_probeLogView = probeLogView;
}

void PacketDetailPresenter::setProbeClient(ProbeClient* probeClient)
{
    m_probeClient = probeClient;
}

void PacketDetailPresenter::clear()
{
    m_tsharkDetailCache.clear();
    m_uiToBackendFrameMap.clear();
    m_lastRequestedDetailFrame = 0;
    m_lastRequestedUiFrame = 0;
    m_lastRequestedBackendFrame = 0;
}

void PacketDetailPresenter::rememberUiBackendFrame(uint64_t uiFrameNumber, uint64_t backendFrameNumber)
{
    if (uiFrameNumber == 0) {
        return;
    }
    m_uiToBackendFrameMap.insert(uiFrameNumber, backendFrameNumber > 0 ? backendFrameNumber : uiFrameNumber);
}

void PacketDetailPresenter::cacheDetailObject(uint64_t frameNumber, const QJsonObject& detail)
{
    if (m_tsharkDetailCache.size() > kMaxCacheSize) {
        m_tsharkDetailCache.remove(m_tsharkDetailCache.firstKey());
    }
    m_tsharkDetailCache.insert(frameNumber, detail);
}

void PacketDetailPresenter::cacheFromLocalCapture(uint64_t uiFrameNumber, const QJsonObject& detail)
{
    cacheDetailObject(uiFrameNumber, detail);
}

void PacketDetailPresenter::cacheFromLocalCaptureBackendId(uint64_t backendFrameNumber, const QJsonObject& detail)
{
    cacheDetailObject(backendFrameNumber, detail);
}

QJsonObject PacketDetailPresenter::parseDetailToObject(uint64_t frameNumber, const QString& json, bool* repairedOut)
{
    bool repaired = false;
    QString sanitized;
    const QJsonDocument doc = parsePacketDetailJson(json, &repaired, &sanitized);
    if (repairedOut) {
        *repairedOut = repaired;
    }

    if (doc.isObject()) {
        return doc.object();
    }

    if (doc.isArray()) {
        const QJsonArray array = doc.array();
        if (!array.isEmpty() && array.first().isObject()) {
            return array.first().toObject();
        }
        QJsonObject wrapper;
        wrapper.insert("packet_detail", array);
        return wrapper;
    }

    if (m_probeLogView) {
        m_probeLogView->append(QString("[DETAIL] Failed to parse packet detail for frame %1").arg(frameNumber));
    }
    return {};
}

void PacketDetailPresenter::handleProbePacketDetail(uint64_t frameNumber, const QString& json)
{
    bool repaired = false;
    const QJsonObject detailObject = parseDetailToObject(frameNumber, json, &repaired);
    if (!detailObject.isEmpty()) {
        cacheDetailObject(frameNumber, detailObject);
    }

    if (m_probeLogView) {
        m_probeLogView->append(QString("[DETAIL] Received packet detail for frame %1 (%2 bytes)%3")
            .arg(frameNumber)
            .arg(json.toUtf8().size())
            .arg(repaired ? " [repaired]" : ""));
    }

    const bool frameMatchesPending =
        (m_lastRequestedDetailFrame == frameNumber) ||
        (m_lastRequestedUiFrame == frameNumber) ||
        (m_lastRequestedBackendFrame == frameNumber);

    if (frameMatchesPending && !detailObject.isEmpty()) {
        const uint64_t displayFrame = m_lastRequestedUiFrame > 0 ? m_lastRequestedUiFrame : frameNumber;
        renderDetailTree(displayFrame, QJsonDocument(detailObject).toJson(QJsonDocument::Indented));
        m_lastRequestedDetailFrame = 0;
        m_lastRequestedUiFrame = 0;
        m_lastRequestedBackendFrame = 0;
    }
}

bool PacketDetailPresenter::hasCachedDetail(uint64_t frameNumber) const
{
    return m_tsharkDetailCache.contains(frameNumber);
}

uint64_t PacketDetailPresenter::backendFrameForUi(uint64_t uiFrameId) const
{
    return m_uiToBackendFrameMap.value(uiFrameId, uiFrameId);
}

void PacketDetailPresenter::showOrRequestDetail(uint64_t uiFrameId, uint64_t backendFrameId, const PacketSummary* summary)
{
    if (!m_protocolTree || !m_hexView || uiFrameId == 0) {
        return;
    }

    m_protocolTree->clear();
    m_hexView->clear();
    const QJsonObject summaryDetail = summary
        ? buildSummaryDetailObject(uiFrameId, backendFrameId, *summary)
        : QJsonObject();

    if (m_tsharkDetailCache.contains(uiFrameId)) {
        m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): local capture").arg(uiFrameId));
        renderDetailTree(uiFrameId, QJsonDocument(m_tsharkDetailCache.value(uiFrameId)).toJson(QJsonDocument::Indented));
        return;
    }

    if (backendFrameId != uiFrameId && m_tsharkDetailCache.contains(backendFrameId)) {
        m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): backend cache").arg(uiFrameId));
        renderDetailTree(uiFrameId, QJsonDocument(m_tsharkDetailCache.value(backendFrameId)).toJson(QJsonDocument::Indented));
        return;
    }

    if (!summaryDetail.isEmpty()) {
        renderDetailTree(uiFrameId, QJsonDocument(summaryDetail).toJson(QJsonDocument::Compact));
        m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): summary preview; requesting detail...").arg(uiFrameId));
        m_hexView->setPlainText("Hex payload unavailable in summary preview.");
    } else {
        m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): requesting detail...").arg(uiFrameId));
        m_hexView->setPlaceholderText("Loading packet data from backend...");
    }
    const uint64_t requestFrame = backendFrameId > 0 ? backendFrameId : uiFrameId;
    m_lastRequestedDetailFrame = requestFrame;
    m_lastRequestedUiFrame = uiFrameId;
    m_lastRequestedBackendFrame = backendFrameId;

    if (m_probeClient && m_probeClient->isConnected()) {
        m_probeClient->requestPacketDetail(requestFrame);
        QTimer::singleShot(3500, this, [this, uiFrameId, requestFrame, summaryDetail]() {
            if (!m_protocolTree || m_lastRequestedDetailFrame != requestFrame) {
                return;
            }
            if (m_tsharkDetailCache.contains(uiFrameId) || m_tsharkDetailCache.contains(requestFrame)) {
                return;
            }
            if (!summaryDetail.isEmpty()) {
                renderDetailTree(uiFrameId, QJsonDocument(summaryDetail).toJson(QJsonDocument::Compact));
                m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): summary preview; probe timeout").arg(uiFrameId));
                m_hexView->setPlainText("Hex payload unavailable in summary preview.");
            } else {
                m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): probe timeout").arg(uiFrameId));
            }
            m_lastRequestedDetailFrame = 0;
            m_lastRequestedUiFrame = 0;
            m_lastRequestedBackendFrame = 0;
        });
    } else {
        if (!summaryDetail.isEmpty()) {
            m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): summary preview; probe offline").arg(uiFrameId));
        } else {
            m_protocolTree->setHeaderLabel(QString("Protocol Analysis (Frame %1): probe disconnected").arg(uiFrameId));
        }
    }
}

void PacketDetailPresenter::renderDetailTree(uint64_t frameId, const QString& json)
{
    if (!m_protocolTree || !m_hexView) {
        return;
    }

    m_protocolTree->clear();
    m_protocolTree->setColumnCount(2);
    m_protocolTree->setHeaderLabels({"Layer / Field", "Value"});
    m_hexView->clear();

    bool repaired = false;
    QString sanitized;
    const QJsonDocument doc = parsePacketDetailJson(json, &repaired, &sanitized);
    if (doc.isNull() || (!doc.isObject() && !doc.isArray())) {
        auto* root = new QTreeWidgetItem(m_protocolTree);
        root->setText(0, QString("Frame %1 Details").arg(frameId));
        root->setText(1, "Invalid JSON payload");
        root->setToolTip(1, "The probe returned malformed or non-JSON detail data.");
        m_hexView->setPlainText(sanitized.isEmpty() ? json : sanitized);
        if (m_probeLogView) {
            m_probeLogView->append(QString("[DETAIL] Failed to parse packet detail for frame %1").arg(frameId));
        }
        return;
    }

    const QJsonValue rootValue = doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array());
    const QJsonObject layers = extractLayersObject(rootValue);

    if (!layers.isEmpty()) {
        m_protocolTree->setHeaderLabel(
            QString("Protocol Analysis (Frame %1): %2%3")
                .arg(frameId)
                .arg(extractSummaryFromLayers(layers))
                .arg(repaired ? " [repaired]" : ""));

        for (auto it = layers.begin(); it != layers.end(); ++it) {
            if (it.key() == "frame_raw" || it.key() == "data_data_data") {
                continue;
            }
            appendProtocolTree(m_protocolTree->invisibleRootItem(), it.key(), it.value());
        }
    } else {
        auto* root = new QTreeWidgetItem(m_protocolTree);
        root->setText(0, QString("Frame %1 Details").arg(frameId));
        root->setText(1, doc.isObject() ? "object" : "array");

        if (doc.isObject()) {
            const QJsonObject object = doc.object();
            for (auto it = object.begin(); it != object.end(); ++it) {
                appendProtocolTree(root, it.key(), it.value());
            }
        } else {
            const QJsonArray array = doc.array();
            for (qsizetype i = 0; i < array.size(); ++i) {
                appendProtocolTree(root, QString("[%1]").arg(i), array.at(i));
            }
        }
    }

    const QJsonValue hexSearchRoot = !layers.isEmpty()
        ? QJsonValue(layers)
        : rootValue;
    const QString hexCandidate = findHexCandidate(hexSearchRoot);
    if (!hexCandidate.isEmpty()) {
        const QString formatted = formatHexDump(hexCandidate);
        m_hexView->setPlainText(formatted.isEmpty() ? hexCandidate : formatted);
    } else {
        m_hexView->setPlainText("No hexadecimal payload field was found in the probe detail response.");
    }

    m_protocolTree->expandToDepth(1);
    m_protocolTree->resizeColumnToContents(0);
}

} // namespace nccs
