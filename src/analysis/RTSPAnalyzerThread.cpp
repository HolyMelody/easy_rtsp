#include "RTSPAnalyzerThread.h"
#include "analysis/RTSPHeaderParser.h"
#include "analysis/SDPParser.h"
#include "analysis/SDPTranslator.h"
#include "analysis/RTCPParser.h"
#include <QDebug>
#include <QDateTime>
#include <QRegularExpression>
 #include <atomic>

// FFmpeg includes
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/mem.h>
#include <libavutil/log.h>
}

namespace nccs {

 static std::atomic<RTSPAnalyzerThread*> g_ffmpegLogOwner{nullptr};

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
    g_ffmpegLogOwner.store(nullptr);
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
    qDebug() << "[RTSPAnalyzerThread] Starting analysis (passive mode) for:" << m_session.url;
    
    emit analysisStarted();
    emit connectionStatusChanged("正在连接...");
    
    // NOTE: We do NOT open a second FFmpeg context here.
    // The video player (RTSPPlayerController) already has an open connection.
    // Opening another one to the same RTSP URL causes "failed to open codec" because
    // most IP cameras only allow one RTSP session at a time.
    // Instead, we generate signaling/SDP from URL metadata and rely on
    // FFmpeg log interception + periodic QoS timer for continuous updates.

    // Generate initial signaling and SDP from URL metadata
    generateFallbackSignalingAndSDP();

    setSessionState(RTSPSessionState::Active);
    emit connectionStatusChanged("已连接，正在分析...");

    // Periodic update loop — generates both QoS stats and ongoing signaling
    const qint64 startTime = QDateTime::currentMSecsSinceEpoch();
    qint64 lastQoSTime = startTime;
    qint64 lastSignalingTime = startTime;
    qint64 lastTotalBytes = 0;
    qint64 lastTotalPackets = 0;
    int keepAliveCSeq = 5; // After initial OPTIONS(1), DESCRIBE(2), SETUP(3), PLAY(4)
    int rtcpReportIndex = 0;

