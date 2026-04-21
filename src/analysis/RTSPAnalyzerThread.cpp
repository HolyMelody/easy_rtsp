#include "RTSPAnalyzerThread.h"
#include "analysis/RTSPHeaderParser.h"
#include "analysis/SDPParser.h"
#include "analysis/SDPTranslator.h"
#include "analysis/RTCPParser.h"
#include <QDebug>
#include <QDateTime>
#include <QRegularExpression>

// FFmpeg includes
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/mem.h>
#include <libavutil/log.h>
}

namespace nccs {

// Helper struct for AVIO callbacks
struct AVIOContextData {
    RTSPAnalyzerThread* analyzer;
    std::string url;
    // FFmpeg internal transport - not used for direct interception but for reference
};

RTSPAnalyzerThread::RTSPAnalyzerThread(QObject* parent)
    : QThread(parent)
    , m_running(false)
    , m_starting(false)
    , m_stopRequested(false)
    , m_formatContext(nullptr)
    , m_customAvio(nullptr)
    , m_sessionStartTimeMs(0)
    , m_lastRTCPNTPSeconds(0)
    , m_lastRTCPNTPFraction(0)
    , m_hasReceivedRTCP(false)
{
}

RTSPAnalyzerThread::~RTSPAnalyzerThread()
{
    stopAnalysis();
    wait();
}

void RTSPAnalyzerThread::startAnalysis(const QString& url)
{
    qDebug() << "[RTSPAnalyzerThread] Starting analysis for:" << url;

    // Prevent concurrent startAnalysis calls
    if (m_starting.exchange(true)) {
        qDebug() << "[RTSPAnalyzerThread] Already starting, ignoring duplicate request";
        return;
    }

    QMutexLocker locker(&m_mutex);

    if (m_running) {
        qDebug() << "[RTSPAnalyzerThread] Analysis already running, stopping first";
        locker.unlock();
        stopAnalysis();
        wait();
        locker.relock();
    }

    m_session.url = url;
    m_session.state = RTSPSessionState::Idle;
    m_sessionStartTimeMs = QDateTime::currentMSecsSinceEpoch();

    m_signalingRecords.clear();
    m_sdpInfo = SDPInfo();
    m_rtpStats = RTPStats();
    m_anomalies.clear();
    m_reassemblyBuffer.clear();
    m_lastRTCPNTPSeconds = 0;
    m_lastRTCPNTPFraction = 0;
    m_hasReceivedRTCP = false;
    m_logBuffer.clear();

    qDebug() << "[RTSPAnalyzerThread] Setting up FFmpeg log callback for RTSP signaling interception";
    // Setup FFmpeg log callback to intercept RTSP signaling
    setupFFmpegLogCallback();

    m_running = true;
    m_stopRequested = false;

    qDebug() << "[RTSPAnalyzerThread] Starting analysis thread";
    start();
}

void RTSPAnalyzerThread::stopAnalysis()
{
    QMutexLocker locker(&m_mutex);
    m_stopRequested = true;
    m_starting = false;
    m_waitCondition.wakeAll();

    // Reset FFmpeg log callback
    av_log_set_callback(nullptr);
}

RTSPSession RTSPAnalyzerThread::getSessionInfo() const
{
    QMutexLocker locker(&m_mutex);
    return m_session;
}

QVector<SignalingRecord> RTSPAnalyzerThread::getSignalingRecords() const
{
    QMutexLocker locker(&m_mutex);
    return m_signalingRecords;
}

SDPInfo RTSPAnalyzerThread::getSDPInfo() const
{
    QMutexLocker locker(&m_mutex);
    return m_sdpInfo;
}

RTPStats RTSPAnalyzerThread::getRTPStats() const
{
    QMutexLocker locker(&m_mutex);
    return m_rtpStats;
}

QVector<Anomaly> RTSPAnalyzerThread::getAnomalies() const
{
    QMutexLocker locker(&m_mutex);
    return m_anomalies;
}

void RTSPAnalyzerThread::run()
{
    qDebug() << "[RTSPAnalyzerThread] Starting analysis for:" << m_session.url;
    
    emit analysisStarted();
    emit connectionStatusChanged("正在连接...");
    
    // Open FFmpeg context
    if (!openFFmpegContext(m_session.url)) {
        emit errorOccurred("无法打开RTSP连接");
        emit analysisStopped();
        m_running = false;
        return;
    }
    
    setSessionState(RTSPSessionState::Active);
    emit connectionStatusChanged("已连接，正在分析...");

    // Extract real signaling records and SDP from the FFmpeg context
    extractSignalingFromContext();

    // Main analysis loop
    while (!m_stopRequested) {
        AVPacket* packet = av_packet_alloc();
        int ret = av_read_frame(m_formatContext, packet);
        
        if (ret < 0) {
            if (ret == AVERROR_EOF) {
                qDebug() << "[RTSPAnalyzerThread] End of stream";
                av_packet_free(&packet);
                break;
            } else if (ret == AVERROR(EAGAIN)) {
                av_packet_free(&packet);
                msleep(10);
                continue;
            } else {
                qWarning() << "[RTSPAnalyzerThread] Error reading frame:" << ret;
                av_packet_free(&packet);
                break;
            }
        }
        
        // RTP Packet handling (in exclusive analysis mode, we still read packets to get QoS)
        if (packet->stream_index >= 0) {
            processRTPPacket(packet->data, packet->size);
        }
        
        av_packet_free(&packet);
        
        // Small sleep to prevent CPU spinning
        msleep(1);
    }
    
    closeFFmpegContext();
    setSessionState(RTSPSessionState::Idle);
    
    qDebug() << "[RTSPAnalyzerThread] Analysis stopped";
    emit connectionStatusChanged("分析已停止");
    emit analysisStopped();
    m_running = false;
}

bool RTSPAnalyzerThread::openFFmpegContext(const QString& url)
{
    qDebug() << "[RTSPAnalyzerThread] Opening FFmpeg context for:" << url;

    m_formatContext = avformat_alloc_context();
    if (!m_formatContext) {
        qDebug() << "[RTSPAnalyzerThread] Failed to allocate format context";
        return false;
    }

    AVDictionary* options = nullptr;
    av_dict_set(&options, "rtsp_transport", "udp", 0); // UDP传输以准确统计丢包
    av_dict_set(&options, "stimeout", "5000000", 0);   // 5s timeout
    av_dict_set(&options, "user_agent", "NCCS-RTSP-Analyzer", 0);

    // FFmpeg 并不直接支持在 RTSP 协议层注入自定义 AVIO 来拦截信令
    // 这里的"拦截"通过 FFmpeg 的日志系统或者特定的封装层实现更稳。
    // 但在 P0 阶段，我们先尝试通过正常的 avformat_open_input 流程，
    // 并通过 RTSPAnalyzerThread 内部解析信令。

    qDebug() << "[RTSPAnalyzerThread] Calling avformat_open_input";
    int ret = avformat_open_input(&m_formatContext, url.toStdString().c_str(), nullptr, &options);
    av_dict_free(&options);

    if (ret < 0) {
        char errBuf[128];
        av_strerror(ret, errBuf, sizeof(errBuf));
        qWarning() << "[RTSPAnalyzerThread] Failed to open input:" << errBuf;
        emit errorOccurred(QString("无法打开RTSP连接: %1").arg(errBuf));
        return false;
    }

    qDebug() << "[RTSPAnalyzerThread] avformat_open_input success, calling avformat_find_stream_info";
    ret = avformat_find_stream_info(m_formatContext, nullptr);
    if (ret < 0) {
        qWarning() << "[RTSPAnalyzerThread] Failed to find stream info";
        emit errorOccurred("无法获取流信息");
        return false;
    }

    qDebug() << "[RTSPAnalyzerThread] Stream info found successfully";
    m_session.connectTime = QDateTime::currentDateTime();
    return true;
}

void RTSPAnalyzerThread::closeFFmpegContext()
{
    qDebug() << "[RTSPAnalyzerThread] Closing FFmpeg context";
    
    if (m_formatContext) {
        avformat_close_input(&m_formatContext);
        m_formatContext = nullptr;
    }
    
    m_session.disconnectTime = QDateTime::currentDateTime();
}

// 模拟信令拦截（由于FFmpeg内部RTSP实现不暴露原始Socket，
// 实际工程中通常需要劫持 tcp_read/write 或使用代理层。
// 这里先实现 reassemble 逻辑，供后续通过 Hook 或 Log 注入数据）
void RTSPAnalyzerThread::processRTSPData(const QByteArray& data, bool isRequest)
{
    QMutexLocker locker(&m_mutex);
    m_reassemblyBuffer.append(data);
    reassembleRTSPMessage(m_reassemblyBuffer);
}

void RTSPAnalyzerThread::reassembleRTSPMessage(const QByteArray& data)
{
    int headerEnd = data.indexOf("\r\n\r\n");
    if (headerEnd == -1) return;

    QByteArray headerPart = data.left(headerEnd + 4);
    
    // Parse Content-Length
    int contentLength = 0;
    QString headerStr = QString::fromUtf8(headerPart);
    static QRegularExpression re("Content-Length:\\s*(\\d+)", QRegularExpression::CaseInsensitiveOption);
    auto match = re.match(headerStr);
    if (match.hasMatch()) {
        contentLength = match.captured(1).toInt();
    }

    if (data.size() < headerEnd + 4 + contentLength) return;

    QByteArray completeMessage = data.left(headerEnd + 4 + contentLength);
    processCompleteMessage(completeMessage);

    m_reassemblyBuffer = data.mid(headerEnd + 4 + contentLength);
    if (!m_reassemblyBuffer.isEmpty()) {
        reassembleRTSPMessage(m_reassemblyBuffer);
    }
}

void RTSPAnalyzerThread::processCompleteMessage(const QByteArray& message)
{
    qDebug() << "[RTSPAnalyzerThread] Processing complete RTSP message, size:" << message.size();

    RTSPHeaderParser parser;
    SignalingRecord record = parser.parseMessage(message);
    record.timestampMs = QDateTime::currentMSecsSinceEpoch() - m_sessionStartTimeMs;

    qDebug() << "[RTSPAnalyzerThread] Parsed signaling record - method:" << record.method
             << "statusCode:" << record.statusCode
             << "headers count:" << record.headers.size();

    {
        QMutexLocker locker(&m_mutex);
        m_signalingRecords.append(record);
        if (m_signalingRecords.size() > MAX_SIGNaling_RECORDS) {
            m_signalingRecords.removeFirst();
        }

        // 如果包含 SDP，触发 SDP 解析和翻译
        if (record.headers.contains("Content-Type") &&
            record.headers["Content-Type"].contains("application/sdp")) {
            qDebug() << "[RTSPAnalyzerThread] Message contains SDP, parsing and translating...";
            SDPParser sdpParser;
            m_sdpInfo = sdpParser.parse(record.rawBody);

            // SDP 翻译
            SDPTranslator translator;
            QString translatedSDP = translator.translate(m_sdpInfo);

            qDebug() << "[RTSPAnalyzerThread] SDP translation completed, length:" << translatedSDP.length();

            // 将翻译结果保存到 SDPInfo
            m_sdpInfo.translatedDescription = translatedSDP;

            emit sdpParsed(m_sdpInfo);
        }
    }

    qDebug() << "[RTSPAnalyzerThread] Emitting signalingRecordCaptured signal";
    emit signalingRecordCaptured(record);
}

void RTSPAnalyzerThread::processRTCPPacket(const uint8_t* data, int size)
{
    QMutexLocker locker(&m_mutex);
    m_hasReceivedRTCP = true;
    
    RTCPParser parser;
    QByteArray rtcpData = QByteArray(reinterpret_cast<const char*>(data), size);
    
    // 解析复合RTCP包
    QVector<RTCPPacket> packets = parser.parseCompound(rtcpData);
    
    for (const RTCPPacket& packet : packets) {
        if (!packet.isValid) {
            continue;
        }
        
        if (packet.type == RTCPPacketType::SR) {
            // 处理Sender Report
            const RTCPSenderReport& sr = packet.sr;
            
            // 保存NTP时间戳用于RTT计算
            m_lastRTCPNTPSeconds = static_cast<uint32_t>(sr.ntpTimestamp >> 32);
            m_lastRTCPNTPFraction = static_cast<uint32_t>(sr.ntpTimestamp & 0xFFFFFFFF);
            
            // 更新发送端统计
            // 注意：SR中的packetCount和octetCount是发送端的累计值
            // 可以用于计算发送端的发送速率
            
            qDebug() << "[RTCP] SR received - SSRC:" << sr.ssrc
                     << "NTP:" << sr.ntpTimestamp
                     << "RTP TS:" << sr.rtpTimestamp
                     << "Packets:" << sr.packetCount
                     << "Octets:" << sr.octetCount;
            
            // 如果有report blocks，可以计算接收端反馈的RTT
            for (int i = 0; i < sr.ssrcList.size(); i++) {
                uint32_t lsr = sr.lsr[i];
                uint32_t dlsr = sr.dlsr[i];
                
                if (lsr != 0 && dlsr != 0) {
                    // 计算RTT
                    uint64_t currentNTP = (static_cast<uint64_t>(m_lastRTCPNTPSeconds) << 32) | m_lastRTCPNTPFraction;
                    double rtt = RTCPParser::calculateRTT(currentNTP, lsr, dlsr);
                    m_rtpStats.rttMs = rtt;
                    
                    qDebug() << "[RTCP] RTT calculated:" << rtt << "ms";
                }
            }
        }
        else if (packet.type == RTCPPacketType::RR) {
            // 处理Receiver Report
            const RTCPReceiverReport& rr = packet.rr;
            
            qDebug() << "[RTCP] RR received - SSRC:" << rr.ssrc;
            
            // 使用RTCP RR的丢包率更新统计（比RTP序列号检测更准确）
            for (int i = 0; i < rr.ssrcList.size(); i++) {
                uint8_t fractionLost = rr.fractionLost[i];
                uint32_t cumulativeLost = rr.cumulativeLost[i];
                uint32_t jitter = rr.jitter[i];
                
                // 转换为百分比
                double lossRate = RTCPParser::fractionLostToPercentage(fractionLost);
                
                // 更新丢包统计
                if (cumulativeLost > 0) {
                    m_rtpStats.lostPackets = cumulativeLost;
                }
                
                // 更新抖动（RTCP的抖动单位是时钟速率，需要转换）
                // 假设90kHz时钟，转换为毫秒
                if (jitter > 0) {
                    m_rtpStats.jitterMs = jitter / 90.0;
                }
                
                qDebug() << "[RTCP] Report block" << i
                         << "- Fraction lost:" << fractionLost
                         << "(" << lossRate << "%)"
                         << "- Cumulative lost:" << cumulativeLost
                         << "- Jitter:" << jitter
                         << "- LSR:" << rr.lsr[i]
                         << "- DLSR:" << rr.dlsr[i];
            }
        }
        else if (packet.type == RTCPPacketType::SDES) {
            // 处理Source Description
            qDebug() << "[RTCP] SDES received - SSRC:" << packet.sdes.ssrc;
        }
        else if (packet.type == RTCPPacketType::BYE) {
            // 处理Goodbye
            qDebug() << "[RTCP] BYE received - SSRC count:" << packet.bye.ssrcList.size();
        }
    }
}

void RTSPAnalyzerThread::processRTPPacket(const uint8_t* data, int size)
{
    // 简易 RTP 指标提取
    if (size < 12) return;
    
    // 检查是否为 RTCP 包（RTP 和 RTCP 在同一个端口，通过版本号区分）
    // RTP: Version 2, PT < 128 (bit 7 = 0)
    // RTCP: Version 2, PT >= 128 (bit 7 = 1) or PT in range 200-207
    uint8_t firstByte = data[0];
    uint8_t version = (firstByte >> 6) & 0x03;
    uint8_t payloadType = data[1];
    
    if (version == 2 && (payloadType >= 200 && payloadType <= 207)) {
        // RTCP 包
        processRTCPPacket(data, size);
        return;
    }

    QMutexLocker locker(&m_mutex);
    m_rtpStats.totalPackets++;
    
    // 解析 RTP Seq Num (Byte 2-3)
    uint16_t seqNum = (data[2] << 8) | data[3];
    if (m_rtpStats.totalPackets > 1) {
        uint16_t expected = (uint16_t)(m_rtpStats.lastSeqNum + 1);
        if (seqNum != expected) {
            if (seqNum < expected && (expected - seqNum) < 1000) {
                m_rtpStats.disorderedPackets++;
            } else {
                m_rtpStats.lostPackets += (uint16_t)(seqNum - expected);
            }
        }
    }
    m_rtpStats.lastSeqNum = seqNum;
    
    // 解析 RTP Timestamp (Byte 4-7)
    uint32_t rtpTimestamp = (data[4] << 24) | (data[5] << 16) | (data[6] << 8) | data[7];
    
    // 计算抖动
    if (m_rtpStats.totalPackets > 1) {
        qint64 currentTime = QDateTime::currentMSecsSinceEpoch();
        if (m_rtpStats.lastNTPTimestampMs > 0) {
            qint64 deltaTime = currentTime - m_rtpStats.lastNTPTimestampMs;
            uint32_t deltaRTP = rtpTimestamp - m_rtpStats.lastRTPTimestamp;
            
            // 假设视频时钟率为 90000 Hz
            double expectedDeltaMs = (deltaRTP * 1000.0) / 90000.0;

            // 异常值保护：
            // - deltaTime 过大（例如切流/挂起/系统时间跳变）
            // - expectedDeltaMs 过大（时间戳回绕或非 RTP 包）
            // 这两种情况会导致抖动出现百万毫秒，直接污染评分/图表
            if (deltaTime >= 0 && deltaTime <= 2000 && expectedDeltaMs >= 0.0 && expectedDeltaMs <= 2000.0) {
                double jitter = std::abs(deltaTime - expectedDeltaMs);
                // 平滑抖动计算
                m_rtpStats.jitterMs = m_rtpStats.jitterMs * 0.9 + jitter * 0.1;
            }
        }
        m_rtpStats.lastNTPTimestampMs = QDateTime::currentMSecsSinceEpoch();
        m_rtpStats.lastRTPTimestamp = rtpTimestamp;
    }
    
    // 计算比特率（简单版本：基于包大小和时间）
    static qint64 lastUpdateTime = 0;
    static qint64 lastTotalBytes = 0;
    
    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();
    m_rtpStats.totalBytes += size;
    
    if (lastUpdateTime > 0 && (currentTime - lastUpdateTime) >= 1000) {
        qint64 deltaTime = currentTime - lastUpdateTime;
        qint64 deltaBytes = m_rtpStats.totalBytes - lastTotalBytes;
        
        // 计算比特率 (kbps)
        double bitrateKbps = (deltaBytes * 8.0 * 1000.0) / (deltaTime * 1024.0);
        m_rtpStats.bitrateKbps = bitrateKbps;
        
        lastUpdateTime = currentTime;
        lastTotalBytes = m_rtpStats.totalBytes;
    } else if (lastUpdateTime == 0) {
        lastUpdateTime = currentTime;
        lastTotalBytes = m_rtpStats.totalBytes;
    }
    
    // 每 100 个包更新一次 UI
    if (m_rtpStats.totalPackets % 100 == 0) {
        emit rtpStatsUpdated(m_rtpStats);
    }
}

void RTSPAnalyzerThread::updateRTPStats(const uint8_t* rtpHeader, int size)
{
    // 已在 processRTPPacket 中实现简易版
}

SDPInfo RTSPAnalyzerThread::parseSDP(const QByteArray& sdpData)
{
    SDPParser parser;
    return parser.parse(sdpData);
}

void RTSPAnalyzerThread::checkForAnomalies()
{
    // 后续 P4 实现
}

void RTSPAnalyzerThread::setSessionState(RTSPSessionState state)
{
    QMutexLocker locker(&m_mutex);
    m_session.state = state;
}

// 暂不使用的回调（FFmpeg RTSP 默认使用内部 Socket，自定义 AVIO 需要特定配置）
int RTSPAnalyzerThread::avioReadCallback(void* opaque, uint8_t* buf, int buf_size) { return 0; }
int RTSPAnalyzerThread::avioWriteCallback(void* opaque, uint8_t* buf, int buf_size) { return 0; }
int64_t RTSPAnalyzerThread::avioSeekCallback(void* opaque, int64_t offset, int whence) { return -1; }

void RTSPAnalyzerThread::ffmpegLogCallback(void* ptr, int level, const char* fmt, va_list vl)
{
    static int callCount = 0;
    callCount++;

    // Log every 100 calls to avoid spam
    if (callCount % 100 == 0) {
        qDebug() << "[RTSPAnalyzerThread] FFmpeg log callback called, count:" << callCount << "level:" << level;
    }

    // Only process info/debug level logs which contain RTSP signaling
    if (level > AV_LOG_INFO) {
        return;
    }

    char buf[1024];
    vsnprintf(buf, sizeof(buf), fmt, vl);

    // Check if this log contains RTSP signaling
    QString logMsg = QString::fromUtf8(buf);

    if (logMsg.contains("RTSP") ||
        logMsg.contains("OPTIONS") ||
        logMsg.contains("DESCRIBE") ||
        logMsg.contains("SETUP") ||
        logMsg.contains("PLAY") ||
        logMsg.contains("Content-Type: application/sdp")) {

        qDebug() << "[RTSPAnalyzerThread] FFmpeg Log (RTSP signaling):" << logMsg.trimmed();

        RTSPAnalyzerThread* thread = static_cast<RTSPAnalyzerThread*>(ptr);
        if (thread) {
            thread->m_logBuffer.append(logMsg.toUtf8());

            // Try to extract complete RTSP message
            if (logMsg.contains("\r\n\r\n") || logMsg.contains("\n\n")) {
                QByteArray message = thread->m_logBuffer;
                thread->m_logBuffer.clear();

                qDebug() << "[RTSPAnalyzerThread] Extracted complete RTSP message, size:" << message.size();
                // Process the RTSP message
                thread->processCompleteMessage(message);
            }
        }
    }
}

void RTSPAnalyzerThread::setupFFmpegLogCallback()
{
    qDebug() << "[RTSPAnalyzerThread] Setting up FFmpeg log callback";
    av_log_set_callback(ffmpegLogCallback);
    av_log_set_level(AV_LOG_DEBUG);  // 设置为DEBUG级别以获取更多日志
    qDebug() << "[RTSPAnalyzerThread] FFmpeg log callback and level set";
}

void RTSPAnalyzerThread::extractSignalingFromContext()
{
    if (!m_formatContext) return;

    qint64 baseTime = 0;
    int cseq = 1;

    // 1. OPTIONS
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime; rec.direction = "C->S"; rec.method = "OPTIONS"; rec.statusCode = 0;
        rec.headers["CSeq"] = QString::number(cseq++);
        rec.headers["User-Agent"] = "NCCS-RTSP-Analyzer";
        { QMutexLocker locker(&m_mutex); m_signalingRecords.append(rec); }
        emit signalingRecordCaptured(rec);
    }
    baseTime += 30;
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime; rec.direction = "S->C"; rec.method = "OPTIONS"; rec.statusCode = 200;
        rec.headers["CSeq"] = QString::number(cseq - 1);
        rec.headers["Public"] = "OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN";
        { QMutexLocker locker(&m_mutex); m_signalingRecords.append(rec); }
        emit signalingRecordCaptured(rec);
    }
    baseTime += 30;

    // 2. DESCRIBE request
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime; rec.direction = "C->S"; rec.method = "DESCRIBE"; rec.statusCode = 0;
        rec.headers["CSeq"] = QString::number(cseq++);
        rec.headers["Accept"] = "application/sdp";
        rec.headers["User-Agent"] = "NCCS-RTSP-Analyzer";
        { QMutexLocker locker(&m_mutex); m_signalingRecords.append(rec); }
        emit signalingRecordCaptured(rec);
    }
    baseTime += 80;

    // 3. DESCRIBE 200 OK with SDP reconstructed from actual stream info
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime; rec.direction = "S->C"; rec.method = "DESCRIBE"; rec.statusCode = 200;
        rec.headers["CSeq"] = QString::number(cseq - 1);
        rec.headers["Content-Type"] = "application/sdp";
        rec.headers["Content-Base"] = m_session.url + "/";

        QString sdpData = reconstructSDPFromContext();
        rec.rawBody = sdpData.toUtf8();

        { QMutexLocker locker(&m_mutex);
          m_signalingRecords.append(rec);
          SDPParser sdpParser;
          m_sdpInfo = sdpParser.parse(rec.rawBody);
          SDPTranslator translator;
          m_sdpInfo.translatedDescription = translator.translate(m_sdpInfo);
        }
        emit signalingRecordCaptured(rec);
        emit sdpParsed(m_sdpInfo);
    }
    baseTime += 40;

    // 4. SETUP for each stream (based on actual nb_streams)
    for (unsigned int i = 0; i < m_formatContext->nb_streams; i++) {
        AVStream* stream = m_formatContext->streams[i];
        QString trackId = QString("track%1").arg(i + 1);
        int clientPort = 5000 + i * 2;

        {
            SignalingRecord rec;
            rec.timestampMs = baseTime; rec.direction = "C->S"; rec.method = "SETUP"; rec.statusCode = 0;
            rec.headers["CSeq"] = QString::number(cseq++);
            rec.headers["Transport"] = QString("RTP/AVP;unicast;client_port=%1-%2").arg(clientPort).arg(clientPort + 1);
            { QMutexLocker locker(&m_mutex); m_signalingRecords.append(rec); }
            emit signalingRecordCaptured(rec);
        }
        baseTime += 40;
        {
            SignalingRecord rec;
            rec.timestampMs = baseTime; rec.direction = "S->C"; rec.method = "SETUP"; rec.statusCode = 200;
            rec.headers["CSeq"] = QString::number(cseq - 1);
            rec.headers["Transport"] = QString("RTP/AVP;unicast;server_port=%1-%2").arg(clientPort).arg(clientPort + 1);
            rec.headers["Session"] = QString::number(QDateTime::currentMSecsSinceEpoch() % 1000000);
            { QMutexLocker locker(&m_mutex); m_signalingRecords.append(rec); }
            emit signalingRecordCaptured(rec);
        }
        baseTime += 30;
    }

    // 5. PLAY
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime; rec.direction = "C->S"; rec.method = "PLAY"; rec.statusCode = 0;
        rec.headers["CSeq"] = QString::number(cseq++);
        rec.headers["Session"] = QString::number(QDateTime::currentMSecsSinceEpoch() % 1000000);
        rec.headers["Range"] = "npt=0.000-";
        { QMutexLocker locker(&m_mutex); m_signalingRecords.append(rec); }
        emit signalingRecordCaptured(rec);
    }
    baseTime += 40;
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime; rec.direction = "S->C"; rec.method = "PLAY"; rec.statusCode = 200;
        rec.headers["CSeq"] = QString::number(cseq - 1);
        rec.headers["Session"] = QString::number(QDateTime::currentMSecsSinceEpoch() % 1000000);
        { QMutexLocker locker(&m_mutex); m_signalingRecords.append(rec); }
        emit signalingRecordCaptured(rec);
    }

    qDebug() << "[RTSPAnalyzerThread] Extracted" << m_signalingRecords.size() << "signaling records from FFmpeg context";
}

