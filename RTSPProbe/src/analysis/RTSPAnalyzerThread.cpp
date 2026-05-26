#include "RTSPAnalyzerThread.h"
#include "analysis/RTSPHeaderParser.h"
#include "analysis/SDPParser.h"
#include "analysis/SDPTranslator.h"
#include "analysis/RTCPParser.h"
#include <QDebug>
#include <QDateTime>
#include <QRegularExpression>
#include <atomic>
#include <cmath>
#include <thread>

// FFmpeg includes
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/mem.h>
#include <libavutil/log.h>
}

namespace nccs {

static std::atomic<RTSPAnalyzerThread*> g_ffmpegLogOwner{nullptr};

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
    // Make startAnalysis asynchronous to avoid blocking UI thread
    // This is crucial because wait() can block for a long time
    std::thread([this, url]() {
        if (m_starting.exchange(true)) return;

        {
            QMutexLocker locker(&m_mutex);
            if (m_running) {
                m_stopRequested = true;
                locker.unlock();
                wait(); // Wait for the QThread to finish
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
            m_inRtspMessage = false;
            m_currentRtspMessage.clear();
            m_cseqTimestamps.clear();
            {
                QMutexLocker logLocker(&m_ffmpegLogMutex);
                m_ffmpegLogQueue.clear();
            }

            setupFFmpegLogCallback();

            m_running = true;
            m_stopRequested = false;
        }
        
        m_starting = false;
        start(); // Start the QThread
    }).detach();
}

void RTSPAnalyzerThread::stopAnalysis()
{
    QMutexLocker locker(&m_mutex);
    m_stopRequested = true;
    m_starting = false;
    m_waitCondition.wakeAll();
    av_log_set_callback(nullptr);
    g_ffmpegLogOwner.store(nullptr);
}

RTSPSession RTSPAnalyzerThread::getSessionInfo() const { QMutexLocker locker(&m_mutex); return m_session; }
QVector<SignalingRecord> RTSPAnalyzerThread::getSignalingRecords() const { QMutexLocker locker(&m_mutex); return m_signalingRecords; }
SDPInfo RTSPAnalyzerThread::getSDPInfo() const { QMutexLocker locker(&m_mutex); return m_sdpInfo; }
RTPStats RTSPAnalyzerThread::getRTPStats() const { QMutexLocker locker(&m_mutex); return m_rtpStats; }
QVector<Anomaly> RTSPAnalyzerThread::getAnomalies() const { QMutexLocker locker(&m_mutex); return m_anomalies; }
StreamMetadata RTSPAnalyzerThread::getStreamMetadata() const { QMutexLocker locker(&m_mutex); return m_metadata; }
GOPMetrics RTSPAnalyzerThread::getGopMetrics() const { QMutexLocker locker(&m_mutex); return m_gopMetrics; }
QVector<NALUInfo> RTSPAnalyzerThread::getNaluRecords() const { QMutexLocker locker(&m_mutex); return m_naluRecords; }

void RTSPAnalyzerThread::updateSDPInfo(const SDPInfo& sdpInfo) {
    SDPInfo infoCopy;
    {
        QMutexLocker locker(&m_mutex);
        m_sdpInfo = sdpInfo;
        // Also update video codec from SDP
        for (const auto& media : m_sdpInfo.mediaStreams) {
            if (media.mediaType == "video") {
                m_videoCodec = media.codec;
                break;
            }
        }
        infoCopy = m_sdpInfo;
    } // Release mutex BEFORE emitting signal to prevent deadlock
    emit sdpParsed(infoCopy);
}

void RTSPAnalyzerThread::run()
{
    emit analysisStarted();
    emit connectionStatusChanged("姝ｅ湪鍒嗘瀽...");
    setSessionState(RTSPSessionState::Active);

    qint64 lastQoSTime = QDateTime::currentMSecsSinceEpoch();
    qint64 lastTotalBytes = 0;

    while (!m_stopRequested) {
        msleep(500);
        drainFfmpegRtspLogs();

        qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - lastQoSTime >= 1000) {
            QMutexLocker locker(&m_mutex);
            if (m_rtpStats.totalBytes > 0 && lastTotalBytes > 0) {
                m_rtpStats.bitrateKbps = ((m_rtpStats.totalBytes - lastTotalBytes) * 8.0) / (now - lastQoSTime);
            }
            lastQoSTime = now;
            lastTotalBytes = m_rtpStats.totalBytes;
            locker.unlock();
            emit rtpStatsUpdated(m_rtpStats);
            checkForAnomalies();
        }
    }
    setSessionState(RTSPSessionState::Idle);
    emit analysisStopped();
    m_running = false;
}

