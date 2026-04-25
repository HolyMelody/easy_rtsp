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
#include <QtEndian>
#include <windows.h>
#include <psapi.h>
#include "TSharkProcess.h"
#include "HtmlReportGenerator.h"

extern "C" {
#include <libavcodec/avcodec.h>
}

namespace probe {

ProbeControlCenter::ProbeControlCenter(QObject* parent)
    : QObject(parent), 
      m_server(new QTcpServer(this)), 
      m_summaryTimer(new QTimer(this)),
      m_healthTimer(new QTimer(this)) {
    
    connect(m_server, &QTcpServer::newConnection, this, &ProbeControlCenter::onNewConnection);
    
    // Setup summary timer (1Hz)
    m_summaryTimer->setInterval(1000);
    connect(m_summaryTimer, &QTimer::timeout, this, &ProbeControlCenter::onSummaryTimerTimeout);

    // Setup health check timer (5s)

    // Setup health check timer (5s)
    m_healthTimer->setInterval(5000);
    connect(m_healthTimer, &QTimer::timeout, this, &ProbeControlCenter::checkClientHealth);
    m_healthTimer->start();
}

void ProbeControlCenter::onSummaryTimerTimeout() {
    m_currentCpu = getCpuUsage();
    m_currentMem = getMemoryUsage();

    for (auto it = m_clientContexts.begin(); it != m_clientContexts.end(); ++it) {
        QTcpSocket* client = it.key();
        CaptureContext* ctx = it.value();
        
        protocol::ProbeSummary summary = ctx->currentSummary();
        sendFrame(client, protocol::MessageType::PROBE_SUMMARY, QByteArray(reinterpret_cast<const char*>(&summary), sizeof(summary)));
    }
    updateHtmlReport();
}

double ProbeControlCenter::getCpuUsage() {
    FILETIME idleTime, kernelTime, userTime;
    if (!GetSystemTimes(&idleTime, &kernelTime, &userTime)) return 0.0;

    auto to64 = [](FILETIME ft) {
        return (static_cast<qint64>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    };

    qint64 nowTime = to64(kernelTime) + to64(userTime);
    qint64 nowIdle = to64(idleTime);

    static qint64 lastTime = 0;
    static qint64 lastIdle = 0;

    double usage = 0.0;
    if (lastTime > 0) {
        qint64 diffTime = nowTime - lastTime;
        qint64 diffIdle = nowIdle - lastIdle;
        if (diffTime > 0) {
            usage = 100.0 * (1.0 - static_cast<double>(diffIdle) / diffTime);
        }
    }

    lastTime = nowTime;
    lastIdle = nowIdle;
    return qBound(0.0, usage, 100.0);
}

uint64_t ProbeControlCenter::getMemoryUsage() {
    PROCESS_MEMORY_COUNTERS_EX pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) {
        return static_cast<uint64_t>(pmc.WorkingSetSize);
    }
    return 0;
}

void ProbeControlCenter::updateHtmlReport() {
    QVector<HtmlReportGenerator::StreamTask> tasks;
    
    for (auto ctx : m_clientContexts.values()) {
        HtmlReportGenerator::StreamTask task;
        task.url = ctx->url();
        task.summary = ctx->currentSummary();
        task.recentPackets = ctx->recentPackets();
        task.anomalies = ctx->activeAnomalies();
        task.latencyDistribution = ctx->latencyDistribution();
        task.status = "Capturing...";
        tasks.append(task);
    }

    QString html = HtmlReportGenerator::generate(tasks, m_currentCpu, m_currentMem);
    
    const QString exeDir = QCoreApplication::applicationDirPath();
    const QString reportPathExe = QDir(exeDir).filePath("protocol_lab_report.html");
    QFile file(reportPathExe);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&file);
        out << html;
        file.close();
    }
}

ProbeControlCenter::~ProbeControlCenter() {
    if (m_server) m_server->close();
}

bool ProbeControlCenter::startServer(quint16 port) {
    if (!m_server->listen(QHostAddress::Any, port)) {
        qCritical() << "Probe Server failed to start:" << m_server->errorString();
        return false;
    }
    qInfo() << "Probe Server started on port" << port;

    m_summaryTimer->start();
    updateHtmlReport();
    return true;
}

