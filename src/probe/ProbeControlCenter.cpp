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
#include <QUrl>
#include <cstring>
#include <iostream>
#include <iomanip>
#include <QtEndian>
#include <windows.h>
#include <psapi.h>
#include "CaptureContext.h"
#include "ProbeTcpServer.h"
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
      m_healthTimer(new QTimer(this)),
      m_tcpServer(new ProbeTcpServer(this)) {
    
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
    updateLoadFactor();

    // Cache summaries to avoid double-reset of packet counters
    QMap<QTcpSocket*, protocol::ProbeSummary> cachedSummaries;

    for (auto it = m_clientContexts.begin(); it != m_clientContexts.end(); ++it) {
        QTcpSocket* client = it.key();
        CaptureContext* ctx = it.value();
        
        protocol::ProbeSummary rawSummary = ctx->currentSummary();
        cachedSummaries[client] = rawSummary;

        // Serialize using QDataStream to match Hub's ProbeSummary operator>>
        // Hub expects: timestampMs, pps, bitrateKbps, packetLossRate, jitterMs, protocolDistribution, hasSignalingError, hasHighLatency
        QByteArray data;
        QDataStream out(&data, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_6_0);
        
        // 协议占比统计（基于最近 1000 个包或 Context 的统计）
        QMap<QString, double> protoDist;
        auto recent = ctx->recentPackets();
        if (!recent.isEmpty()) {
            for (const auto& p : recent) {
                protoDist[p.protocol] = protoDist.value(p.protocol, 0.0) + 1.0;
            }
            // 归一化为百分比
            for (auto it = protoDist.begin(); it != protoDist.end(); ++it) {
                it.value() = (it.value() / recent.size()) * 100.0;
            }
        }

        out << (qint64)QDateTime::currentMSecsSinceEpoch()   // timestampMs
            << rawSummary.pps                               // pps
            << rawSummary.bps / 1000.0                      // bitrateKbps
            << rawSummary.loss_rate                         // packetLossRate
            << rawSummary.jitter                            // jitterMs
            << protoDist                                    // protocolDistribution (Real data!)
            << (rawSummary.loss_rate > 5.0)                  // hasSignalingError (heuristic)
            << (rawSummary.jitter > 100.0)                   // hasHighLatency (heuristic)
            << rawSummary.buffer_watermark
            << rawSummary.buffer_overflows
            << rawSummary.buffer_underflows;
        sendFrame(client, protocol::MessageType::PROBE_SUMMARY, data);
    }
    updateHtmlReport(cachedSummaries);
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

void ProbeControlCenter::updateLoadFactor() {
    // 简单的负载估算：结合 CPU 使用率和活跃客户端数量
    int load = static_cast<int>(m_currentCpu);
    
    // 如果有多个客户端同时抓包，负载加权
    if (m_clientContexts.size() > 1) {
        load += (m_clientContexts.size() - 1) * 10;
    }
    
    load = qBound(0, load, 100);
    
    for (auto ctx : m_clientContexts.values()) {
        ctx->setPushLoadFactor(load);
    }
}

void ProbeControlCenter::pushMediaInfo(CaptureContext* ctx, const QByteArray& sps, const QByteArray& pps) {
    if (sps.isEmpty()) return;
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!codec) return;
    AVCodecContext* avctx = avcodec_alloc_context3(codec);
    if (!avctx) return;

    QByteArray extradata;
    const char startCode[] = {0, 0, 0, 1};
    extradata.append(startCode, 4);
    extradata.append(sps);
    if (!pps.isEmpty()) {
        extradata.append(startCode, 4);
        extradata.append(pps);
    }

    avctx->extradata = (uint8_t*)av_mallocz(extradata.size() + AV_INPUT_BUFFER_PADDING_SIZE);
    memcpy(avctx->extradata, extradata.constData(), extradata.size());
    avctx->extradata_size = extradata.size();

    if (avcodec_open2(avctx, codec, nullptr) >= 0) {
        // Hub expects QDataStream: codec(QString) + width(int) + height(int) + fps(double) + profile(QString) + level(QString) + extra(QMap<QString,QString>)
        QByteArray data;
        QDataStream out(&data, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_6_0);
        out << QString(codec->name)               // codec
            << avctx->width                       // width
            << avctx->height                      // height
            << 0.0                                // fps (unknown from SPS alone)
            << QString::number(avctx->profile)    // profile
            << QString::number(avctx->level)      // level
            << QMap<QString, QString>();           // extra (placeholder)

        // 找到对应的 Socket 发送
        for (auto it = m_clientContexts.begin(); it != m_clientContexts.end(); ++it) {
            if (it.value() == ctx) {
                sendFrame(it.key(), protocol::MessageType::MEDIA_INFO, data);
                break;
            }
        }
    }
    avcodec_free_context(&avctx);
}