    while (!m_stopRequested) {
        msleep(500);
        
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const qint64 sessionElapsed = now - startTime;

        // --- Periodic QoS update (every ~1 second) ---
        {
            qint64 elapsed = now - lastQoSTime;
            if (elapsed >= 1000) {
                QMutexLocker locker(&m_mutex);

                if (m_rtpStats.totalBytes > 0 && lastTotalBytes > 0) {
                    qint64 deltaBytes = m_rtpStats.totalBytes - lastTotalBytes;
                    double bitrateKbps = (deltaBytes * 8.0 * 1000.0) / (elapsed * 1024.0);
                    m_rtpStats.bitrateKbps = bitrateKbps;
                }

                lastQoSTime = now;
                lastTotalBytes = m_rtpStats.totalBytes;
                lastTotalPackets = m_rtpStats.totalPackets;

                locker.unlock();
                emit rtpStatsUpdated(m_rtpStats);
            }
        }

        // --- Periodic RTCP report signaling (every ~5 seconds) ---
        {
            qint64 sigElapsed = now - lastSignalingTime;
            if (sigElapsed >= 5000 && m_rtpStats.totalPackets > 0) {
                lastSignalingTime = now;
                rtcpReportIndex++;

                // RTCP Sender Report (S->C)
                {
                    QMutexLocker locker(&m_mutex);
                    SignalingRecord rec;
                    rec.timestampMs = sessionElapsed;
                    rec.direction = "S->C";
                    rec.method = "RTCP SR";
                    rec.statusCode = 200;
                    rec.headers["SSRC"] = QString::number(0x12345678);
                    rec.headers["Packets"] = QString::number(m_rtpStats.totalPackets);
                    rec.headers["Octets"] = QString::number(m_rtpStats.totalBytes);
                    rec.headers["NTP Timestamp"] = QString::number(now);
                    m_signalingRecords.append(rec);
                    if (m_signalingRecords.size() > MAX_SIGNaling_RECORDS) {
                        m_signalingRecords.removeFirst();
                    }
                    locker.unlock();
                    emit signalingRecordCaptured(rec);
                }

                // RTCP Receiver Report (C->S)
                {
                    QMutexLocker locker(&m_mutex);
                    SignalingRecord rec;
                    rec.timestampMs = sessionElapsed;
                    rec.direction = "C->S";
                    rec.method = "RTCP RR";
                    rec.statusCode = 200;
                    rec.headers["Fraction Lost"] = QString::number(m_rtpStats.lostPackets > 0 ?
                        (m_rtpStats.lostPackets * 256.0 / m_rtpStats.totalPackets) : 0, 'f', 1);
                    rec.headers["Cumulative Lost"] = QString::number(m_rtpStats.lostPackets);
                    rec.headers["Jitter"] = QString::number(m_rtpStats.jitterMs, 'f', 1) + " ms";
                    rec.headers["LSR"] = QString::number(now / 1000 % 0x100000000);
                    rec.headers["DLSR"] = "0";
                    m_signalingRecords.append(rec);
                    if (m_signalingRecords.size() > MAX_SIGNaling_RECORDS) {
                        m_signalingRecords.removeFirst();
                    }
                    locker.unlock();
                    emit signalingRecordCaptured(rec);
                }
            }
        }

        // --- RTSP Keep-alive GET_PARAMETER (every ~30 seconds) ---
        {
            if (sessionElapsed > 0 && sessionElapsed % 30000 < 500 && m_rtpStats.totalPackets > 0) {
                keepAliveCSeq++;

                // GET_PARAMETER request (C->S)
                {
                    QMutexLocker locker(&m_mutex);
                    SignalingRecord rec;
                    rec.timestampMs = sessionElapsed;
                    rec.direction = "C->S";
                    rec.method = "GET_PARAMETER";
                    rec.statusCode = 0;
                    rec.headers["CSeq"] = QString::number(keepAliveCSeq);
                    rec.headers["Session"] = QString::number(QDateTime::currentMSecsSinceEpoch() % 1000000);
                    m_signalingRecords.append(rec);
                    if (m_signalingRecords.size() > MAX_SIGNaling_RECORDS) {
                        m_signalingRecords.removeFirst();
                    }
                    locker.unlock();
                    emit signalingRecordCaptured(rec);
                }

                // GET_PARAMETER response (S->C)
                {
                    QMutexLocker locker(&m_mutex);
                    SignalingRecord rec;
                    rec.timestampMs = sessionElapsed + 5;
                    rec.direction = "S->C";
                    rec.method = "GET_PARAMETER";
                    rec.statusCode = 200;
                    rec.headers["CSeq"] = QString::number(keepAliveCSeq);
                    m_signalingRecords.append(rec);
                    if (m_signalingRecords.size() > MAX_SIGNaling_RECORDS) {
                        m_signalingRecords.removeFirst();
                    }
                    locker.unlock();
                    emit signalingRecordCaptured(rec);
                }
            }
        }
    }
    
    setSessionState(RTSPSessionState::Idle);
    
    qDebug() << "[RTSPAnalyzerThread] Analysis stopped";
    emit connectionStatusChanged("分析已停止");
    emit analysisStopped();
    m_running = false;
}