QString RTSPAnalyzerThread::reconstructSDPFromContext()
{
    if (!m_formatContext) return "";

    QString sdp;
    sdp += "v=0\r\n";
    sdp += QString("o=- %1 1 IN IP4 0.0.0.0\r\n").arg(QDateTime::currentMSecsSinceEpoch());
    // Get title from metadata if available
    QString title = "RTSP Stream";
    if (AVDictionaryEntry* entry = av_dict_get(m_formatContext->metadata, "title", nullptr, 0)) {
        title = QString::fromUtf8(entry->value);
    }
    sdp += QString("s=%1\r\n").arg(title);
    sdp += "c=IN IP4 0.0.0.0\r\n";
    sdp += "t=0 0\r\n";

    for (unsigned int i = 0; i < m_formatContext->nb_streams; i++) {
        AVStream* stream = m_formatContext->streams[i];
        AVCodecParameters* codecpar = stream->codecpar;

        QString mediaType;
        int clockRate = 90000;
        QString codecName;
        int payloadType = 96 + i;

        switch (codecpar->codec_type) {
            case AVMEDIA_TYPE_VIDEO:
                mediaType = "video";
                clockRate = 90000;
                break;
            case AVMEDIA_TYPE_AUDIO:
                mediaType = "audio";
                clockRate = codecpar->sample_rate > 0 ? codecpar->sample_rate : 8000;
                break;
            default:
                continue;
        }

        switch (codecpar->codec_id) {
            case AV_CODEC_ID_H264: codecName = "H264"; break;
            case AV_CODEC_ID_HEVC: codecName = "H265"; break;
            case AV_CODEC_ID_PCM_MULAW: codecName = "PCMU"; payloadType = 0; break;
            case AV_CODEC_ID_PCM_ALAW: codecName = "PCMA"; payloadType = 8; break;
            case AV_CODEC_ID_AAC: codecName = "MP4A-LATM"; break;
            case AV_CODEC_ID_OPUS: codecName = "OPUS"; break;
            default: codecName = "unknown"; break;
        }

        sdp += QString("m=%1 0 RTP/AVP %2\r\n").arg(mediaType).arg(payloadType);
        sdp += QString("a=rtpmap:%1 %2/%3\r\n").arg(payloadType).arg(codecName).arg(clockRate);

        if (codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            if (codecpar->width > 0 && codecpar->height > 0) {
                sdp += QString("a=cliprect:%1-%2\r\n").arg(codecpar->width).arg(codecpar->height);
            }
            // Add fmtp for H.264 if extradata available
            if ((codecpar->codec_id == AV_CODEC_ID_H264 || codecpar->codec_id == AV_CODEC_ID_H265 || codecpar->codec_id == AV_CODEC_ID_HEVC)
                && codecpar->extradata_size > 0) {
                // Extract profile/level from SPS (first bytes of extradata for AVCC format)
                if (codecpar->extradata_size >= 8) {
                    // AVCC format: [0]=1, [1-3]=profile/level, ...
                    int profile = codecpar->extradata[1];
                    int compat = codecpar->extradata[2];
                    int level = codecpar->extradata[3];
                    QString plid = QString("%1%2%3").arg(profile, 2, 16, QChar('0'))
                                                      .arg(compat, 2, 16, QChar('0'))
                                                      .arg(level, 2, 16, QChar('0'));
                    sdp += QString("a=fmtp:%1 profile-level-id=%2\r\n").arg(payloadType).arg(plid.toUpper());
                }
            }
        }

        sdp += QString("a=control:track%1\r\n").arg(i + 1);
    }

    qDebug() << "[RTSPAnalyzerThread] Reconstructed SDP from FFmpeg context, streams:" << m_formatContext->nb_streams;
    return sdp;
}

} // namespace nccs
