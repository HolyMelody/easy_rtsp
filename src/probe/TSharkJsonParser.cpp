#include "TSharkJsonParser.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QDebug>

namespace nccs {

namespace {

QString getFirst(const QJsonValue& val)
{
    if (val.isArray()) {
        return val.toArray().first().toString();
    }
    return val.toString();
}

} // namespace

TSharkPacket TSharkJsonParser::parsePacket(const QJsonObject& obj)
{
    TSharkPacket pkt;
    pkt.frameNumber = -1;

    QJsonObject layers = obj;
    if (obj.contains("layers")) {
        layers = obj.value("layers").toObject();
    }

    pkt.frameNumber = getFirst(layers.value("frame_number")).toInt();
    pkt.relativeTime = getFirst(layers.value("frame_time_relative")).toDouble();
    pkt.protocol = getFirst(layers.value("frame_protocols"));
    pkt.source = getFirst(layers.value("ip_src"));
    pkt.destination = getFirst(layers.value("ip_dst"));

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

QVector<TSharkPacket> TSharkJsonParser::parsePackets(const QByteArray& data)
{
    QVector<TSharkPacket> result;
    QJsonDocument doc = QJsonDocument::fromJson(data);
    if (doc.isNull() || !doc.isArray()) {
        qWarning() << "[TShark] Failed to parse JSON or not an array";
        return result;
    }

    QJsonArray arr = doc.array();
    for (const QJsonValue& val : arr) {
        QJsonObject obj = val.toObject();
        QJsonObject source = obj.value("_source").toObject();
        QJsonObject layers = source.value("layers").toObject();
        result.append(parsePacket(layers));
    }

    return result;
}

} // namespace nccs
