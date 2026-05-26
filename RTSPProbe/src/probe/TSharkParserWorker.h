#pragma once

#include <QObject>
#include <QThread>
#include <QByteArray>
#include <QVector>
#include <QMap>
#include <QJsonObject>
#include "TSharkProcess.h"

namespace nccs {

class TSharkParserWorker : public QObject {
    Q_OBJECT
public:
    explicit TSharkParserWorker(QObject* parent = nullptr);

public slots:
    void processData(const QByteArray& data);
    void reset();

signals:
    void packetParsed(const nccs::TSharkPacket& packet);
    void errorOccurred(const QString& error);

private:
    static constexpr int MAX_LINE_BUFFER = 1024 * 1024;
    static constexpr int MAX_RTP_FLOWS = 1000;

    TSharkPacket parseSingleJsonObj(const QJsonObject& obj);
    QByteArray m_lineBuffer;
    int m_braceDepth = 0;
    int m_objectStart = -1;

    struct RtpState {
        uint32_t lastSeq = 0;
        bool initialized = false;
        qint64 lastActiveTime = 0;
    };
    QMap<uint32_t, RtpState> m_rtpStates;
};

} // namespace nccs