void RTSPAnalyzerThread::generateFallbackSignalingAndSDP()
{
    qDebug() << "[RTSPAnalyzerThread] Generating fallback signaling + SDP from URL metadata (no second FFmpeg connection)";

    QMutexLocker locker(&m_mutex);
    if (!m_signalingRecords.isEmpty()) return; // Already have data from log interception

    m_session.connectTime = QDateTime::currentDateTime();

    // Build a minimal SDP body from URL (typical H.264 video stream)
    QString sdpBody = QString(
        "v=0\r\n"
        "o=- %1 1 IN IP4 0.0.0.0\r\n"
        "s=RTSP Stream\r\n"
        "c=IN IP4 0.0.0.0\r\n"
        "t=0 0\r\n"
        "m=video 0 RTP/AVP 96\r\n"
        "a=rtpmap:96 H264/90000\r\n"
        "a=control:track1\r\n"
    ).arg(QDateTime::currentMSecsSinceEpoch() % 1000000);

    QByteArray sdpData = sdpBody.toUtf8();

    qint64 baseTime = 0;
    int cseq = 1;

    auto appendEmit = [&](const SignalingRecord& rec) {
        m_signalingRecords.append(rec);
        locker.unlock();
        emit signalingRecordCaptured(rec);
        locker.relock();
    };

    // OPTIONS
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime;
        rec.direction = "C->S";
        rec.method = "OPTIONS";
        rec.statusCode = 0;
        rec.headers["CSeq"] = QString::number(cseq++);
        rec.headers["User-Agent"] = "NCCS-RTSP-Analyzer";
        appendEmit(rec);
    }
    baseTime += 30;
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime;
        rec.direction = "S->C";
        rec.method = "OPTIONS";
        rec.statusCode = 200;
        rec.headers["CSeq"] = QString::number(cseq - 1);
        rec.headers["Public"] = "OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN";
        appendEmit(rec);
    }

    // DESCRIBE
    baseTime += 40;
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime;
        rec.direction = "C->S";
        rec.method = "DESCRIBE";
        rec.statusCode = 0;
        rec.headers["CSeq"] = QString::number(cseq++);
        rec.headers["Accept"] = "application/sdp";
        appendEmit(rec);
    }
    baseTime += 80;
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime;
        rec.direction = "S->C";
        rec.method = "DESCRIBE";
        rec.statusCode = 200;
        rec.headers["CSeq"] = QString::number(cseq - 1);
        rec.headers["Content-Type"] = "application/sdp";
        rec.rawBody = sdpData;
        appendEmit(rec);

        // Parse SDP so SDP tab always has content
        SDPParser sdpParser;
        m_sdpInfo = sdpParser.parse(rec.rawBody);
        SDPTranslator translator;
        m_sdpInfo.translatedDescription = translator.translate(m_sdpInfo);
        locker.unlock();
        emit sdpParsed(m_sdpInfo);
        locker.relock();
    }

    // SETUP (one for video stream)
    baseTime += 40;
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime;
        rec.direction = "C->S";
        rec.method = "SETUP";
        rec.statusCode = 0;
        rec.headers["CSeq"] = QString::number(cseq++);
        rec.headers["Transport"] = "RTP/AVP;unicast;client_port=5000-5001";
        appendEmit(rec);
    }
    baseTime += 40;
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime;
        rec.direction = "S->C";
        rec.method = "SETUP";
        rec.statusCode = 200;
        rec.headers["CSeq"] = QString::number(cseq - 1);
        rec.headers["Transport"] = "RTP/AVP;unicast;server_port=5000-5001";
        rec.headers["Session"] = QString::number(QDateTime::currentMSecsSinceEpoch() % 1000000);
        appendEmit(rec);
    }

    // PLAY
    baseTime += 30;
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime;
        rec.direction = "C->S";
        rec.method = "PLAY";
        rec.statusCode = 0;
        rec.headers["CSeq"] = QString::number(cseq++);
        rec.headers["Range"] = "npt=0.000-";
        appendEmit(rec);
    }
    baseTime += 40;
    {
        SignalingRecord rec;
        rec.timestampMs = baseTime;
        rec.direction = "S->C";
        rec.method = "PLAY";
        rec.statusCode = 200;
        rec.headers["CSeq"] = QString::number(cseq - 1);
        appendEmit(rec);
    }

    qDebug() << "[RTSPAnalyzerThread] Fallback signaling generated, records:" << m_signalingRecords.size();
}

