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

void RTSPAnalyzerThread::drainFfmpegRtspLogs()
{
    QVector<QPair<qint64, QByteArray>> local;
    {
        QMutexLocker locker(&m_ffmpegLogMutex);
        if (m_ffmpegLogQueue.isEmpty()) {
            return;
        }
        local = std::move(m_ffmpegLogQueue);
        m_ffmpegLogQueue.clear();
    }

    // Track the earliest enqueue timestamp for the current message being assembled
    static qint64 currentMsgEnqueueTime = 0;

    static QRegularExpression rePrefix("^\\[rtsp @ [0-9a-fA-F]+\\] ", QRegularExpression::CaseInsensitiveOption);
    static QRegularExpression reLine("line='(.*)'");
    static QRegularExpression reMethod("^(OPTIONS|DESCRIBE|SETUP|PLAY|PAUSE|TEARDOWN|GET_PARAMETER|SET_PARAMETER|ANNOUNCE|RECORD)\\s+");
    static QRegularExpression reResponse("^RTSP/1\\.[012]\\s+\\d{3}");

    for (const auto& item : local) {
        qint64 enqueueTime = item.first;
        const QByteArray& b = item.second;

        // CRITICAL: Trim trailing whitespace (especially \n from vsnprintf) before splitting.
        // Without this, each line='...' entry produces a spurious empty string after split,
        // which immediately flushes the message buffer with only the status line — no headers.
        QString logLine = QString::fromUtf8(b).trimmed();
        logLine.replace("\r\n", "\n");

        // --- Handle SDP body from FFmpeg's "SDP:" log entry ---
        // FFmpeg outputs the SDP body in a separate av_log call like:
        //   [rtsp @ xxx] SDP:\nv=0\r\no=...\r\ns=...\r\n...
        QString noPrefix = logLine;
        noPrefix.remove(rePrefix);

        if (noPrefix.startsWith("SDP:")) {
            QString sdpContent = noPrefix.mid(4);  // everything after "SDP:"
            sdpContent.replace("\n", "\r\n");       // normalize line endings

            if (m_waitingForSdpBody && !m_logBuffer.isEmpty()) {
                // Append SDP body to pending DESCRIBE response and flush
                m_logBuffer.append(sdpContent.toUtf8());
                m_waitingForSdpBody = false;
                QByteArray message = m_logBuffer;
                m_logBuffer.clear();
                processCompleteMessage(message, currentMsgEnqueueTime);
            } else {
                // SDP arrived independently (response already flushed) — parse directly
                m_waitingForSdpBody = false;
                SDPParser sdpParser;
                SDPInfo sdpInfo = sdpParser.parse(sdpContent.toUtf8());
                SDPTranslator translator;
                QString translatedSDP = translator.translate(sdpInfo);
                sdpInfo.translatedDescription = translatedSDP;
                {
                    QMutexLocker locker(&m_mutex);
                    m_sdpInfo = sdpInfo;
                }
                emit sdpParsed(m_sdpInfo);
            }
            continue;  // skip line-by-line processing for this entry
        }

        const QStringList lines = logLine.split('\n');

        for (QString content : lines) {
            content.remove(rePrefix);
            const QString trimmed = content.trimmed();

            // Skip FFmpeg's own SDP field debug output (e.g. "sdp: s='...'")
            if (trimmed.startsWith("sdp: ")) {
                continue;
            }

            if (trimmed == "Sending:") {
                m_ffmpegLogDirection.store(1, std::memory_order_relaxed);
                continue;
            }
            if (trimmed == "Received:") {
                m_ffmpegLogDirection.store(2, std::memory_order_relaxed);
                continue;
            }

            // Direct method/response line (from "Sending:" multi-line entries)
            if (content.contains(reMethod) || content.contains(reResponse)) {
                if (!m_logBuffer.isEmpty()) {
                    QByteArray message = m_logBuffer;
                    m_logBuffer.clear();
                    m_waitingForSdpBody = false;
                    processCompleteMessage(message, currentMsgEnqueueTime);
                }
                currentMsgEnqueueTime = enqueueTime;  // mark start of new message
                m_logBuffer.append(trimmed.toUtf8());
                m_logBuffer.append("\r\n");
                continue;
            }

            {
                // "line='...'" format from FFmpeg's RTSP parser (used for replies)
                auto lineMatch = reLine.match(content);
                if (lineMatch.hasMatch()) {
                    const QString headerLine = lineMatch.captured(1);

                    // Status line in line= format → start new message
                    if (headerLine.contains(reResponse)) {
                        if (!m_logBuffer.isEmpty()) {
                            QByteArray message = m_logBuffer;
                            m_logBuffer.clear();
                            m_waitingForSdpBody = false;
                            processCompleteMessage(message, currentMsgEnqueueTime);
                        }
                        currentMsgEnqueueTime = enqueueTime;  // mark start of new message
                        m_logBuffer.append(headerLine.toUtf8());
                        m_logBuffer.append("\r\n");
                        continue;
                    }

                    // Method line in line= format → start new message
                    if (headerLine.contains(reMethod)) {
                        if (!m_logBuffer.isEmpty()) {
                            QByteArray message = m_logBuffer;
                            m_logBuffer.clear();
                            m_waitingForSdpBody = false;
                            processCompleteMessage(message, currentMsgEnqueueTime);
                        }
                        currentMsgEnqueueTime = enqueueTime;  // mark start of new message
                        m_logBuffer.append(headerLine.toUtf8());
                        m_logBuffer.append("\r\n");
                        continue;
                    }

                    // Empty line in line= format → end of headers
                    if (headerLine.isEmpty()) {
                        if (!m_logBuffer.isEmpty()) {
                            // Check if this response expects an SDP body
                            if (m_logBuffer.contains("application/sdp")) {
                                // Don't flush yet — wait for SDP: log entry
                                m_logBuffer.append("\r\n");  // empty line between headers and body
                                m_waitingForSdpBody = true;
                            } else {
                                QByteArray message = m_logBuffer;
                                m_logBuffer.clear();
                                processCompleteMessage(message, currentMsgEnqueueTime);
                            }
                        }
                        continue;
                    }

                    // SDP body lines in line= format
                    if (headerLine.startsWith("v=") || headerLine.startsWith("m=") || headerLine.startsWith("a=") ||
                        headerLine.startsWith("c=") || headerLine.startsWith("o=") || headerLine.startsWith("s=") ||
                        headerLine.startsWith("t=") || headerLine.startsWith("b=") || headerLine.startsWith("r=")) {
                        if (!m_logBuffer.isEmpty()) {
                            m_logBuffer.append(headerLine.toUtf8());
                            m_logBuffer.append("\r\n");
                        }
                        continue;
                    }

                    // Normal header line in line= format
                    if (!m_logBuffer.isEmpty()) {
                        m_logBuffer.append(headerLine.toUtf8());
                        m_logBuffer.append("\r\n");
                    }
                    continue;
                }

                // Direct header line (e.g. "CSeq: 1" from Sending: multi-line entries)
                if (!m_logBuffer.isEmpty() && content.contains(':') && !content.startsWith("Sending") && !content.startsWith("Received")) {
                    m_logBuffer.append(trimmed.toUtf8());
                    m_logBuffer.append("\r\n");
                    continue;
                }

                // Empty line = end of message (from Sending: multi-line entries)
                if (!m_logBuffer.isEmpty() && trimmed.isEmpty()) {
                    if (m_logBuffer.contains("application/sdp")) {
                        m_logBuffer.append("\r\n");
                        m_waitingForSdpBody = true;
                    } else {
                        QByteArray message = m_logBuffer;
                        m_logBuffer.clear();
                        processCompleteMessage(message, currentMsgEnqueueTime);
                    }
                    continue;
                }

                // SDP body line (direct format)
                if (!m_logBuffer.isEmpty() && (content.startsWith("v=") || content.startsWith("m=") || content.startsWith("a=") ||
                    content.startsWith("c=") || content.startsWith("o=") || content.startsWith("s=") ||
                    content.startsWith("t=") || content.startsWith("b=") || content.startsWith("r="))) {
                    m_logBuffer.append(trimmed.toUtf8());
                    m_logBuffer.append("\r\n");
                    continue;
                }
            }
        }
    }
}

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
    m_waitingForSdpBody = false;
    m_cseqTimestamps.clear();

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