void ProbeControlCenter::onNewConnection() {
    while (m_server->hasPendingConnections()) {
        QTcpSocket* client = m_server->nextPendingConnection();
        connect(client, &QTcpSocket::disconnected, this, &ProbeControlCenter::onClientDisconnected);
        connect(client, &QTcpSocket::readyRead, this, &ProbeControlCenter::onReadyRead);
        m_clients.append(client);
        m_lastHeartbeat[client] = QDateTime::currentMSecsSinceEpoch();
        qInfo() << "New Hub connected from" << client->peerAddress().toString();
    }
}

void ProbeControlCenter::onClientDisconnected() {
    QTcpSocket* client = qobject_cast<QTcpSocket*>(sender());
    if (client) {
        m_clients.removeAll(client);
        if (m_clientContexts.contains(client)) {
            CaptureContext* ctx = m_clientContexts.take(client);
            ctx->deleteLater();
        }
        m_interleavedBuffers.remove(client);
        m_lastHeartbeat.remove(client);
        client->deleteLater();
        qInfo() << "Hub disconnected";
    }
}

void ProbeControlCenter::onReadyRead() {
    QTcpSocket* client = qobject_cast<QTcpSocket*>(sender());
    if (!client) return;

    while (client->bytesAvailable() >= sizeof(protocol::FrameHeader)) {
        // Look for RTSP-Analyzer Frame Header or RTSP Interleaved '$'
        char firstByte;
        if (client->peek(&firstByte, 1) != 1) break;

        if (firstByte == '$') {
            // RTSP Interleaved RTP/RTCP packet
            QByteArray data = client->readAll(); 
            handleInterleavedData(client, data);
            break;
        }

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
            m_lastHeartbeat[client] = QDateTime::currentMSecsSinceEpoch();
            sendFrame(client, protocol::MessageType::HEARTBEAT_ACK, QByteArray());
            break;
        case protocol::MessageType::START_CAPTURE: {
            QString url = QString::fromUtf8(payload);
            qInfo() << "Received START_CAPTURE for URL:" << url;
            
            if (m_clientContexts.contains(client)) {
                m_clientContexts[client]->stop();
                m_clientContexts[client]->deleteLater();
            }
            
            CaptureContext* ctx = new CaptureContext(url, this);
            m_clientContexts[client] = ctx;
            ctx->start(ctx->tshark()->detectInterfaceForHost("127.0.0.1"));
            break;
        }
        case protocol::MessageType::STOP_CAPTURE:
            qInfo() << "Received STOP_CAPTURE";
            if (m_clientContexts.contains(client)) {
                m_clientContexts[client]->stop();
            }
            break;
        case protocol::MessageType::GET_DETAIL: {
            uint32_t frameNum = *reinterpret_cast<const uint32_t*>(payload.constData());
            if (m_clientContexts.contains(client)) {
                QString detail = m_clientContexts[client]->getPacketDetail(frameNum);
                sendFrame(client, protocol::MessageType::PACKET_DETAIL, detail.toUtf8());
            }
            break;
        }
        default:
            break;
    }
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

void ProbeControlCenter::checkClientHealth() {
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    QVector<QTcpSocket*> toRemove;
    
    for (auto it = m_lastHeartbeat.begin(); it != m_lastHeartbeat.end(); ++it) {
        if (now - it.value() > 15000) { // 15s timeout
            qWarning() << "Client health check failed, disconnecting:" << it.key()->peerAddress().toString();
            toRemove.append(it.key());
        }
    }
    
    for (auto client : toRemove) {
        client->disconnectFromHost();
        onClientDisconnected(); // Ensure cleanup
    }
}

void ProbeControlCenter::handleInterleavedData(QTcpSocket* client, const QByteArray& data) {
    // Currently, interleaved data is per-client. 
    // We should ideally route this to the specific CaptureContext if it matches RTSP interleaved.
    if (m_clientContexts.contains(client)) {
        // Simple routing for now: if this client has a context, it might be interleaved data from that server
        // (Though typically Expert Probe is between Hub and Server, so Hub sends commands, 
        // and Expert Probe captures Server traffic via TShark. 
        // Interleaved via TCP would only happen if Expert Probe is acting as a Proxy).
    }
}

void ProbeControlCenter::analyzeSpsPps(const QByteArray& sps, const QByteArray& pps) {
    Q_UNUSED(sps);
    Q_UNUSED(pps);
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
