#include "ProbeControlCenter.h"
#include <QDebug>
#include <QDataStream>
#include <QTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <cstring>
#include <iostream>
#include <iomanip>
#include "TSharkProcess.h"
#include "HtmlReportGenerator.h"

namespace probe {

ProbeControlCenter::ProbeControlCenter(QObject* parent)
    : QObject(parent), 
      m_server(new QTcpServer(this)), 
      m_tshark(new nccs::TSharkProcess(this)),
      m_summaryTimer(new QTimer(this)) {
    
    connect(m_server, &QTcpServer::newConnection, this, &ProbeControlCenter::onNewConnection);
    
    // Connect TShark signals
    connect(m_tshark, &nccs::TSharkProcess::packetReceived, this, &ProbeControlCenter::onTSharkPacketReceived);
    
    // Setup summary timer (1Hz)
    m_summaryTimer->setInterval(1000);
    connect(m_summaryTimer, &QTimer::timeout, this, [this]() {
        protocol::ProbeSummary summary;
        summary.pps = static_cast<double>(m_packetCount);
        summary.bps = static_cast<double>(m_byteCount * 8);
        summary.jitter = 0.0; 
        summary.loss_rate = 0.0;
        summary.rtt_ms = 0;
        
        // Console Output for Evolution Morph A
        if (m_packetCount > 0) {
            std::cout << "\033[1;35m[METRICS]\033[0m PPS: " << std::setw(6) << m_packetCount 
                      << " | Bitrate: " << std::fixed << std::setprecision(2) << (summary.bps / 1000000.0) << " Mbps" << std::endl;
        }

        updateHtmlReport(summary);
        broadcastSummary(summary);
        
        // Reset counters for next second
        m_packetCount = 0;
        m_byteCount = 0;
    });
}

void ProbeControlCenter::updateHtmlReport(const protocol::ProbeSummary& summary) {
    QString status = m_clients.isEmpty() ? "Waiting Hub" : "Active Service";
    if (m_tshark->isRunning()) status = "Capturing...";
    
    QString html = HtmlReportGenerator::generate(summary, m_recentPackets, status);

    const QString exeDir = QCoreApplication::applicationDirPath();
    const QString cwdDir = QDir::currentPath();

    const QString reportPathExe = QDir(exeDir).filePath("protocol_lab_report.html");
    const QString reportPathCwd = QDir(cwdDir).filePath("protocol_lab_report.html");

    auto writeHtml = [&](const QString& path) {
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream out(&file);
            out << html;
            file.close();
        }
    };

    writeHtml(reportPathExe);
    if (reportPathCwd != reportPathExe) {
        writeHtml(reportPathCwd);
    }
}

ProbeControlCenter::~ProbeControlCenter() {
    if (m_server) m_server->close();
}

bool ProbeControlCenter::startServer(quint16 port) {
    if (!m_server->listen(QHostAddress::LocalHost, port)) {
        qCritical() << "Probe Server failed to start:" << m_server->errorString();
        return false;
    }
    qInfo() << "Probe Server started on port" << port;

    // Always generate HTML even before capture starts.
    if (!m_summaryTimer->isActive()) {
        m_summaryTimer->start();
    }
    protocol::ProbeSummary initial{};
    updateHtmlReport(initial);
    return true;
}

void ProbeControlCenter::onNewConnection() {
    while (m_server->hasPendingConnections()) {
        QTcpSocket* client = m_server->nextPendingConnection();
        connect(client, &QTcpSocket::disconnected, this, &ProbeControlCenter::onClientDisconnected);
        connect(client, &QTcpSocket::readyRead, this, &ProbeControlCenter::onReadyRead);
        m_clients.append(client);
        qInfo() << "New Hub connected from" << client->peerAddress().toString();
    }
}

void ProbeControlCenter::onClientDisconnected() {
    QTcpSocket* client = qobject_cast<QTcpSocket*>(sender());
    if (client) {
        m_clients.removeAll(client);
        client->deleteLater();
        qInfo() << "Hub disconnected";
        
        if (m_clients.isEmpty()) {
            qInfo() << "No more clients, stopping capture";
            m_tshark->stopCapture();
            m_summaryTimer->stop();
        }
    }
}