StreamMetadata RTSPAnalyzerThread::getStreamMetadata() const
{
    QMutexLocker locker(&m_mutex);
    return m_metadata;
}

QVector<NALUInfo> RTSPAnalyzerThread::getNaluRecords() const
{
    QMutexLocker locker(&m_mutex);
    return m_naluRecords;
}

void RTSPAnalyzerThread::run()
{
    qDebug() << "[RTSPAnalyzerThread] Starting analysis (passive mode) for:" << m_session.url;
    
    emit analysisStarted();
    emit connectionStatusChanged("正在连接...");
    
    // NOTE: We do NOT open a second FFmpeg context here.
    // The video player (RTSPPlayerController) already has an open connection.
    // We rely on FFmpeg log interception for real RTSP signaling capture.
    // No fake/fallback data is generated — only real captured data is shown.

    setSessionState(RTSPSessionState::Active);
    emit connectionStatusChanged("已连接，正在分析...");

    // Periodic update loop — QoS stats and anomaly detection only
    const qint64 startTime = QDateTime::currentMSecsSinceEpoch();
    qint64 lastQoSTime = startTime;
    qint64 lastTotalBytes = 0;
    qint64 lastTotalPackets = 0;

    while (!m_stopRequested) {
        msleep(500);
        
        const qint64 now = QDateTime::currentMSecsSinceEpoch();

        // Drain FFmpeg TRACE RTSP logs and convert into signaling records
        drainFfmpegRtspLogs();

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

        // --- Periodic anomaly detection (every ~5 seconds) ---
        {
            static qint64 s_lastAnomalyTime = 0;
            if (now - s_lastAnomalyTime >= 5000) {
                s_lastAnomalyTime = now;
                checkForAnomalies();
            }
        }
    }
    
    setSessionState(RTSPSessionState::Idle);
    
    qDebug() << "[RTSPAnalyzerThread] Analysis stopped";
    emit connectionStatusChanged("分析已停止");
    emit analysisStopped();
    m_running = false;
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

void RTSPAnalyzerThread::metadataUpdated(const nccs::StreamMetadata& metadata)
{
    {
        QMutexLocker locker(&m_mutex);
        m_metadata = metadata;
    }
    emit metadataReady(0, metadata); // channelId 0 for now
}

void RTSPAnalyzerThread::recordFrameData(int size, qint64 pts, bool isAudio, bool isKeyFrame, int pictType)
{
    // Called by video player for each decoded frame.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    QMutexLocker locker(&m_mutex);

    if (isAudio) {
        m_rtpStats.lastAudioPTS = pts;
    } else {
        m_rtpStats.totalPackets++;
        m_rtpStats.lastVideoPTS = pts;

        // --- Generate NALU record from decoded frame info ---
        NALUInfo nalu;
        nalu.timestampMs = now - m_sessionStartTimeMs;
        nalu.size = size;
        nalu.isKeyFrame = isKeyFrame;
        
        // Map FFmpeg pictType to NALUType
        // AV_PICTURE_TYPE_I = 1, AV_PICTURE_TYPE_P = 2, AV_PICTURE_TYPE_B = 3
        if (isKeyFrame || pictType == 1) {
            nalu.type = NALUType::IDR;
            nalu.typeName = "IDR (Key)";
        } else if (pictType == 3) {
            nalu.type = NALUType::B_Slice;
            nalu.typeName = "B Slice";
        } else {
            nalu.type = NALUType::P_Slice;
            nalu.typeName = "P Slice";
        }
        
        m_naluRecords.append(nalu);
        if (m_naluRecords.size() > 1000) {
            m_naluRecords.removeFirst();
        }
        emit naluCaptured(nalu);
        
        // Estimate compressed size
        const int estimatedCompressedSize = qMax(size / 20, 1000);
        m_rtpStats.totalBytes += estimatedCompressedSize;

        // --- Compute real jitter from frame delivery intervals ---
        static qint64 s_lastFrameTime = 0;
        static double s_smoothedJitter = 0.0;

        if (s_lastFrameTime > 0) {
            qint64 interval = now - s_lastFrameTime;
            if (interval > 0 && interval < 5000) { 
                const double expectedInterval = 33.0; // 30fps
                double deviation = std::abs(static_cast<double>(interval) - expectedInterval);
                s_smoothedJitter = s_smoothedJitter + (deviation - s_smoothedJitter) / 16.0;
                m_rtpStats.jitterMs = s_smoothedJitter;
            }
        }
        s_lastFrameTime = now;
    }

    // --- A/V Sync Analysis ---
    if (m_rtpStats.lastAudioPTS != -1 && m_rtpStats.lastVideoPTS != -1) {
        // Simple offset in ms (assuming PTS is in ms or converted to ms)
        m_rtpStats.avSyncOffsetMs = static_cast<double>(m_rtpStats.lastVideoPTS - m_rtpStats.lastAudioPTS);
    }

    // --- Estimate packet loss from frame rate deviation ---
    // FFmpeg's jitter buffer hides most small RTP losses, so gap-based detection
    // is unreliable. Instead, we measure the actual frame delivery rate over a
    // sliding window and compare to the expected rate. The deficit represents
    // frames that were lost and could not be recovered.
    //
    // Method: Count frames in a 5-second sliding window.
    // Expected: 150 frames @ 30fps. Actual deficit = estimated lost frames.
    static qint64 s_windowStart = 0;
    static quint64 s_windowFrameCount = 0;
    static const qint64 WINDOW_MS = 5000;     // 5-second measurement window
    static const double EXPECTED_FPS = 30.0;  // Most IP cameras stream at 30fps

    s_windowFrameCount++;

    if (s_windowStart == 0) {
        s_windowStart = now;
    } else if (now - s_windowStart >= WINDOW_MS) {
        double windowSec = (now - s_windowStart) / 1000.0;
        double actualFps = s_windowFrameCount / windowSec;
        double expectedFrames = EXPECTED_FPS * windowSec;
        double deficitFrames = expectedFrames - s_windowFrameCount;

        if (deficitFrames > 1.0) {
            // We received fewer frames than expected -> Application layer drop
            int lostFrames = static_cast<int>(deficitFrames);
            m_rtpStats.appLostFrames += lostFrames;
            m_rtpStats.appTotalFramesExpected += static_cast<int>(expectedFrames);
            
            qDebug() << "[RTSPAnalyzerThread] App layer frame deficit detected:"
                     << "actualFps=" << QString::number(actualFps, 'f', 1)
                     << "expectedFps=" << QString::number(EXPECTED_FPS, 'f', 1)
                     << "lostFrames=" << lostFrames;
        } else {
            m_rtpStats.appTotalFramesExpected += static_cast<int>(expectedFrames);
        }
        
        // --- Network Layer Loss (RTP Sequence) ---
        // Note: Real network loss should come from processRTPPacket seq checking.
        // For now, we clear the previous fake logic that multiplied by 20.

        // Reset window
        s_windowStart = now;
        s_windowFrameCount = 0;
    }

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

void RTSPAnalyzerThread::processCompleteMessage(const QByteArray& message, qint64 enqueueTimeMs)
{
    qDebug() << "[RTSPAnalyzerThread] Processing complete RTSP message, size:" << message.size();

    RTSPHeaderParser parser;
    SignalingRecord record = parser.parseMessage(message);
    // Use enqueue time (when FFmpeg actually logged) for accurate latency
    record.timestampMs = (enqueueTimeMs > 0 ? enqueueTimeMs : QDateTime::currentMSecsSinceEpoch()) - m_sessionStartTimeMs;

    // If direction is missing, infer from FFmpeg TRACE marker
    if (record.direction.isEmpty()) {
        int dir = m_ffmpegLogDirection.load(std::memory_order_relaxed);
        if (dir == 1) {
            record.direction = "C->S";
        } else if (dir == 2) {
            record.direction = "S->C";
        }
    }

    // --- Keep-alive Tracking (Phase 0) ---
    bool isKeepAlive = (record.method == "OPTIONS" || record.method == "GET_PARAMETER");
    if (isKeepAlive) {
        QMutexLocker locker(&m_mutex);
        if (record.direction == "C->S") {
            m_session.lastKeepAliveRequestMs = QDateTime::currentMSecsSinceEpoch();
        } else if (record.direction == "S->C" && record.statusCode == 200) {
            m_session.lastKeepAliveResponseMs = QDateTime::currentMSecsSinceEpoch();
            m_session.heartbeatLost = false; // Reset if we got a response
        }
    }

    // CSeq-based latency calculation
    if (record.headers.contains("CSeq")) {
        int cseq = record.headers["CSeq"].toInt();
        if (record.direction == "C->S") {
            // Store request timestamp
            m_cseqTimestamps[cseq] = record.timestampMs;
        } else if (record.direction == "S->C" && cseq > 0) {
            // Compute latency from matching request
            auto it = m_cseqTimestamps.find(cseq);
            if (it != m_cseqTimestamps.end()) {
                record.latencyMs = record.timestampMs - it.value();
                m_cseqTimestamps.erase(it);  // clean up
            }
        }
    }

    qDebug() << "[RTSPAnalyzerThread] Parsed signaling record - method:" << record.method
             << "statusCode:" << record.statusCode
             << "headers count:" << record.headers.size()
             << "latencyMs:" << record.latencyMs;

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

            // Update video codec for NALU parsing
            for (const auto& media : m_sdpInfo.mediaStreams) {
                if (media.mediaType == "video") {
                    m_videoCodec = media.codec;
                    break;
                }
            }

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
    
    // --- NALU Parsing (Phase 1) ---
    NALUInfo nalu;
    bool marker = (data[1] & 0x80) != 0;
    qint64 pts = QDateTime::currentMSecsSinceEpoch() - m_sessionStartTimeMs;
    
    // Calculate RTP payload offset (skip header + CSRC + extension)
    int csrcCount = data[0] & 0x0F;
    int payloadOffset = 12 + csrcCount * 4;
    if (payloadOffset >= size) return;
    // Check for header extension
    if ((data[0] & 0x10) && (payloadOffset + 4 <= size)) {
        uint16_t extLen = (data[payloadOffset + 2] << 8) | data[payloadOffset + 3];
        payloadOffset += 4 + extLen * 4;
    }
    if (payloadOffset >= size) return;

    if (m_videoCodec.contains("H264", Qt::CaseInsensitive)) {
        nalu = m_naluParser.parseH264(data + payloadOffset, size - payloadOffset, marker, pts);
    } else if (m_videoCodec.contains("H265", Qt::CaseInsensitive) || m_videoCodec.contains("HEVC", Qt::CaseInsensitive)) {
        nalu = m_naluParser.parseH265(data + payloadOffset, size - payloadOffset, marker, pts);
    }

    if (nalu.type != NALUType::Unknown) {
        m_naluRecords.append(nalu);
        if (m_naluRecords.size() > 1000) {
            m_naluRecords.removeFirst();
        }
        // Only emit to UI for single NALUs or FU-A start/end to reduce spam
        bool isSingleNalu = (nalu.type != NALUType::Unknown) && !m_naluParser.isFuInProgress();
        if (isSingleNalu || marker) {
            emit naluCaptured(nalu);
        }
    }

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
    QVector<Anomaly> newAnomalies;
    QSet<QString> existingIds;

    {
        QMutexLocker locker(&m_mutex);

        // Collect existing anomaly IDs for deduplication
        for (const auto& a : m_anomalies) {
            existingIds.insert(a.id);
        }

        // --- Keep-alive Check (Phase 0) ---
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (m_session.lastKeepAliveRequestMs > 0) {
            qint64 timeSinceRequest = now - m_session.lastKeepAliveRequestMs;
            qint64 timeSinceResponse = now - m_session.lastKeepAliveResponseMs;

            // If it's been > 20s since a response to a keep-alive request
            if (timeSinceResponse > 20000 && timeSinceRequest > 5000 && !existingIds.contains("protocol-heartbeat-lost")) {
                m_session.heartbeatLost = true;
                Anomaly a;
                a.id = "protocol-heartbeat-lost";
                a.severity = "error";
                a.category = "protocol";
                a.description = "RTSP 保活心跳丢失 (超时 > 20秒)";
                a.suggestion = "检查服务器是否意外断开或网络连接异常";
                a.rfcReference = "RFC 2326 Section 10.1";
                a.timestampMs = now;
                newAnomalies.append(a);
            }
        }

        // --- A/V Sync Check (Phase 0) ---
        if (std::abs(m_rtpStats.avSyncOffsetMs) > 200.0 && !existingIds.contains("sync-av-offset")) {
             Anomaly a;
             a.id = "sync-av-offset";
             a.severity = "warning";
             a.category = "network";
             a.description = QString("音画同步偏移较大: %1 ms").arg(QString::number(m_rtpStats.avSyncOffsetMs, 'f', 1));
             a.suggestion = "建议检查音频与视频流的时间戳是否参考同一时钟源";
             a.rfcReference = "RFC 3550 Section 6.4.1";
             a.timestampMs = now;
             newAnomalies.append(a);
        }

        // --- Network anomalies ---
        if (m_rtpStats.totalPackets > 0) {
            // totalPackets counts video FRAMES, lostPackets counts estimated RTP packets.
            // Convert to consistent basis: each frame ≈ 20 RTP packets.
            const quint64 estimatedTotalRtp = m_rtpStats.totalPackets * 20;
            double lossRate = (m_rtpStats.lostPackets * 100.0) / estimatedTotalRtp;

            // High packet loss
            if (lossRate > 5.0 && !existingIds.contains("net-high-loss")) {
                Anomaly a;
                a.id = "net-high-loss";
                a.severity = "error";
                a.category = "network";
                a.description = QString("丢包率过高: %1% (累计丢包: %2 / 总包: %3)")
                    .arg(QString::number(lossRate, 'f', 1))
                    .arg(m_rtpStats.lostPackets)
                    .arg(m_rtpStats.totalPackets);
                a.suggestion = "检查网络带宽是否充足，考虑降低编码码率或切换到TCP传输";
                a.rfcReference = "RFC 3550 Section 6.4.1";
                a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                newAnomalies.append(a);
            } else if (lossRate > 1.0 && !existingIds.contains("net-moderate-loss") && !existingIds.contains("net-high-loss")) {
                Anomaly a;
                a.id = "net-moderate-loss";
                a.severity = "warning";
                a.category = "network";
                a.description = QString("丢包率偏高: %1%")
                    .arg(QString::number(lossRate, 'f', 1));
                a.suggestion = "关注网络质量，可能需要调整缓冲策略";
                a.rfcReference = "RFC 3550 Section 6.4.1";
                a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                newAnomalies.append(a);
            }

            // High jitter
            if (m_rtpStats.jitterMs > 100.0 && !existingIds.contains("net-high-jitter")) {
                Anomaly a;
                a.id = "net-high-jitter";
                a.severity = "error";
                a.category = "network";
                a.description = QString("网络抖动严重: %1ms (正常应 < 50ms)")
                    .arg(QString::number(m_rtpStats.jitterMs, 'f', 1));
                a.suggestion = "抖动过高会导致视频卡顿，建议启用jitter buffer或降低帧率";
                a.rfcReference = "RFC 3550 Section 6.4.1";
                a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                newAnomalies.append(a);
            } else if (m_rtpStats.jitterMs > 50.0 && !existingIds.contains("net-moderate-jitter") && !existingIds.contains("net-high-jitter")) {
                Anomaly a;
                a.id = "net-moderate-jitter";
                a.severity = "warning";
                a.category = "network";
                a.description = QString("网络抖动偏高: %1ms")
                    .arg(QString::number(m_rtpStats.jitterMs, 'f', 1));
                a.suggestion = "抖动偏高，可能影响实时性";
                a.rfcReference = "RFC 3550 Section 6.4.1";
                a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                newAnomalies.append(a);
            }
        }

        // --- SDP anomalies (only check once) ---
        if (!m_sdpInfo.rawLines.isEmpty()) {
            // RFC 4566 Section 5: v=, o=, s=, t= are required
            if (m_sdpInfo.origin.isEmpty() && !existingIds.contains("sdp-missing-origin")) {
                Anomaly a;
                a.id = "sdp-missing-origin";
                a.severity = "error";
                a.category = "sdp";
                a.description = "SDP 缺少必需的 o= (origin) 字段";
                a.suggestion = "RFC 4566 规定 o= 为必填字段，格式: o=username session-id version nettype addrtype addr";
                a.rfcReference = "RFC 4566 Section 5.2";
                a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                newAnomalies.append(a);
            }

            if (m_sdpInfo.sessionName.isEmpty() && !existingIds.contains("sdp-missing-session-name")) {
                Anomaly a;
                a.id = "sdp-missing-session-name";
                a.severity = "error";
                a.category = "sdp";
                a.description = "SDP 缺少必需的 s= (session name) 字段";
                a.suggestion = "RFC 4566 规定 s= 为必填字段，至少应有 s=- 表示无名称";
                a.rfcReference = "RFC 4566 Section 5.3";
                a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                newAnomalies.append(a);
            }

            if (m_sdpInfo.connectionAddr.isEmpty() && !existingIds.contains("sdp-missing-connection")) {
                Anomaly a;
                a.id = "sdp-missing-connection";
                a.severity = "error";
                a.category = "sdp";
                a.description = "SDP 缺少 c= (connection) 字段（会话级或媒体级均无）";
                a.suggestion = "RFC 4566 规定每个媒体流必须有 c= 字段（可继承会话级），否则无法确定传输地址";
                a.rfcReference = "RFC 4566 Section 5.7";
                a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                newAnomalies.append(a);
            }

            if (m_sdpInfo.connectionAddr.contains("0.0.0.0") && !existingIds.contains("sdp-zero-connection")) {
                Anomaly a;
                a.id = "sdp-zero-connection";
                a.severity = "info";
                a.category = "sdp";
                a.description = "SDP 连接地址为 0.0.0.0，表示使用 RTSP 通道传输而非组播";
                a.suggestion = "这是 RTSP over TCP 的常见配置，但如果需要组播需设置正确地址";
                a.rfcReference = "RFC 4566 Section 5.7";
                a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                newAnomalies.append(a);
            }

            // Per-media-stream checks
            for (int i = 0; i < m_sdpInfo.mediaStreams.size(); ++i) {
                const auto& media = m_sdpInfo.mediaStreams[i];
                QString streamLabel = QString("%1流#%2 (PT:%3)")
                    .arg(media.mediaType == "video" ? "视频" : media.mediaType == "audio" ? "音频" : media.mediaType)
                    .arg(i + 1)
                    .arg(media.payloadType);

                // Missing rtpmap for dynamic payload type (96-127)
                if (media.codec.isEmpty() && media.payloadType >= 96 && media.payloadType <= 127
                    && !existingIds.contains(QString("sdp-missing-rtpmap-%1").arg(i))) {
                    Anomaly a;
                    a.id = QString("sdp-missing-rtpmap-%1").arg(i);
                    a.severity = "error";
                    a.category = "sdp";
                    a.description = QString("%1 缺少 a=rtpmap 属性，无法确定编码格式").arg(streamLabel);
                    a.suggestion = "动态载荷类型(96-127)必须通过 a=rtpmap 声明编码名称和时钟频率 (RFC 4566 Section 6)";
                    a.rfcReference = "RFC 4566 Section 6";
                    a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                    newAnomalies.append(a);
                }

                // Missing control URL
                if (media.controlUrl.isEmpty() && !existingIds.contains(QString("sdp-missing-control-%1").arg(i))) {
                    Anomaly a;
                    a.id = QString("sdp-missing-control-%1").arg(i);
                    a.severity = "warning";
                    a.category = "sdp";
                    a.description = QString("%1 缺少 a=control 属性").arg(streamLabel);
                    a.suggestion = "设备端应在 SDP 中添加 a=control 属性，否则客户端无法 SETUP (RFC 2326 Section C.1)";
                    a.rfcReference = "RFC 2326 Section C.1";
                    a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                    newAnomalies.append(a);
                }

                // H264 specific: missing fmtp with profile-level-id
                if ((media.codec.compare("H264", Qt::CaseInsensitive) == 0 ||
                     media.codec.compare("H264/90000", Qt::CaseInsensitive) == 0)
                    && media.profileLevelId.isEmpty()
                    && !existingIds.contains(QString("sdp-h264-no-profile-%1").arg(i))) {
                    Anomaly a;
                    a.id = QString("sdp-h264-no-profile-%1").arg(i);
                    a.severity = "warning";
                    a.category = "sdp";
                    a.description = QString("%1 (H.264) 缺少 a=fmtp 中的 profile-level-id 参数").arg(streamLabel);
                    a.suggestion = "H.264 流应声明 profile-level-id，否则解码器无法确定支持的级别 (RFC 6184 Section 8.1)";
                    a.rfcReference = "RFC 6184 Section 8.1";
                    a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                    newAnomalies.append(a);
                }

                // H264 specific: missing SPS/PPS (sprop-parameter-sets)
                if ((media.codec.compare("H264", Qt::CaseInsensitive) == 0 ||
                     media.codec.compare("H264/90000", Qt::CaseInsensitive) == 0)
                    && media.spropParameterSets.isEmpty()
                    && !existingIds.contains(QString("sdp-h264-no-sps-pps-%1").arg(i))) {
                    Anomaly a;
                    a.id = QString("sdp-h264-no-sps-pps-%1").arg(i);
                    a.severity = "warning";
                    a.category = "sdp";
                    a.description = QString("%1 (H.264) 缺少 a=fmtp 中的 sprop-parameter-sets (SPS/PPS)").arg(streamLabel);
                    a.suggestion = "缺少 SPS/PPS 会导致解码器无法初始化，建议设备端在 fmtp 中携带或在 RTP 流内发送 (RFC 6184 Section 8.2)";
                    a.rfcReference = "RFC 6184 Section 8.2";
                    a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                    newAnomalies.append(a);
                }

                // H265 specific: missing profile-level-id
                if ((media.codec.compare("H265", Qt::CaseInsensitive) == 0 ||
                     media.codec.compare("HEVC", Qt::CaseInsensitive) == 0)
                    && media.profileLevelId.isEmpty()
                    && !existingIds.contains(QString("sdp-h265-no-profile-%1").arg(i))) {
                    Anomaly a;
                    a.id = QString("sdp-h265-no-profile-%1").arg(i);
                    a.severity = "warning";
                    a.category = "sdp";
                    a.description = QString("%1 (H.265/HEVC) 缺少 a=fmtp 中的 profile-level-id 参数").arg(streamLabel);
                    a.suggestion = "H.265 流应声明 profile-level-id 和 tier-level-id (RFC 7798 Section 7.1)";
                    a.rfcReference = "RFC 7798 Section 7.1";
                    a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                    newAnomalies.append(a);
                }

                // Clock rate check: video should be 90000
                if (media.codec.compare("H264", Qt::CaseInsensitive) == 0 && media.clockRate > 0 && media.clockRate != 90000
                    && !existingIds.contains(QString("sdp-h264-wrong-clock-%1").arg(i))) {
                    Anomaly a;
                    a.id = QString("sdp-h264-wrong-clock-%1").arg(i);
                    a.severity = "error";
                    a.category = "sdp";
                    a.description = QString("%1 (H.264) 时钟频率为 %2，应为 90000Hz").arg(streamLabel).arg(media.clockRate);
                    a.suggestion = "H.264/RTP 的时钟频率必须为 90000Hz (RFC 6184 Section 5.1)";
                    a.rfcReference = "RFC 6184 Section 5.1";
                    a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                    newAnomalies.append(a);
                }

                // Transport check: RTP/AVP without TCP in RTSP context
                if (media.transport.contains("RTP/AVP") && !media.transport.contains("TCP")
                    && !existingIds.contains(QString("sdp-udp-transport-%1").arg(i))) {
                    Anomaly a;
                    a.id = QString("sdp-udp-transport-%1").arg(i);
                    a.severity = "info";
                    a.category = "sdp";
                    a.description = QString("%1 使用 UDP 传输 (%2)，在复杂网络环境下可能丢包").arg(streamLabel).arg(media.transport);
                    a.suggestion = "如遇丢包问题，可考虑在 SETUP 中请求 RTP/AVP/TCP 传输 (RFC 2326 Section 12.39)";
                    a.rfcReference = "RFC 2326 Section 12.39";
                    a.timestampMs = QDateTime::currentMSecsSinceEpoch();
                    newAnomalies.append(a);
                }
            }
        }

        // --- Protocol anomalies ---
        bool hasOptions = false;
        for (const auto& rec : m_signalingRecords) {
            if (rec.method == "OPTIONS") { hasOptions = true; break; }
        }
        if (!hasOptions && m_signalingRecords.size() > 4 && !existingIds.contains("proto-no-options")) {
            Anomaly a;
            a.id = "proto-no-options";
            a.severity = "warning";
            a.category = "protocol";
            a.description = "未检测到 OPTIONS 请求，客户端未查询服务器支持的方法";
            a.suggestion = "设备端应支持 OPTIONS 方法，客户端应在连接时发送 (RFC 2326 Section 10.1)";
            a.rfcReference = "RFC 2326 Section 10.1";
            a.timestampMs = QDateTime::currentMSecsSinceEpoch();
            newAnomalies.append(a);
        }

        // Store new anomalies
        m_anomalies.append(newAnomalies);

        // Keep anomaly list bounded
        while (m_anomalies.size() > 100) {
            m_anomalies.removeFirst();
        }
    }
    // Mutex is now unlocked — safe to emit signals

    for (const auto& a : newAnomalies) {
        qDebug() << "[RTSPAnalyzerThread] ANOMALY DETECTED:" << a.id << a.severity << a.description;
        emit anomalyDetected(a);
    }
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
    // FFmpeg outputs RTSP protocol messages at TRACE level (56), not DEBUG (48).
    // We must accept TRACE to capture the actual RTSP handshake.
    if (level > AV_LOG_TRACE) return;

    char buf[4096];
    vsnprintf(buf, sizeof(buf), fmt, vl);
    RTSPAnalyzerThread* thread = g_ffmpegLogOwner.load();
    if (!thread) return;

    // Keep callback lightweight: just enqueue raw rendered log content.
    // Filter quickly to RTSP-related lines to cap queue growth.
    const char* s = buf;
    if (!(strstr(s, "[rtsp") || strstr(s, "RTSP") || strstr(s, "Sending") || strstr(s, "Received") ||
          strstr(s, "OPTIONS") || strstr(s, "DESCRIBE") || strstr(s, "SETUP") || strstr(s, "PLAY") ||
          strstr(s, "GET_PARAMETER") || strstr(s, "TEARDOWN") || strstr(s, "line='") ||
          strstr(s, "SDP:"))) {
        return;
    }

    {
        QMutexLocker locker(&thread->m_ffmpegLogMutex);
        thread->m_ffmpegLogQueue.append({QDateTime::currentMSecsSinceEpoch(), QByteArray(buf)});
        // Keep bounded to avoid memory blow-up if UI thread stalls
        while (thread->m_ffmpegLogQueue.size() > 5000) {
            thread->m_ffmpegLogQueue.removeFirst();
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
    av_log_set_level(AV_LOG_TRACE);  // TRACE level needed to capture RTSP protocol messages

    qDebug() << "[RTSPAnalyzerThread] FFmpeg av_log callback installed, level=AV_LOG_TRACE";
}

} // namespace nccs