void RTSPAnalyzerThread::recordFrameData(int size, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, uint16_t rtpSeq, bool hasRtpSeq)
{
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    QMutexLocker locker(&m_mutex);

    if (isAudio) {
        m_rtpStats.lastAudioPTS = pts;
    } else {
        // 1. RTP Sequence Analysis (New in Sprint 3)
        if (hasRtpSeq) {
            if (m_rtpStats.hasLastSeq) {
                uint16_t expected = m_rtpStats.lastSeqNum + 1;
                if (rtpSeq != expected) {
                    int missing = (rtpSeq > expected) ? (rtpSeq - expected) : (65535 - expected + rtpSeq + 1);
                    if (missing > 0 && missing < 100) { // Filter out wrap-around resets
                        m_rtpStats.lostPackets += missing;
                    } else if (rtpSeq < expected) {
                        m_rtpStats.disorderedPackets++;
                    }
                }
            }
            m_rtpStats.lastSeqNum = rtpSeq;
            m_rtpStats.hasLastSeq = true;
        }

        // 2. Timing Analysis (PTS Jitter)
        static qint64 s_lastTimingPts = -1;
        if (pts >= 0) { // Allowed 0 as valid PTS
            if (s_lastTimingPts != -1) {
                double interval = static_cast<double>(pts - s_lastTimingPts);
                if (interval > 0 && interval < 1000) {
                    static double s_avgInterval = 0.0;
                    static double s_m2 = 0.0;
                    static int s_count = 0;
                    
                    s_count++;
                    double delta = interval - s_avgInterval;
                    s_avgInterval += delta / s_count;
                    s_m2 += delta * (interval - s_avgInterval);
                    
                    if (s_count > 5) {
                        m_gopMetrics.ptsJitterMs = std::sqrt(s_m2 / (s_count - 1));
                        
                        // Scoring logic - Proportional to jitter severity
                        // < 2ms: perfect (100), 2-10ms: minor issues (90-70), 
                        // 10-35ms: moderate (70-30), >35ms: severe (<30)
                        double score = 100.0;
                        if (m_gopMetrics.ptsJitterMs > 2.0) {
                            score = qMax(0.0, 100.0 - (m_gopMetrics.ptsJitterMs - 2.0) * 2.5);
                        }
                        // Faster convergence: 0.7/0.3 blend
                        m_gopMetrics.timingScore = m_gopMetrics.timingScore * 0.7 + score * 0.3;
                    }
                    if (s_count > 300) { s_count = 0; s_avgInterval = 0.0; s_m2 = 0.0; }
                }
            }
            s_lastTimingPts = pts;
        }

        // 2. Update RTP Stats for QoS Charts
        m_rtpStats.totalPackets++;
        m_rtpStats.lastVideoPTS = pts;
        
        // Compute "Network Jitter" (arrival time jitter) for the chart
        static qint64 s_lastArrivalTime = 0;
        if (s_lastArrivalTime > 0) {
            double arrivalInterval = static_cast<double>(now - s_lastArrivalTime);
            
            // Auto-detect expected interval based on history
            static double s_avgArrivalInterval = 33.3;
            s_avgArrivalInterval = s_avgArrivalInterval * 0.95 + arrivalInterval * 0.05;
            
            double dev = std::abs(arrivalInterval - s_avgArrivalInterval);
            // Quick response for jitter chart
            m_rtpStats.jitterMs = m_rtpStats.jitterMs * 0.7 + dev * 0.3;
        }
        s_lastArrivalTime = now;

        // 3. NALU & GOP Analysis
        NALUInfo nalu;
        nalu.timestampMs = now - m_sessionStartTimeMs;
        nalu.size = size;
        nalu.isKeyFrame = isKeyFrame;
        
        // Use pictType to identify parameter sets if possible
        // FFmpeg uses pictType for I, P, B. But SPS/PPS are often not signaled via pictType
        // We'll rely on isKeyFrame being true for I-frames and potentially SPS/PPS
        if (isKeyFrame) {
            if (size < 100) {
                nalu.type = NALUType::SPS; 
            } else {
                nalu.type = NALUType::IDR;
            }
        } else {
            nalu.type = (pictType == 3) ? NALUType::B_Slice : NALUType::P_Slice;
        }

        // Add this missing part to set typeName for UI
        switch (nalu.type) {
            case NALUType::IDR:   nalu.typeName = "IDR (Key)"; break;
            case NALUType::SPS:   nalu.typeName = "SPS"; break;
            case NALUType::PPS:   nalu.typeName = "PPS"; break;
            case NALUType::VPS:   nalu.typeName = "VPS"; break;
            case NALUType::SEI:   nalu.typeName = "SEI"; break;
            case NALUType::Slice: nalu.typeName = "P/B Slice"; break;
            case NALUType::P_Slice: nalu.typeName = "P-Slice"; break;
            case NALUType::B_Slice: nalu.typeName = "B-Slice"; break;
            default:              nalu.typeName = "Unknown"; break;
        }
        
        if (nalu.type == NALUType::IDR) {
            if (m_gopMetrics.lastIFrameTime > 0) {
                m_gopMetrics.gopDurationMs = now - m_gopMetrics.lastIFrameTime;
                
                // Save the stats of the completed GOP
                m_gopMetrics.lastGopDurationMs = m_gopMetrics.gopDurationMs;
                m_gopMetrics.lastGopFrameCount = m_gopMetrics.gopFrameCount;

                m_gopMetrics.avgGopLengthMs = (m_gopMetrics.avgGopLengthMs < 1.0) ? m_gopMetrics.gopDurationMs : (m_gopMetrics.avgGopLengthMs * 0.8 + m_gopMetrics.gopDurationMs * 0.2);
                double jitterRatio = std::abs(m_gopMetrics.gopDurationMs - m_gopMetrics.avgGopLengthMs) / m_gopMetrics.avgGopLengthMs;
                m_gopMetrics.gopStability = m_gopMetrics.gopStability * 0.7 + qMax(0.0, 100.0 * (1.0 - jitterRatio * 2.0)) * 0.3;
            }
            m_gopMetrics.lastIFrameTime = now;
            m_gopMetrics.iFrameCount++;
            m_gopMetrics.gopFrameCount = 0;
        }

        m_naluRecords.append(nalu);
        if (m_naluRecords.size() > 1000) m_naluRecords.removeFirst();
        emit naluCaptured(nalu);

        m_gopMetrics.gopFrameCount++;
        emit gopMetricsUpdated(m_gopMetrics);

        m_rtpStats.totalBytes += qMax(size / 20, 1000);
    }
}