void ProbeControlCenter::onReadyRead() {
    QTcpSocket* client = qobject_cast<QTcpSocket*>(sender());
    if (!client) return;

    while (client->bytesAvailable() >= sizeof(protocol::FrameHeader)) {
        QByteArray headerData = client->peek(sizeof(protocol::FrameHeader));
        const protocol::FrameHeader* header = reinterpret_cast<const protocol::FrameHeader*>(headerData.constData());

        if (header->magic != protocol::MAGIC_NUM) {
            client->read(1); 
            continue;
        }

        if (client->bytesAvailable() < header->length) break;

        QByteArray frame = client->read(header->length);
        QByteArray payload = frame.mid(sizeof(protocol::FrameHeader));
        handleMessage(client, static_cast<protocol::MessageType>(header->type), payload);
    }
}

void ProbeControlCenter::handleMessage(QTcpSocket* client, protocol::MessageType type, const QByteArray& payload) {
    switch (type) {
        case protocol::MessageType::HEARTBEAT:
            sendFrame(client, protocol::MessageType::HEARTBEAT_ACK, QByteArray());
            break;
        case protocol::MessageType::START_CAPTURE: {
            QString url = QString::fromUtf8(payload);
            qInfo() << "Received START_CAPTURE for URL:" << url;
            
            m_tshark->startLiveCapture(m_tshark->detectInterfaceForHost("127.0.0.1"), "", ""); 
            m_summaryTimer->start();
            break;
        }
        case protocol::MessageType::STOP_CAPTURE:
            qInfo() << "Received STOP_CAPTURE";
            m_tshark->stopCapture();
            m_summaryTimer->stop();
            break;
        default:
            break;
    }
}

void ProbeControlCenter::onTSharkPacketReceived(const nccs::TSharkPacket& packet) {
    m_packetCount++;
    m_byteCount += 1000; 

    // Cache for HTML Report (Rolling list of 15)
    m_recentPackets.append(packet);
    if (m_recentPackets.size() > 15) {
        m_recentPackets.removeFirst();
    }

    // Console Output for Evolution Morph A
    std::string color = "\033[1;37m"; // White
    if (packet.protocol == "RTSP") color = "\033[1;34m"; // Blue
    else if (packet.protocol == "RTP") color = "\033[1;32m"; // Green
    else if (packet.protocol == "RTCP") color = "\033[1;33m"; // Yellow
    
    std::cout << color << "[" << std::setw(6) << packet.protocol.toStdString() << "]\033[0m " 
              << "Frame: " << std::setw(6) << packet.frameNumber << " | "
              << packet.info.toStdString() << std::endl;

    protocol::PacketIndex index;
    index.frame_number = packet.frameNumber;
    index.timestamp = packet.relativeTime;
    
    std::memset(index.protocol, 0, sizeof(index.protocol));
    std::strncpy(index.protocol, packet.protocol.toUtf8().constData(), sizeof(index.protocol) - 1);
    
    std::memset(index.info, 0, sizeof(index.info));
    std::strncpy(index.info, packet.info.toUtf8().constData(), sizeof(index.info) - 1);

    broadcastPacketIndex(index);
}

void ProbeControlCenter::sendFrame(QTcpSocket* client, protocol::MessageType type, const QByteArray& payload) {
    protocol::FrameHeader header;
    header.magic = protocol::MAGIC_NUM;
    header.type = static_cast<uint32_t>(type);
    header.length = sizeof(protocol::FrameHeader) + payload.size();

    client->write(reinterpret_cast<const char*>(&header), sizeof(header));
    if (!payload.isEmpty()) {
        client->write(payload);
    }
}

void ProbeControlCenter::broadcastSummary(const protocol::ProbeSummary& summary) {
    QByteArray data(reinterpret_cast<const char*>(&summary), sizeof(summary));
    for (auto client : m_clients) {
        sendFrame(client, protocol::MessageType::PROBE_SUMMARY, data);
    }
}

void ProbeControlCenter::broadcastPacketIndex(const protocol::PacketIndex& index) {
    QByteArray data(reinterpret_cast<const char*>(&index), sizeof(index));
    for (auto client : m_clients) {
        sendFrame(client, protocol::MessageType::PACKET_INDEX, data);
    }
}

} // namespace probe
