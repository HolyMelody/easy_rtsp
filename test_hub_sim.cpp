#include <QCoreApplication>
#include <QTcpSocket>
#include <QDataStream>
#include <QTimer>
#include <QDebug>

// Must match Hub's ProbeMessageType
enum class ProbeMessageType : uint32_t {
    HEARTBEAT = 0,
    START_CAPTURE = 1,
    STOP_CAPTURE = 2,
    GET_DETAIL = 3,
    SUBSCRIBE_DIAGNOSIS = 10,
    PROBE_SUMMARY = 100,
    PACKET_INDEX = 101,
    PACKET_DETAIL = 102,
    MEDIA_INFO = 110,
    HEARTBEAT_ACK = 999
};

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    
    QTcpSocket socket;
    socket.connectToHost("127.0.0.1", 9999);
    
    QObject::connect(&socket, &QTcpSocket::connected, [&]() {
        qInfo() << "=== CONNECTED ===";
        
        // 1. Send SUBSCRIBE_DIAGNOSIS
        {
            QByteArray block;
            QDataStream out(&block, QIODevice::WriteOnly);
            out.setVersion(QDataStream::Qt_6_0);
            out << (quint32)sizeof(quint32) << (quint32)ProbeMessageType::SUBSCRIBE_DIAGNOSIS;
            socket.write(block);
            qInfo() << "[SENT] SUBSCRIBE_DIAGNOSIS";
        }
        
        // 2. Send START_CAPTURE with URL (same format as Hub's ProbeClient)
        {
            QByteArray block;
            QDataStream out(&block, QIODevice::WriteOnly);
            out.setVersion(QDataStream::Qt_6_0);
            out << (quint32)0 << (quint32)ProbeMessageType::START_CAPTURE;
            out << QString("rtsp://192.168.2.107:554/main");
            out.device()->seek(0);
            out << (quint32)(block.size() - sizeof(quint32));
            socket.write(block);
            qInfo() << "[SENT] START_CAPTURE rtsp://192.168.2.107:554/main  blockSize:" << block.size();
        }
    });
    
    // Read responses
    static quint32 nextBlockSize = 0;
    QObject::connect(&socket, &QTcpSocket::readyRead, [&]() {
        QDataStream in(&socket);
        in.setVersion(QDataStream::Qt_6_0);
        
        while (socket.bytesAvailable() > 0) {
            if (nextBlockSize == 0) {
                if (socket.bytesAvailable() < sizeof(quint32)) return;
                in >> nextBlockSize;
            }
            if (socket.bytesAvailable() < nextBlockSize) return;
            
            quint32 type;
            in >> type;
            
            switch (static_cast<ProbeMessageType>(type)) {
                case ProbeMessageType::HEARTBEAT_ACK:
                    qInfo() << "[RECV] HEARTBEAT_ACK";
                    break;
                case ProbeMessageType::PROBE_SUMMARY: {
                    qint64 timestampMs;
                    double pps, bitrateKbps, packetLossRate, jitterMs;
                    QMap<QString, double> protocolDistribution;
                    bool hasSignalingError, hasHighLatency;
                    in >> timestampMs >> pps >> bitrateKbps >> packetLossRate >> jitterMs 
                       >> protocolDistribution >> hasSignalingError >> hasHighLatency;
                    qInfo() << "[RECV] PROBE_SUMMARY pps:" << pps << "bitrateKbps:" << bitrateKbps 
                            << "loss:" << packetLossRate << "jitter:" << jitterMs;
                    break;
                }
                case ProbeMessageType::PACKET_INDEX: {
                    quint64 frameNum;
                    double timestamp;
                    QString srcIp, dstIp, protocol, info;
                    quint32 length;
                    in >> frameNum >> timestamp >> srcIp >> dstIp >> protocol >> length >> info;
                    qInfo() << "[RECV] PACKET_INDEX frame:" << frameNum << "proto:" << protocol 
                            << "src:" << srcIp << "dst:" << dstIp << "len:" << length << "info:" << info;
                    break;
                }
                default:
                    qInfo() << "[RECV] Unknown type:" << type << "size:" << nextBlockSize;
                    if (nextBlockSize > sizeof(quint32)) {
                        in.skipRawData(nextBlockSize - sizeof(quint32));
                    }
                    break;
            }
            nextBlockSize = 0;
        }
    });
    
    // Heartbeat
    QTimer heartbeat;
    heartbeat.setInterval(5000);
    QObject::connect(&heartbeat, &QTimer::timeout, [&]() {
        if (socket.state() == QAbstractSocket::ConnectedState) {
            QByteArray block;
            QDataStream out(&block, QIODevice::WriteOnly);
            out.setVersion(QDataStream::Qt_6_0);
            out << (quint32)sizeof(quint32) << (quint32)ProbeMessageType::HEARTBEAT;
            socket.write(block);
        }
    });
    heartbeat.start();
    
    // Quit after 25s
    QTimer::singleShot(25000, &app, &QCoreApplication::quit);
    
    return app.exec();
}
