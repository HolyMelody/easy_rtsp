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

namespace {

QByteArray makeTextAckPayload(const QString& text)
{
    QByteArray data;
    QDataStream out(&data, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << text;
    return data;
}

} // namespace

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
        
        // 鍗忚鍗犳瘮缁熻锛堝熀浜庢渶杩?1000 涓寘鎴?Context 鐨勭粺璁★級
        QMap<QString, double> protoDist;
        auto recent = ctx->recentPackets();
        if (!recent.isEmpty()) {
            for (const auto& p : recent) {
                protoDist[p.protocol] = protoDist.value(p.protocol, 0.0) + 1.0;
            }
            // 褰掍竴鍖栦负鐧惧垎姣?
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
    // 绠€鍗曠殑璐熻浇浼扮畻锛氱粨鍚?CPU 浣跨敤鐜囧拰娲昏穬瀹㈡埛绔暟閲?
    int load = static_cast<int>(m_currentCpu);
    
    // 濡傛灉鏈夊涓鎴风鍚屾椂鎶撳寘锛岃礋杞藉姞鏉?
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

        // 鎵惧埌瀵瑰簲鐨?Socket 鍙戦€?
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

    // 鍚姩楂樻€ц兘 TCP 鎺ㄩ€佹湇鍔★紙榛樿绔彛 9998锛?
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
    if (client->state() != QAbstractSocket::ConnectedState) return;

    // Support both Binary Frame and QDataStream (Hub uses QDataStream)
    while (client->bytesAvailable() > 0) {
        if (client->bytesAvailable() < 4) break;
        
        uint32_t firstWord;
        client->peek(reinterpret_cast<char*>(&firstWord), 4);
        firstWord = qFromBigEndian(firstWord); // QDataStream uses BigEndian for size

        // Sanity check: reject absurdly large sizes (likely corrupted stream)
        if (firstWord > 10 * 1024 * 1024) { // > 10MB is unreasonable for a single message
            qWarning() << "[PROBE] Suspicious message size:" << firstWord << "- clearing buffer";
            client->readAll();
            break;
        }

        // 1. Check if it's our Binary Frame (MAGIC_NUM)
        if (firstWord == protocol::MAGIC_NUM) {
            if (client->bytesAvailable() < sizeof(protocol::FrameHeader)) break;
            
            protocol::FrameHeader header;
            client->peek(reinterpret_cast<char*>(&header), sizeof(header));
            if (client->bytesAvailable() < (qint64)header.length) break;

            QByteArray frame = client->read(header.length);
            QByteArray payload = frame.mid(sizeof(protocol::FrameHeader));
            handleMessage(client, static_cast<protocol::MessageType>(header.type), payload);
            continue;
        }

        // 2. Check if it's Hub's QDataStream (Size + Type + Payload)
        uint32_t totalSize = firstWord; 
        if (client->bytesAvailable() < (qint64)(totalSize + 4)) break;

        // Use QDataStream consistently - do NOT mix with client->read()
        QDataStream in(client);
        in.setVersion(QDataStream::Qt_6_0);
        
        quint32 size;
        in >> size;  // consume size (same as firstWord)
        
        quint32 type;
        in >> type;
        
        qInfo() << "[PROBE] onReadyRead: size=" << size << "type=" << type << "bytesAvailable=" << client->bytesAvailable();
        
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
            
            // 绔嬪嵆鍥炰紶涓€涓杩庡績璺筹紝纭閾捐矾宸叉縺娲?
            sendFrame(client, protocol::MessageType::HEARTBEAT_ACK,
                makeTextAckPayload(QString("Diagnosis link activated. Waiting for data...")));

            // If there are already active capture contexts, push current indices to new subscriber
            // IMPORTANT: Skip if client is no longer connected to avoid crash
            if (client->state() == QAbstractSocket::ConnectedState) {
                for (auto ctx : m_clientContexts.values()) {
                    if (!ctx) continue;
                    // Send some recent packets to the new subscriber
                    for (const auto& pkt : ctx->recentPackets()) {
                        QByteArray data;
                        QDataStream out(&data, QIODevice::WriteOnly);
                        out.setVersion(QDataStream::Qt_6_0);
                        
                        // Use unified PacketSummary serialization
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
            }
            break;
        }
        case protocol::MessageType::START_CAPTURE: {
            // Hub payload: [UrlLen(4B)] [UrlBytes...] [IfaceLen(4B)] [IfaceBytes...]
            QDataStream payloadIn(payload);
            payloadIn.setVersion(QDataStream::Qt_6_0);

            quint32 urlLen = 0;
            payloadIn >> urlLen;

            QByteArray urlBytes;
            urlBytes.resize(urlLen);
            payloadIn.readRawData(urlBytes.data(), urlLen);
            QString url = QString::fromUtf8(urlBytes);

            quint32 ifaceLen = 0;
            if (!payloadIn.atEnd()) {
                payloadIn >> ifaceLen;
            }
            QByteArray ifaceBytes;
            if (ifaceLen > 0) {
                ifaceBytes.resize(ifaceLen);
                payloadIn.readRawData(ifaceBytes.data(), ifaceLen);
            }
            QString requestedIface = QString::fromUtf8(ifaceBytes).trimmed();

            qInfo() << "[PROBE] Received START_CAPTURE for URL:" << url
                    << "urlLen:" << urlLen
                    << "requestedIface:" << (requestedIface.isEmpty() ? "AUTO" : requestedIface);

            if (m_clientContexts.contains(client)) {
                m_clientContexts[client]->stop();
                m_clientContexts[client]->deleteLater();
            }

            CaptureContext* ctx = new CaptureContext(url, this);
            m_clientContexts[client] = ctx;
            qInfo() << "[PROBE] Created CaptureContext for" << url << "interface:" << (requestedIface.isEmpty() ? "AUTO" : requestedIface);
            connect(ctx, &CaptureContext::captureStatus, this, [this, client](const QString& message, const QString& level) {
                if (!client || client->state() != QAbstractSocket::ConnectedState) {
                    return;
                }
                sendFrame(client, protocol::MessageType::HEARTBEAT_ACK,
                          makeTextAckPayload(QString("[%1] %2").arg(level, message)));
            });

            QString targetInterface;
            if (!requestedIface.isEmpty() && requestedIface.compare("AUTO", Qt::CaseInsensitive) != 0) {
                targetInterface = requestedIface;
                sendFrame(client, protocol::MessageType::HEARTBEAT_ACK,
                          makeTextAckPayload(QString("Using user-selected interface: %1").arg(targetInterface)));
            } else {
                QString hostIp = "127.0.0.1";
                QUrl qurl(url);
                if (qurl.isValid() && !qurl.host().isEmpty()) {
                    hostIp = qurl.host();
                }

                targetInterface = ctx->tshark()->detectInterfaceForHost(hostIp);
                if (targetInterface.isEmpty()) {
                    qWarning() << "[PROBE] Interface detection failed for" << hostIp << "; not falling back to a guessed interface";
                    sendFrame(client, protocol::MessageType::HEARTBEAT_ACK,
                              makeTextAckPayload(QString("Interface detection failed for %1. Please select the correct capture interface manually.").arg(hostIp)));
                    break;
                } else {
                    qInfo() << "[PROBE] Auto-detected interface" << targetInterface << "for host" << hostIp;
                    sendFrame(client, protocol::MessageType::HEARTBEAT_ACK,
                              makeTextAckPayload(QString("Auto-detected interface %1 for host %2").arg(targetInterface).arg(hostIp)));
                }
            }

            const bool ok = ctx->start(targetInterface);
            if (!ok) {
                sendFrame(client, protocol::MessageType::HEARTBEAT_ACK,
                          makeTextAckPayload(QString("ERROR: Failed to start capture. Check tshark installation/permissions/interface=%1").arg(targetInterface)));
            }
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
            QDataStream payloadIn(payload);
            payloadIn.setVersion(QDataStream::Qt_6_0);
            quint64 frameId = 0;
            payloadIn >> frameId;
            qInfo() << "[PROBE] GET_DETAIL request for frame:" << frameId;
            QByteArray rawDetail;
            if (frameId > 0 && m_clientContexts.contains(client)) {
                rawDetail = m_clientContexts[client]->getPacketDetail(frameId);
            }
            // 濮嬬粓鍥炲锛屽嵆浣挎暟鎹负绌猴紙璁╁墠绔煡閬撹姹傚凡琚鐞嗭級
            QByteArray data;
            QDataStream out(&data, QIODevice::WriteOnly);
            out.setVersion(QDataStream::Qt_6_0);
            out << frameId;
            out << QString::fromUtf8(rawDetail);
            sendFrame(client, protocol::MessageType::PACKET_DETAIL, data);
            if (rawDetail.isEmpty()) {
                qWarning() << "[PROBE] GET_DETAIL: no data for frame" << frameId;
            }
            break;
        }
        default:
            break;
    }
}

void ProbeControlCenter::checkClientHealth() {
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    QVector<QTcpSocket*> toRemove;
    
    for (auto it = m_lastHeartbeat.begin(); it != m_lastHeartbeat.end(); ++it) {
        // 鏀惧鍒?30s锛屽厑璁哥綉缁滄姈鍔ㄦ垨鍓嶇澶勭悊蹇欑瀵艰嚧鐨勫績璺冲欢杩?
        if (now - it.value() > 30000) { 
            qWarning() << "Client heartbeat timeout (30s), disconnecting:" << it.key()->peerAddress().toString();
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

void ProbeControlCenter::sendFrame(QTcpSocket* client, protocol::MessageType type, const QByteArray& payload) {
    if (!client || client->state() != QAbstractSocket::ConnectedState) {
        qWarning() << "[PROBE] sendFrame: Client not connected.";
        return;
    }

    protocol::FrameHeader header;
    header.magic = protocol::MAGIC_NUM;
    header.type = static_cast<quint32>(type);
    header.length = sizeof(protocol::FrameHeader) + payload.size();

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out.writeRawData(reinterpret_cast<const char*>(&header), sizeof(header));
    out.writeRawData(payload.constData(), payload.size());

    client->write(block);
    client->flush();
}

void ProbeControlCenter::analyzeSpsPps(const QByteArray& sps, const QByteArray& pps) {
    Q_UNUSED(sps);
    Q_UNUSED(pps);
}

void ProbeControlCenter::broadcastSummary(const protocol::ProbeSummary& summary) {
    // NOTE: 涓嶅啀璋冪敤 m_tcpServer->broadcastSummary(summary)
    // 鍘熷洜锛歅robeTcpServer 浣跨敤瑁哥粨鏋勪綋 reinterpret_cast 搴忓垪鍖栵紝涓庡墠绔?QDataStream 瑙ｆ瀽涓嶅吋瀹?
    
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
    // NOTE: 涓嶅啀璋冪敤 m_tcpServer->broadcastPacketIndex(index)
    // 鍘熷洜锛歅robeTcpServer 浣跨敤瑁哥粨鏋勪綋 reinterpret_cast 搴忓垪鍖栵紝涓庡墠绔?QDataStream 瑙ｆ瀽涓嶅吋瀹?
    // 鍓嶇鍙繛 9999 绔彛锛坢_server锛夛紝涓嬮潰鐢?QDataStream 鏍煎紡閫氳繃 sendFrame 鍙戦€?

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