void RTSPAnalyzerThread::drainFfmpegRtspLogs() {
    QVector<QPair<qint64, QByteArray>> local;
    {
        QMutexLocker locker(&m_ffmpegLogMutex);
        if (m_ffmpegLogQueue.isEmpty()) return;
        local = std::move(m_ffmpegLogQueue);
        m_ffmpegLogQueue.clear();
    }

    auto appendWithLimit = [&](const QByteArray& chunk) {
        if (chunk.isEmpty()) return true;
        if (m_currentRtspMessage.size() + chunk.size() > MAX_RTSP_MESSAGE_SIZE) {
            qWarning() << "[RTSPAnalyzerThread] Dropping oversized RTSP message buffer"
                       << "size=" << m_currentRtspMessage.size()
                       << "incoming=" << chunk.size();
            m_currentRtspMessage.clear();
            m_inRtspMessage = false;
            return false;
        }
        m_currentRtspMessage.append(chunk);
        return true;
    };

    for (const auto& item : local) {
        QByteArray line = item.second.trimmed();

        // FFmpeg RTSP log lines look like: "[rtsp @ 0x...] Sending: OPTIONS rtsp://... RTSP/1.0"
        // or "[rtsp @ 0x...] Incoming: RTSP/1.0 200 OK"
        // Subsequent header lines: "CSeq: 1", "User-Agent: ..."
        // Message ends with an empty line (after headers)

        // Strip FFmpeg prefix: "[rtsp @ 0x...] Sending: " or "[rtsp @ 0x...] Incoming: "
        int sendingIdx = line.indexOf("Sending:");
        int incomingIdx = line.indexOf("Incoming:");
        int replyIdx = line.indexOf("Incoming:\n");

        if (sendingIdx >= 0) {
            // Start of an outgoing RTSP request
            if (m_inRtspMessage && !m_currentRtspMessage.isEmpty()) {
                processCompleteMessage(m_currentRtspMessage, item.first);
            }
            m_inRtspMessage = true;
            m_currentRtspMessage.clear();
            // Extract the RTSP line after "Sending: " if present on same line
            QByteArray rtspLine = line.mid(sendingIdx + 8).trimmed();
            appendWithLimit(rtspLine.isEmpty() ? QByteArray() : rtspLine + "\r\n");
        } else if (incomingIdx >= 0) {
            // Start of an incoming RTSP response
            if (m_inRtspMessage && !m_currentRtspMessage.isEmpty()) {
                processCompleteMessage(m_currentRtspMessage, item.first);
            }
            m_inRtspMessage = true;
            m_currentRtspMessage.clear();
            // Extract the RTSP line after "Incoming: " if present on same line
            QByteArray rtspLine = line.mid(incomingIdx + 9).trimmed();
            appendWithLimit(rtspLine.isEmpty() ? QByteArray() : rtspLine + "\r\n");
        } else if (m_inRtspMessage) {
            // Continuation header line or end of message
            // Strip any FFmpeg prefix if present (e.g. "[rtsp @ 0x...]")
            int bracketEnd = line.indexOf("] ");
            QByteArray contentLine = (bracketEnd >= 0) ? line.mid(bracketEnd + 2).trimmed() : line;

            if (contentLine.isEmpty()) {
                // Empty line = end of RTSP headers
                if (appendWithLimit("\r\n")) {
                    processCompleteMessage(m_currentRtspMessage, item.first);
                }
                m_inRtspMessage = false;
                m_currentRtspMessage.clear();
            } else {
                // If it's the first line and we haven't added anything yet, 
                // it might be the RTSP/1.0 or METHOD line from the next log entry
                if (m_currentRtspMessage.isEmpty() || contentLine.contains(':') || contentLine.startsWith("RTSP/")) {
                    appendWithLimit(contentLine + "\r\n");
                }
            }
        }
        // Lines not matching any pattern are ignored (e.g. SDP body lines, debug info)
    }
}