void ProbeControlCenter::updateHtmlReport(const QMap<QTcpSocket*, protocol::ProbeSummary>& cachedSummaries) {
    QVector<HtmlReportGenerator::StreamTask> tasks;
    
    for (auto it = m_clientContexts.begin(); it != m_clientContexts.end(); ++it) {
        CaptureContext* ctx = it.value();
        HtmlReportGenerator::StreamTask task;
        task.url = ctx->url();
        // Use cached summary if available, otherwise compute fresh
        task.summary = cachedSummaries.contains(it.key()) ? cachedSummaries[it.key()] : ctx->currentSummary();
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

    // 启动高性能 TCP 推送服务（默认端口 9998）
    m_tcpServer->start(port - 1);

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
            // Must stop synchronously to ensure TShark thread cleanup
            // before deleteLater destroys the object
            ctx->stop();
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

    // Support both Binary Frame and QDataStream (Hub uses QDataStream)
    while (client->bytesAvailable() > 0) {
        if (client->bytesAvailable() < 4) break;
        
        uint32_t firstWord;
        client->peek(reinterpret_cast<char*>(&firstWord), 4);
        firstWord = qFromBigEndian(firstWord); // QDataStream uses BigEndian for size

        // 1. Check if it's our Binary Frame (MAGIC_NUM)
        if (firstWord == protocol::MAGIC_NUM) {
            if (client->bytesAvailable() < sizeof(protocol::FrameHeader)) break;
            
            protocol::FrameHeader header;
            client->peek(reinterpret_cast<char*>(&header), sizeof(header));
            if (client->bytesAvailable() < header.length) break;

            QByteArray frame = client->read(header.length);
            QByteArray payload = frame.mid(sizeof(protocol::FrameHeader));
            handleMessage(client, static_cast<protocol::MessageType>(header.type), payload);
            continue;
        }

        // 2. Check if it's Hub's QDataStream (Size + Type + Payload)
        // Hub's ProbeClient.cpp: out << (quint32)size << (quint32)type;
        // The size in Hub is (block.size() - sizeof(quint32)), which means payload + type size
        uint32_t totalSize = firstWord; 
        if (client->bytesAvailable() < totalSize + 4) break;

        // Use QDataStream consistently - do NOT mix with client->read()
        QDataStream in(client);
        in.setVersion(QDataStream::Qt_6_0);
        
        quint32 size;
        in >> size;  // consume size (same as firstWord)
        
        quint32 type;
        in >> type;
        
        QByteArray payload;
        if (totalSize > 4) {
            // Read remaining payload via QDataStream to avoid buffer desync
            int payloadSize = totalSize - 4;
            payload.resize(payloadSize);
            if (in.readRawData(payload.data(), payloadSize) != payloadSize) {
                qWarning() << "[PROBE] Failed to read payload of size" << payloadSize;
                break;
            }
        }
        
        handleMessage(client, static_cast<protocol::MessageType>(type), payload);
    }
}

void ProbeControlCenter::handleMessage(QTcpSocket* client, protocol::MessageType type, const QByteArray& payload) {
    qInfo() << "[PROBE] handleMessage type:" << static_cast<uint32_t>(type) << "payloadSize:" << payload.size();
    switch (type) {
        case protocol::MessageType::HEARTBEAT:
            m_lastHeartbeat[client] = QDateTime::currentMSecsSinceEpoch();
            sendFrame(client, protocol::MessageType::HEARTBEAT_ACK, QByteArray());
            break;
        case protocol::MessageType::SUBSCRIBE_DIAGNOSIS: {
            qInfo() << "Hub subscribed to diagnosis";
            m_lastHeartbeat[client] = QDateTime::currentMSecsSinceEpoch();
            
            // 立即回传一个欢迎心跳，确认链路已激活
            sendFrame(client, protocol::MessageType::HEARTBEAT_ACK, "Diagnosis link activated. Waiting for data...");

            // If there are already active capture contexts, push current indices to new subscriber
            for (auto ctx : m_clientContexts.values()) {
                // Send some recent packets to the new subscriber
                for (const auto& pkt : ctx->recentPackets()) {
                    QByteArray data;
                    QDataStream out(&data, QIODevice::WriteOnly);
                    out.setVersion(QDataStream::Qt_6_0);
                    
                    // Use unified PacketSummary serialization
                    // Hub's PacketSummary expects: frameNumber, timestamp, srcIp, dstIp, protocol, length, info
                    out << (quint64)pkt.frameNumber;
                    out << (double)pkt.relativeTime;
                    out << pkt.source;
                    out << pkt.destination;
                    out << pkt.protocol;
                    out << (quint32)pkt.length;
                    out << pkt.info;
                    
                    sendFrame(client, protocol::MessageType::PACKET_INDEX, data);
                }
            }
            break;
        }
        case protocol::MessageType::START_CAPTURE: {
            // 后端解析逻辑同步更新：读取 UrlLen，然后读取原始字节
            QDataStream payloadIn(payload);
            payloadIn.setVersion(QDataStream::Qt_6_0);
            
            quint32 urlLen = 0;
            payloadIn >> urlLen;
            
            QByteArray urlBytes;
            urlBytes.resize(urlLen);
            payloadIn.readRawData(urlBytes.data(), urlLen);
            QString url = QString::fromUtf8(urlBytes);
            
            qInfo() << "[PROBE] Received START_CAPTURE for URL:" << url << "urlLen:" << urlLen;
            
            if (m_clientContexts.contains(client)) {
                m_clientContexts[client]->stop();
                m_clientContexts[client]->deleteLater();
            }
            
            CaptureContext* ctx = new CaptureContext(url, this);
            m_clientContexts[client] = ctx;
            
            // 改进：探测网卡。若失败则 Fallback 到 "1"
            QString hostIp = "127.0.0.1";
            QUrl qurl(url);
            if (qurl.isValid() && !qurl.host().isEmpty()) {
                hostIp = qurl.host();
            }
            
            QString targetInterface = ctx->tshark()->detectInterfaceForHost(hostIp);
            if (targetInterface.isEmpty()) {
                targetInterface = "1"; // Fallback to first interface
                qWarning() << "[HUB] Interface detection failed for" << hostIp << ", falling back to index 1";
                // 通知前端网卡探测失败
                sendFrame(client, protocol::MessageType::HEARTBEAT_ACK, 
                    QString("Interface detection failed for %1, falling back to default").arg(hostIp).toUtf8());
            } else {
                qInfo() << "[HUB] Auto-detected interface" << targetInterface << "for host" << hostIp;
                // 通知前端网卡探测成功
                sendFrame(client, protocol::MessageType::HEARTBEAT_ACK, 
                    QString("Auto-detected interface %1 for host %2").arg(targetInterface).arg(hostIp).toUtf8());
            }
            
            ctx->start(targetInterface);
            break;
        }
        case protocol::MessageType::STOP_CAPTURE:
            qInfo() << "Received STOP_CAPTURE";
            if (m_clientContexts.contains(client)) {
                m_clientContexts[client]->stop();
            }
            break;
        case protocol::MessageType::RESET_CAPTURE:
            qInfo() << "[PROBE] Received RESET_CAPTURE - performing emergency cleanup";
            if (m_clientContexts.contains(client)) {
                CaptureContext* ctx = m_clientContexts[client];
                ctx->stop();
                m_clientContexts.remove(client);
                ctx->deleteLater();
                qInfo() << "[PROBE] Old context destroyed for reset";
            }
            break;
        case protocol::MessageType::GET_DETAIL: {
            // Hub sends frameId via QDataStream, must parse the same way
            QDataStream payloadIn(payload);
            payloadIn.setVersion(QDataStream::Qt_6_0);
            quint64 frameId = 0;
            payloadIn >> frameId;
            if (frameId > 0 && m_clientContexts.contains(client)) {
                QByteArray rawDetail = m_clientContexts[client]->getPacketDetail(frameId);
                // Hub expects QDataStream: frameNum(quint64) + json(QString)
                QByteArray data;
                QDataStream out(&data, QIODevice::WriteOnly);
                out.setVersion(QDataStream::Qt_6_0);
                out << frameId;
                out << QString::fromUtf8(rawDetail);
                sendFrame(client, protocol::MessageType::PACKET_DETAIL, data);
            }
            break;
        }
        default:
            break;
    }
}

void ProbeControlCenter::sendFrame(QTcpSocket* client, protocol::MessageType type, const QByteArray& payload) {
    // Hub's ProbeClient expects QDataStream format: [Size(4)][Type(4)][Payload]
    // where Size = 4 + payload.size()
    
    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    uint32_t payloadSize = 4 + payload.size();
    out << payloadSize;
    out << static_cast<uint32_t>(type);
    
    client->write(block);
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
        if (!client) continue;

        client->disconnect(this);
        client->disconnectFromHost();

        m_clients.removeAll(client);
        if (m_clientContexts.contains(client)) {
            CaptureContext* ctx = m_clientContexts.take(client);
            ctx->stop();
            ctx->deleteLater();
        }
        m_interleavedBuffers.remove(client);
        m_lastHeartbeat.remove(client);
        client->deleteLater();
        qInfo() << "Hub disconnected";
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
    m_tcpServer->broadcastSummary(summary);
    
    // Serialize using QDataStream to match Hub's ProbeSummary operator>>
    QByteArray data;
    QDataStream out(&data, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << (qint64)QDateTime::currentMSecsSinceEpoch()   // timestampMs
        << summary.pps                                   // pps
        << summary.bps / 1000.0                          // bitrateKbps
        << summary.loss_rate                             // packetLossRate
        << summary.jitter                                // jitterMs
        << QMap<QString, double>()                        // protocolDistribution
        << false                                          // hasSignalingError
        << false                                          // hasHighLatency
        << summary.buffer_watermark                      // Phase 4: watermark
        << summary.buffer_overflows                      // Phase 4: overflows
        << summary.buffer_underflows;                    // Phase 4: underflows

    for (auto client : m_clients) {
        sendFrame(client, protocol::MessageType::PROBE_SUMMARY, data);
    }
}

void ProbeControlCenter::broadcastPacketIndex(const protocol::PacketIndex& index,
    const QString& srcIp, const QString& dstIp, quint32 length) {
    m_tcpServer->broadcastPacketIndex(index);

    static int packetIndexCount = 0;
    if (++packetIndexCount % 100 == 0) {
        qInfo() << "[PROBE] broadcastPacketIndex #" << packetIndexCount
                << "frame:" << index.frame_id << "proto:" << index.protocol
                << "clients:" << m_clients.size();
    }

    QByteArray data;
    QDataStream out(&data, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    
    // Hub's ProbeClient.cpp expects unified PacketSummary format:
    // frameNumber, timestamp, srcIp, dstIp, protocol, length, info
    out << (quint64)index.frame_id;
    out << (double)index.timestamp;
    out << srcIp;
    out << dstIp;
    out << QString(index.protocol);
    out << (quint32)length;
    out << QString(index.info);
    out << (quint8)index.status;
    out << (quint16)index.rtp_seq;

    for (auto client : m_clients) {
        sendFrame(client, protocol::MessageType::PACKET_INDEX, data);
    }
}

} // namespace probe
