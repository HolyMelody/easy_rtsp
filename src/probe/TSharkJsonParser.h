#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QVector>

#include "TSharkProcess.h"

namespace nccs {

class TSharkJsonParser {
public:
    static TSharkPacket parsePacket(const QJsonObject& obj);
    static QVector<TSharkPacket> parsePackets(const QByteArray& data);
};

} // namespace nccs