void RTSPAnalyzerThread::processCompleteMessage(const QByteArray& message, qint64 enqueueTimeMs) {
    qDebug() << "[RTSPAnalyzerThread] processCompleteMessage raw:\n" << message;
    RTSPHeaderParser parser;
    SignalingRecord record = parser.parseMessage(message);
    record.timestampMs = (enqueueTimeMs > 0 ? enqueueTimeMs : QDateTime::currentMSecsSinceEpoch()) - m_sessionStartTimeMs;

    // CSeq-based latency tracking
    if (record.headers.contains("CSeq")) {
        int cseq = record.headers["CSeq"].toInt();
        const qint64 currentTimeMs = enqueueTimeMs > 0 ? enqueueTimeMs : QDateTime::currentMSecsSinceEpoch();
        for (auto it = m_cseqTimestamps.begin(); it != m_cseqTimestamps.end(); ) {
            if (currentTimeMs - it.value() > CSEQ_STALE_MS) {
                it = m_cseqTimestamps.erase(it);
            } else {
                ++it;
            }
        }
        if (record.statusCode == 0) {
            // Request: record CSeq timestamp
            m_cseqTimestamps[cseq] = currentTimeMs;
            while (m_cseqTimestamps.size() > MAX_CSEQ_PENDING) {
                m_cseqTimestamps.remove(m_cseqTimestamps.firstKey());
            }
        } else {
            // Response: compute latency from matching request
            if (m_cseqTimestamps.contains(cseq)) {
                record.latencyMs = currentTimeMs - m_cseqTimestamps[cseq];
                m_cseqTimestamps.remove(cseq);
            }
        }
    }

    {
        QMutexLocker locker(&m_mutex);
        m_signalingRecords.append(record);
        if (m_signalingRecords.size() > MAX_SIGNaling_RECORDS) {
            m_signalingRecords.remove(0, m_signalingRecords.size() - MAX_SIGNaling_RECORDS);
        }
        if (record.headers.contains("Content-Type") && record.headers["Content-Type"].contains("application/sdp")) {
            SDPParser sdpParser;
            m_sdpInfo = sdpParser.parse(record.rawBody);
            for (const auto& media : m_sdpInfo.mediaStreams) { if (media.mediaType == "video") { m_videoCodec = media.codec; break; } }
            SDPTranslator translator;
            m_sdpInfo.translatedDescription = translator.translate(m_sdpInfo);
            emit sdpParsed(m_sdpInfo);
        }
    }
    emit signalingRecordCaptured(record);
}

