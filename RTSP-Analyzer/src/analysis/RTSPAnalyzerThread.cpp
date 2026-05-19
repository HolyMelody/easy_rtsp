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
    if (isRunning() && !wait(5000)) {
        qWarning() << "[RTSPAnalyzerThread] Graceful shutdown timed out.";
    }
}

void RTSPAnalyzerThread::startAnalysis(const QString& url)
{
    // Fix: Add a local mutex locker or atomic gate to prevent re-entry crashes
    static std::mutex s_startMutex;
    std::lock_guard<std::mutex> lock(s_startMutex);

    qDebug() << "[RTSPAnalyzerThread] startAnalysis requested for:" << url;

    // If already starting, ignore to prevent race conditions
    if (m_starting.exchange(true)) {
        qDebug() << "[RTSPAnalyzerThread] Already in starting process, ignoring request.";
        return;
    }

    // Stop existing analysis if running
    if (isRunning()) {
        qDebug() << "[RTSPAnalyzerThread] Stopping current analysis before restart...";
        stopAnalysis();
        if (!wait(5000)) {
            qWarning() << "[RTSPAnalyzerThread] Restart aborted because previous run is still active.";
            m_starting = false;
            return;
        }
    }

    {
        QMutexLocker locker(&m_mutex);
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

        m_hasSeenSps = false;
        m_hasSeenPps = false;
        m_hasSeenVps = false;
        m_lastValidPts = -1;
        m_ffmpegDecodeError.store(false);

        // Reset former static locals on each session.
        m_lastTimingPts = -1;
        m_ptsJitterAvgInterval = 0.0;
        m_ptsJitterM2 = 0.0;
        m_ptsJitterCount = 0;
        m_lastArrivalTime = 0;
        m_avgArrivalInterval = 33.3;
        m_arrivalIntervalValid = false;
        m_arrivalFrameCount = 0;
        m_lastLostPackets = 0;
        m_videoFrameCounter = 0;
        m_currentGopIndex = 0;
        m_gopMetrics = GOPMetrics();

        setupFFmpegLogCallback();

        m_running = true;
        m_stopRequested = false;
    }

    m_starting = false;
    start();
    qDebug() << "[RTSPAnalyzerThread] Thread started for analysis.";
}