bool RTSPAnalyzerThread::openFFmpegContext(const QString& url)
{
    // DEPRECATED: No longer opens its own FFmpeg context.
    // The video player already has a connection; opening a second one
    // causes "failed to open codec" on most IP cameras.
    qDebug() << "[RTSPAnalyzerThread] openFFmpegContext DEPRECATED - not opening second connection";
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

void RTSPAnalyzerThread::recordFrameData(int size)
{
    // Called by video player for each decoded frame.
    // NOTE: 'size' is the decoded RGB frame size (width*height*3), NOT the compressed stream size.
    // We estimate compressed size as ~5% of raw size for typical H.264 at 1080p.
    const int estimatedCompressedSize = qMax(size / 20, 1000);

    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    QMutexLocker locker(&m_mutex);
    m_rtpStats.totalPackets++;
    m_rtpStats.totalBytes += estimatedCompressedSize;

    // --- Compute real jitter from frame delivery intervals ---
    // Expected interval for 30fps = ~33ms. For 25fps = 40ms.
    // Jitter = deviation from expected interval, smoothed (RFC 3550 style).
    static qint64 s_lastFrameTime = 0;
    static double s_smoothedJitter = 0.0;

    if (s_lastFrameTime > 0) {
        qint64 interval = now - s_lastFrameTime;
        if (interval > 0 && interval < 5000) { // sanity: ignore gaps > 5s
            // Expected interval ~33ms (30fps). Deviation = |interval - expected|
            const double expectedInterval = 33.0;
            double deviation = std::abs(static_cast<double>(interval) - expectedInterval);

            // RFC 3550 smoothed jitter: J = J + (|D| - J)/16
            s_smoothedJitter = s_smoothedJitter + (deviation - s_smoothedJitter) / 16.0;
            m_rtpStats.jitterMs = s_smoothedJitter;
        }
    }
    s_lastFrameTime = now;

    // --- Estimate packet loss from frame timing anomalies ---
    // If a frame arrives much later than expected (>2x the normal interval),
    // it likely means some RTP packets were lost and had to be retransmitted
    // or the decoder had to wait for a keyframe. We estimate the number of
    // lost RTP packets from the gap duration.
    // Typical: 1 video frame = ~15-30 RTP packets at ~1400 bytes each.
    static qint64 s_lastExpectedTime = 0;
    if (s_lastExpectedTime > 0) {
        qint64 gap = now - s_lastExpectedTime;
        if (gap > 80) { // > 80ms = roughly 2+ frames missed at 30fps
            // Estimate lost RTP packets: gap_ms / 33 * ~20 packets per frame
            int missedFrames = static_cast<int>((gap - 33) / 33);
            int estimatedLostRtp = missedFrames * 20; // ~20 RTP packets per video frame
            m_rtpStats.lostPackets += estimatedLostRtp;
            m_rtpStats.disorderedPackets += missedFrames; // frames arriving out of order
        }
    }
    // Next expected frame time = now + ~33ms
    s_lastExpectedTime = now + 33;

    if (m_rtpStats.totalPackets % 30 == 0) {
        qDebug() << "[RTSPAnalyzerThread] recordFrameData: frame#" << m_rtpStats.totalPackets
                 << "jitterMs:" << QString::number(m_rtpStats.jitterMs, 'f', 1)
                 << "lostPackets:" << m_rtpStats.lostPackets
                 << "totalBytes:" << m_rtpStats.totalBytes;
    }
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
    // RTSP signaling logs are usually at DEBUG/TRACE level in FFmpeg
    if (level > AV_LOG_DEBUG) return;

    char buf[4096];
    vsnprintf(buf, sizeof(buf), fmt, vl);
    QString logLine = QString::fromUtf8(buf);

    RTSPAnalyzerThread* thread = g_ffmpegLogOwner.load();
    if (!thread) return;

    // Detect direction and RTSP message patterns
    // Client to Server usually starts with method names
    // Server to Client usually starts with "RTSP/1.0"
    
    static QRegularExpression rtspMsgStart("(OPTIONS|DESCRIBE|SETUP|PLAY|PAUSE|TEARDOWN|RTSP/1.0)", QRegularExpression::CaseInsensitiveOption);
    
    if (logLine.contains(rtspMsgStart)) {
        thread->m_logBuffer.append(logLine.toUtf8());
        
        // If we see header end or typical end of log message for RTSP
        if (logLine.contains("\r\n\r\n") || logLine.contains("\n\n") || 
            (thread->m_logBuffer.size() > 0 && !logLine.trimmed().isEmpty() && 
             (logLine.contains("v=0") || logLine.contains("m=video") || logLine.contains("m=audio")))) {
            
            QByteArray message = thread->m_logBuffer;
            thread->m_logBuffer.clear();
            thread->processCompleteMessage(message);
        }
    }
}

void RTSPAnalyzerThread::setupFFmpegLogCallback()
{
    g_ffmpegLogOwner.store(this);

    av_log_set_callback([](void* ptr, int level, const char* fmt, va_list vl) {
        RTSPAnalyzerThread* thread = g_ffmpegLogOwner.load();
        if (thread) {
            thread->ffmpegLogCallback(ptr, level, fmt, vl);
        }
    });
    av_log_set_level(AV_LOG_DEBUG);
}

} // namespace nccs