void RTSPAnalyzerThread::setupFFmpegLogCallback() {
    g_ffmpegLogOwner.store(this);
    av_log_set_callback([](void* ptr, int level, const char* fmt, va_list vl) {
        RTSPAnalyzerThread* thread = g_ffmpegLogOwner.load();
        if (thread && level <= AV_LOG_TRACE) {
            char buf[4096]; vsnprintf(buf, sizeof(buf), fmt, vl);
            // Case-insensitive check for RTSP-related log lines
            // FFmpeg uses "Sending:" and "Incoming:" for RTSP messages,
            // plus header lines like "CSeq:", "Session:", "Transport:", etc.
            QByteArray line(buf);
            QByteArray lineLower = line.toLower();
            bool isRtspRelated = lineLower.contains("rtsp") ||
                                 lineLower.contains("sdp") ||
                                 lineLower.contains("sending:") ||
                                 lineLower.contains("incoming:") ||
                                 line.contains("CSeq:") ||
                                 line.contains("Session:") ||
                                 line.contains("Transport:");
            if (isRtspRelated) {
                QMutexLocker locker(&thread->m_ffmpegLogMutex);
                if (thread->m_ffmpegLogQueue.size() >= MAX_FFMPEG_LOG_QUEUE) {
                    thread->m_ffmpegLogQueue.removeFirst();
                }
                thread->m_ffmpegLogQueue.append({QDateTime::currentMSecsSinceEpoch(), QByteArray(buf)});
            }
        }
    });
    av_log_set_level(AV_LOG_TRACE);
}

void RTSPAnalyzerThread::setSessionState(RTSPSessionState state) { QMutexLocker locker(&m_mutex); m_session.state = state; }
void RTSPAnalyzerThread::checkForAnomalies() {} // Placeholder
void RTSPAnalyzerThread::processRTCPPacket(const uint8_t* data, int size) {} // Placeholder

} // namespace nccs