void RTSPAnalyzerThread::stopAnalysis()
{
    QMutexLocker locker(&m_mutex);
    m_stopRequested = true;
    m_starting = false;
    requestInterruption();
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
    emit connectionStatusChanged("Analyzing...");
    setSessionState(RTSPSessionState::Active);

    qint64 lastQoSTime = QDateTime::currentMSecsSinceEpoch();
    qint64 lastTotalBytes = 0;

    while (!m_stopRequested) {
        msleep(500);
        drainFfmpegRtspLogs();

        qint64 now = QDateTime::currentMSecsSinceEpoch();
        
        // Shadow Signal is now driven by recordFrameData() (Shadow Signal Upgrade)
        // No more fake 10Hz shadow packets 鈥?real RTP diagnostics emitted per video frame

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

    static int rfdLogCount = 0;
    if (++rfdLogCount <= 5) {
        qDebug() << "[RTSPAnalyzerThread] recordFrameData #" << rfdLogCount
                 << "size=" << size << "isAudio=" << isAudio << "isKeyFrame=" << isKeyFrame
                 << "pictType=" << pictType << "m_videoCodec=" << m_videoCodec;
    }

    if (isAudio) {
        m_rtpStats.lastAudioPTS = pts;
    } else {
        // 1. RTP Sequence Analysis (New in Sprint 3)
        // Shadow Signal Upgrade: save previous seq for per-packet gap detection
        uint16_t prevSeq = m_rtpStats.lastSeqNum;
        bool hadPrevSeq = m_rtpStats.hasLastSeq;
        bool seqGapDetected = false;
        uint16_t seqGapLoss = 0;

        if (hasRtpSeq) {
            if (m_rtpStats.hasLastSeq) {
                uint16_t expected = m_rtpStats.lastSeqNum + 1;
                if (rtpSeq != expected) {
                    int missing = (rtpSeq > expected) ? (rtpSeq - expected) : (65535 - expected + rtpSeq + 1);
                    if (missing > 0 && missing < 100) { // Filter out wrap-around resets
                        m_rtpStats.lostPackets += missing;
                        seqGapDetected = true;
                        seqGapLoss = static_cast<uint16_t>(missing);
                    } else if (rtpSeq < expected) {
                        m_rtpStats.disorderedPackets++;
                    }
                }
            }
            m_rtpStats.lastSeqNum = rtpSeq;
            m_rtpStats.hasLastSeq = true;
        }

        // 2. Timing Analysis (PTS Jitter)
        if (pts >= 0) { // Allowed 0 as valid PTS
            if (m_lastTimingPts != -1) {
                double interval = static_cast<double>(pts - m_lastTimingPts);
                if (interval > 0 && interval < 1000) {
                    m_ptsJitterCount++;
                    double delta = interval - m_ptsJitterAvgInterval;
                    m_ptsJitterAvgInterval += delta / m_ptsJitterCount;
                    m_ptsJitterM2 += delta * (interval - m_ptsJitterAvgInterval);
                    
                    if (m_ptsJitterCount > 5) {
                        m_gopMetrics.ptsJitterMs = std::sqrt(m_ptsJitterM2 / (m_ptsJitterCount - 1));
                        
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
                    if (m_ptsJitterCount > 300) { m_ptsJitterCount = 0; m_ptsJitterAvgInterval = 0.0; m_ptsJitterM2 = 0.0; }
                }
            }
            m_lastTimingPts = pts;
        }

        // 2. Update RTP Stats for QoS Charts
        m_rtpStats.totalPackets++;
        m_rtpStats.lastVideoPTS = pts;
        
        // Compute "Network Jitter" (arrival time jitter) for the chart
        bool arrivalAnomalyDetected = false;
        double arrivalDeviation = 0.0;
        if (m_lastArrivalTime > 0) {
            double arrivalInterval = static_cast<double>(now - m_lastArrivalTime);

            // Auto-detect expected interval based on history
            if (!m_arrivalIntervalValid && arrivalInterval > 10 && arrivalInterval < 200) {
                m_avgArrivalInterval = arrivalInterval;
                m_arrivalIntervalValid = true;
            }
            m_avgArrivalInterval = m_avgArrivalInterval * 0.95 + arrivalInterval * 0.05;

            arrivalDeviation = std::abs(arrivalInterval - m_avgArrivalInterval);
            // Quick response for jitter chart
            m_rtpStats.jitterMs = m_rtpStats.jitterMs * 0.7 + arrivalDeviation * 0.3;

            // Shadow Signal Upgrade: 鍒拌揪闂撮殧寮傚父鎺ㄦ柇涓㈠寘
            // Grace period: skip first 30 frames to avoid false positives during warmup
            // [FIX] Relaxed threshold: 3.5x avg + 100ms minimum to reduce false positives
            // from normal network jitter and VBR streams
            if (++m_arrivalFrameCount > 30) {
                if (m_arrivalIntervalValid && arrivalInterval > m_avgArrivalInterval * 3.5 && arrivalInterval > 100) {
                    arrivalAnomalyDetected = true;
                }
            }
        }
        m_lastArrivalTime = now;

    // 3. NALU & GOP Analysis (Enhanced Phase 2)
        NALUInfo nalu;
        nalu.timestampMs = now - m_sessionStartTimeMs;
        nalu.size = size;
        nalu.isKeyFrame = isKeyFrame;
        
        // 澧炲己 NALU 绫诲瀷鎺ㄥ (鍩轰簬 pictType 鍜?RFC 6184/7798)
        if (m_videoCodec.toLower() == "h264") {
            if (isKeyFrame) {
                nalu.type = NALUType::IDR;
            } else {
                switch (pictType) {
                    case 1: nalu.type = NALUType::IDR; break; // I
                    case 2: nalu.type = NALUType::P_Slice; break; // P
                    case 3: nalu.type = NALUType::B_Slice; break; // B
                    case 7: nalu.type = NALUType::SPS; break; // SPS (Custom mapping)
                    case 8: nalu.type = NALUType::PPS; break; // PPS (Custom mapping)
                    default: nalu.type = NALUType::Slice; break;
                }
            }
        } else if (m_videoCodec.toLower() == "h265" || m_videoCodec.toLower() == "hevc") {
            if (isKeyFrame) {
                nalu.type = NALUType::IDR; // H.265 IDR_W_RADL etc.
            } else {
                switch (pictType) {
                    case 1: nalu.type = NALUType::IDR; break;
                    case 2: nalu.type = NALUType::P_Slice; break;
                    case 3: nalu.type = NALUType::B_Slice; break;
                    default: nalu.type = NALUType::Slice; break;
                }
            }
        } else {
            nalu.type = isKeyFrame ? NALUType::IDR : NALUType::Slice;
        }

        nalu.typeName = NALUParser::naluTypeToString(nalu.type);
        
        // --- [FIX] Enhanced NALU Compliance Checks (Linked to SDP Facts) ---
        // 1. Identify Parameter Sets
        if (nalu.type == NALUType::SPS) m_hasSeenSps = true;
        if (nalu.type == NALUType::PPS) m_hasSeenPps = true;
        if (nalu.type == NALUType::VPS) m_hasSeenVps = true;

        // 2. Resolve Parameters (SDP vs In-Band)
        bool sdpHasParams = false;
        bool isH265 = (m_videoCodec.toLower() == "h265" || m_videoCodec.toLower() == "hevc");
        
        for (const auto& media : m_sdpInfo.mediaStreams) {
            if (media.mediaType == "video") {
                if (!media.spropParameterSets.isEmpty() || 
                    media.attributes.contains("sprop-vps") || 
                    media.attributes.contains("sprop-sps")) {
                    sdpHasParams = true;
                }
                break;
            }
        }

        // 3. IDR Compliance Check
        // [FIX] FFmpeg consumes SPS/PPS/VPS internally 鈥?pictType 7 = BI frame (NOT SPS),
        // 8 doesn't exist in FFmpeg enum. So m_hasSeenSps/m_hasSeenPps are ALWAYS false.
        // If FFmpeg can decode successfully, param sets MUST exist (in-band or SDP).
        // Only flag "missing param sets" when FFmpeg ALSO reports decode errors.
        if (nalu.type == NALUType::IDR) {
            bool ffmpegHasError = m_ffmpegDecodeError.load(); // peek without consuming
            if (ffmpegHasError) {
                bool missingAny = false;
                if (isH265) {
                    if (!sdpHasParams && !m_hasSeenVps && !m_hasSeenSps && !m_hasSeenPps
                        && m_videoFrameCounter > 2) {
                        missingAny = true;
                    }
                } else {
                    if (!sdpHasParams && (!m_hasSeenSps || !m_hasSeenPps)
                        && m_videoFrameCounter > 2) {
                        missingAny = true;
                    }
                }
                if (missingAny) {
                    nalu.complianceValid = false;
                    nalu.complianceError = "Missing Param Sets + FFmpeg decode error";
                }
            }
        }

        // 4. Timing & Size Checks
        if (pts >= 0) {
            // [FIX] Relax PTS check: Only warn if gap is huge (>3000ms), 
            // as some RTSP cameras jump PTS on session start.
            if (m_lastValidPts != -1 && pts < m_lastValidPts) {
                 if (qAbs(pts - m_lastValidPts) > 3000) {
                    nalu.complianceValid = false;
                    nalu.complianceError = QString("PTS jump: %1 < %2").arg(pts).arg(m_lastValidPts);
                 }
            }
            m_lastValidPts = pts;
        }

        if (size > 2 * 1024 * 1024) {
            nalu.complianceValid = false;
            nalu.complianceError = "Oversized NALU (>2MB)";
        }
        // -------------------------------------

        // GOP Metrics logic improved
        if (nalu.type == NALUType::IDR || (isKeyFrame && m_gopMetrics.gopFrameCount > 10)) {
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

        if (nalu.type == NALUType::IDR) {
            if (m_currentGopIndex == 0) {
                m_currentGopIndex = 1;
            } else if (m_gopMetrics.lastIFrameTime > 0) {
                ++m_currentGopIndex;
            }
        } else if (m_currentGopIndex == 0) {
            m_currentGopIndex = 1;
        }

        // Frame numbers must advance for every decoded video frame.
        // GOP grouping is a separate concern and should not reuse the frame counter.
        if (m_videoFrameCounter == 0) {
            m_videoFrameCounter = 1;
        } else {
            ++m_videoFrameCounter;
        }
        const uint64_t frameNo = m_videoFrameCounter;
        nalu.videoFrameNo = frameNo;
        nalu.gopIndex = m_currentGopIndex > 0 ? m_currentGopIndex : 1;

        m_naluRecords.append(nalu);
        if (m_naluRecords.size() > 1000) m_naluRecords.removeFirst();

        emit naluCaptured(nalu);

        m_gopMetrics.gopFrameCount++;
        emit gopMetricsUpdated(m_gopMetrics);

        m_rtpStats.totalBytes += qMax(size / 20, 1000);

        // --- Shadow Signal Upgrade: Build & emit enhanced PacketSummary ---
        {
            // FU-A bits: FFmpeg delivers assembled frames, so every frame is complete
            bool fuStartBit = true;
            bool fuEndBit = true;
            bool frameComplete = true;

            // NALU type as raw H.264 value
            uint8_t rawNaluType = 0;
            if (nalu.type == NALUType::IDR) rawNaluType = 5;
            else if (nalu.type == NALUType::SPS) rawNaluType = 7;
            else if (nalu.type == NALUType::PPS) rawNaluType = 8;
            else if (nalu.type == NALUType::Slice || nalu.type == NALUType::P_Slice || nalu.type == NALUType::B_Slice) rawNaluType = 1;
            else if (nalu.type == NALUType::SEI) rawNaluType = 6;

            // Health Status Evaluation (Qualitative Analysis)
            // IDR frame truncation/loss -> CRITICAL (蹇呯劧鑺卞睆)
            // P frame truncation/loss -> DAMAGED (鍙兘鑺卞睆)
            PacketSummary::Health health = PacketSummary::HEALTHY;

            if (!nalu.complianceValid) {
                if (nalu.type == NALUType::IDR || isKeyFrame) {
                    health = PacketSummary::CRITICAL;
                } else {
                    health = PacketSummary::DAMAGED;
                }
            }

            // Seq gap affects health (from RTP seq if available)
            if (seqGapDetected) {
                if (isKeyFrame || nalu.type == NALUType::IDR) {
                    health = PacketSummary::CRITICAL; // IDR + 涓㈠寘 = 蹇呯劧鑺卞睆
                } else if (health == PacketSummary::HEALTHY) {
                    health = PacketSummary::DAMAGED;  // P甯?+ 涓㈠寘 = 鍙兘鑺卞睆
                }
            }

            // 鍒拌揪闂撮殧寮傚父鎺ㄦ柇涓㈠寘 (FFmpeg 鏃?RTP seq 鏃剁殑鏍稿績璇婃柇鎵嬫)
            if (arrivalAnomalyDetected) {
                if (isKeyFrame || nalu.type == NALUType::IDR) {
                    health = PacketSummary::CRITICAL;
                } else if (health == PacketSummary::HEALTHY) {
                    health = PacketSummary::DAMAGED;
                }
            }

            // FFmpeg 瑙ｇ爜閿欒妫€娴?(鑺卞睆鏍稿績璇婃柇)
            // FFmpeg 瑙ｇ爜鎹熷潖甯ф椂浼氳緭鍑?error/warning 鏃ュ織
            bool ffmpegError = m_ffmpegDecodeError.exchange(false);
            if (ffmpegError) {
                if (isKeyFrame || nalu.type == NALUType::IDR) {
                    health = PacketSummary::CRITICAL;
                } else if (health == PacketSummary::HEALTHY) {
                    health = PacketSummary::DAMAGED;
                }
            }

            // Probe/TShark 绱Н涓㈠寘缁熻涔熷奖鍝嶈瘖鏂?
            uint16_t probeLossDelta = 0;
            if (m_rtpStats.lostPackets > m_lastLostPackets) {
                probeLossDelta = static_cast<uint16_t>(m_rtpStats.lostPackets - m_lastLostPackets);
                if (isKeyFrame || nalu.type == NALUType::IDR) {
                    health = PacketSummary::CRITICAL;
                } else if (health == PacketSummary::HEALTHY) {
                    health = PacketSummary::DAMAGED;
                }
            }
            m_lastLostPackets = m_rtpStats.lostPackets;

            // Shadow Signal diagnostic logging (first 20 frames)
            static int s_healthLogCount = 0;
            if (++s_healthLogCount <= 20) {
                qDebug() << "[ShadowSignal] frame#" << frameNo
                         << "type=" << nalu.typeName << "keyFrame=" << isKeyFrame
                         << "complianceValid=" << nalu.complianceValid
                         << "seqGap=" << seqGapDetected << "arrivalAnomaly=" << arrivalAnomalyDetected
                         << "ffmpegErr=" << ffmpegError << "probeLoss=" << probeLossDelta
                         << "=> health=" << health;
            }

            // Build and emit enhanced PacketSummary
            nccs::PacketSummary shadowPkt;
            shadowPkt.timestamp = static_cast<double>(now - m_sessionStartTimeMs) / 1000.0;
            shadowPkt.protocol = "RTP";
            shadowPkt.srcIp = "127.0.0.1";
            shadowPkt.dstIp = "127.0.0.1";
            shadowPkt.length = static_cast<uint32_t>(size);
            shadowPkt.rtpSeq = rtpSeq;
            shadowPkt.videoFrameNo = frameNo;
            shadowPkt.hasSeqGap = seqGapDetected || (probeLossDelta > 0) || arrivalAnomalyDetected;
            shadowPkt.lossCount = qMax(seqGapLoss, probeLossDelta);
            shadowPkt.isKeyframe = isKeyFrame;
            shadowPkt.naluType = rawNaluType;
            shadowPkt.fuStart = fuStartBit;
            shadowPkt.fuEnd = fuEndBit;
            shadowPkt.isComplete = frameComplete;
            shadowPkt.healthStatus = health;
            shadowPkt.truthSource = PacketSummary::SHADOW;

            // Build info string with diagnostic summary
            if (health == PacketSummary::CRITICAL) {
                shadowPkt.info = QString("IDR DAMAGED seq=%1").arg(rtpSeq);
            } else if (health == PacketSummary::DAMAGED) {
                shadowPkt.info = QString("P DAMAGED seq=%1").arg(rtpSeq);
            } else {
                shadowPkt.info = QString("%1 seq=%2 ok")
                    .arg(isKeyFrame ? "IDR" : "P")
                    .arg(rtpSeq);
            }
            if (!hasRtpSeq) {
                shadowPkt.info = QString("%1 (no seq)").arg(isKeyFrame ? "IDR" : "P");
            }

            // Map health to legacy status field for backward compatibility
            if (health == PacketSummary::CRITICAL) {
                shadowPkt.status = 1; // Loss
            } else if (health == PacketSummary::DAMAGED) {
                shadowPkt.status = 2; // Disorder
            }

            static int shadowLogCount = 0;
            if (++shadowLogCount <= 5 || health != PacketSummary::HEALTHY) {
                qDebug() << "[ShadowSignal] emit shadowPacketReceived:"
                         << "frameNo=" << frameNo
                         << "isKey=" << isKeyFrame
                         << "naluType=" << rawNaluType
                         << "health=" << (health == PacketSummary::HEALTHY ? "HEALTHY" :
                                         health == PacketSummary::DAMAGED ? "DAMAGED" : "CRITICAL")
                         << "rtpSeq=" << rtpSeq;
            }

            emit shadowPacketReceived(shadowPkt);
        }
    }
}

void RTSPAnalyzerThread::drainFfmpegRtspLogs() {
    QVector<QPair<qint64, QByteArray>> local;
    { QMutexLocker locker(&m_ffmpegLogMutex); if (m_ffmpegLogQueue.isEmpty()) return; local = std::move(m_ffmpegLogQueue); m_ffmpegLogQueue.clear(); }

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

        // Strip FFmpeg prefix like "[rtsp @ 0x...]" for pattern matching
        int bracketEnd = line.indexOf("] ");
        QByteArray strippedLine = (bracketEnd >= 0) ? line.mid(bracketEnd + 2).trimmed() : line;

        // Check if stripped line starts with a known RTSP method (bare request line)
        static const QByteArray methods[] = {
            "OPTIONS ", "DESCRIBE ", "SETUP ", "PLAY ", "PAUSE ",
            "TEARDOWN ", "GET_PARAMETER ", "SET_PARAMETER ", "ANNOUNCE ", "RECORD "
        };
        bool isBareRequest = false;
        for (const auto& m : methods) {
            if (strippedLine.startsWith(m)) { isBareRequest = true; break; }
        }
        bool isBareResponse = strippedLine.startsWith("RTSP/");

        if (sendingIdx >= 0) {
            // Start of an outgoing RTSP request
            if (m_inRtspMessage && !m_currentRtspMessage.isEmpty()) {
                processCompleteMessage(m_currentRtspMessage, item.first);
            }
            m_inRtspMessage = true;
            m_currentRtspMessage.clear();
            // Extract the RTSP line after "Sending: " if present on same line
            QByteArray rtspLine = line.mid(sendingIdx + 8).trimmed();
            if (!rtspLine.isEmpty()) {
                m_currentRtspMessage.append(rtspLine + "\r\n");
            }
        } else if (incomingIdx >= 0) {
            // Start of an incoming RTSP response
            if (m_inRtspMessage && !m_currentRtspMessage.isEmpty()) {
                processCompleteMessage(m_currentRtspMessage, item.first);
            }
            m_inRtspMessage = true;
            m_currentRtspMessage.clear();
            // Extract the RTSP line after "Incoming: " if present on same line
            QByteArray rtspLine = line.mid(incomingIdx + 9).trimmed();
            if (!rtspLine.isEmpty()) {
                m_currentRtspMessage.append(rtspLine + "\r\n");
            }
        } else if (isBareRequest) {
            // Bare RTSP request line without "Sending:" prefix (e.g. keep-alive GET_PARAMETER)
            if (m_inRtspMessage && !m_currentRtspMessage.isEmpty()) {
                processCompleteMessage(m_currentRtspMessage, item.first);
            }
            m_inRtspMessage = true;
            m_currentRtspMessage.clear();
            m_currentRtspMessage.append(strippedLine + "\r\n");
        } else if (isBareResponse) {
            // Bare RTSP response line without "Incoming:" prefix
            if (m_inRtspMessage && !m_currentRtspMessage.isEmpty()) {
                processCompleteMessage(m_currentRtspMessage, item.first);
            }
            m_inRtspMessage = true;
            m_currentRtspMessage.clear();
            m_currentRtspMessage.append(strippedLine + "\r\n");
        } else if (m_inRtspMessage) {
            // Continuation header line or end of message
            // Strip any FFmpeg prefix if present (e.g. "[rtsp @ 0x...]")
            int bracketEnd2 = line.indexOf("] ");
            QByteArray contentLine = (bracketEnd2 >= 0) ? line.mid(bracketEnd2 + 2).trimmed() : line;

            if (contentLine.isEmpty()) {
                // Empty line = end of RTSP headers
                m_currentRtspMessage.append("\r\n");
                processCompleteMessage(m_currentRtspMessage, item.first);
                m_inRtspMessage = false;
                m_currentRtspMessage.clear();
            } else {
                // If it's the first line and we haven't added anything yet, 
                // it might be the RTSP/1.0 or METHOD line from the next log entry
                if (m_currentRtspMessage.isEmpty() || contentLine.contains(':') || contentLine.startsWith("RTSP/")) {
                    m_currentRtspMessage.append(contentLine + "\r\n");
                }
            }
        } else if (!m_inRtspMessage && (strippedLine.contains("CSeq:") || strippedLine.contains("Session:"))) {
            // Orphaned header line - FFmpeg didn't log the request/response line
            // This happens with keep-alive GET_PARAMETER in some FFmpeg versions
            qDebug() << "[RTSPAnalyzerThread] Orphaned header detected, synthesizing GET_PARAMETER:" << strippedLine;
            m_inRtspMessage = true;
            m_currentRtspMessage.clear();
            // Synthesize a keep-alive GET_PARAMETER request line
            m_currentRtspMessage.append("GET_PARAMETER rtsp://keepalive RTSP/1.0\r\n");
            m_currentRtspMessage.append(strippedLine + "\r\n");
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
        if (record.statusCode == 0) {
            // Request: record CSeq timestamp
            m_cseqTimestamps[cseq] = enqueueTimeMs > 0 ? enqueueTimeMs : QDateTime::currentMSecsSinceEpoch();
        } else {
            // Response: compute latency from matching request
            if (m_cseqTimestamps.contains(cseq)) {
                qint64 now = enqueueTimeMs > 0 ? enqueueTimeMs : QDateTime::currentMSecsSinceEpoch();
                record.latencyMs = now - m_cseqTimestamps[cseq];
                m_cseqTimestamps.remove(cseq);
            }
        }
    }

    // [NEW] RTP Port Discovered (Phase 4.1)
    if (record.headers.contains("Transport")) {
        QString transport = record.headers["Transport"];
        QRegularExpression re("client_port=(\\d+)-(\\d+)");
        QRegularExpressionMatch match = re.match(transport);
        if (match.hasMatch()) {
            int port = match.captured(1).toInt();
            emit rtpPortDiscovered(port);
        }
    }

    {
        QMutexLocker locker(&m_mutex);
        m_signalingRecords.append(record);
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
            QByteArray line(buf);
            QByteArray lineLower = line.toLower();

            // Shadow Signal Upgrade: 鎹曡幏 FFmpeg 瑙ｇ爜閿欒
            // 鑺卞睆鏃?FFmpeg 浼氳緭鍑?error/warning 绾у埆鐨勮В鐮侀敊璇?
            if (level <= AV_LOG_WARNING) {
                bool isDecodeError = lineLower.contains("error") ||
                                     lineLower.contains("corrupt") ||
                                     lineLower.contains("conceal") ||
                                     lineLower.contains("invalid") ||
                                     lineLower.contains("missing") ||
                                     lineLower.contains("damaged") ||
                                     lineLower.contains("truncat");
                if (isDecodeError && !lineLower.contains("rtsp") && !lineLower.contains("sdp")) {
                    thread->m_ffmpegDecodeError.store(true);
                    qDebug() << "[ShadowSignal] FFmpeg decode error detected:" << line.trimmed().left(120);
                }
            }

            // Case-insensitive check for RTSP-related log lines
            bool isRtspRelated = lineLower.contains("rtsp") ||
                                 lineLower.contains("sdp") ||
                                 lineLower.contains("sending:") ||
                                 lineLower.contains("incoming:") ||
                                 line.contains("CSeq:") ||
                                 line.contains("Session:") ||
                                 line.contains("Transport:");
            if (isRtspRelated) {
                QMutexLocker locker(&thread->m_ffmpegLogMutex);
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
