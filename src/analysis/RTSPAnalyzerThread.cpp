#include "RTSPAnalyzerThread.h"
#include "analysis/RTSPHeaderParser.h"
#include "analysis/SDPParser.h"
#include <QDebug>
#include <QDateTime>
#include <QRegularExpression>

// FFmpeg includes
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/mem.h>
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
    , m_stopRequested(false)
    , m_formatContext(nullptr)
    , m_customAvio(nullptr)
    , m_sessionStartTimeMs(0)
{
}

RTSPAnalyzerThread::~RTSPAnalyzerThread()
{
    stopAnalysis();
    wait();
}

void RTSPAnalyzerThread::startAnalysis(const QString& url)
{
    QMutexLocker locker(&m_mutex);
    
    if (m_running) {
        qWarning() << "Analysis already running";
        return;
    }
    
    m_session.url = url;
    m_session.state = RTSPSessionState::Idle;
    m_sessionStartTimeMs = QDateTime::currentMSecsSinceEpoch();
    
    m_signalingRecords.clear();
    m_sdpInfo = SDPInfo();
    m_rtpStats = RTPStats();
    m_anomalies.clear();
    m_reassemblyBuffer.clear();
    
    m_running = true;
    m_stopRequested = false;
    
    start();
}

void RTSPAnalyzerThread::stopAnalysis()
{
    QMutexLocker locker(&m_mutex);
    m_stopRequested = true;
    m_waitCondition.wakeAll();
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
    if (!m_formatContext) return false;

    AVDictionary* options = nullptr;
    av_dict_set(&options, "rtsp_transport", "tcp", 0); // 强制TCP便于信令拦截
    av_dict_set(&options, "stimeout", "5000000", 0);   // 5s timeout
    av_dict_set(&options, "user_agent", "NCCS-RTSP-Analyzer", 0);

    // FFmpeg 并不直接支持在 RTSP 协议层注入自定义 AVIO 来拦截信令
    // 这里的“拦截”通过 FFmpeg 的日志系统或者特定的封装层实现更稳。
    // 但在 P0 阶段，我们先尝试通过正常的 avformat_open_input 流程，
    // 并通过 RTSPAnalyzerThread 内部解析信令。
    
    int ret = avformat_open_input(&m_formatContext, url.toStdString().c_str(), nullptr, &options);
    av_dict_free(&options);

    if (ret < 0) {
        char errBuf[128];
        av_strerror(ret, errBuf, sizeof(errBuf));
        qWarning() << "[RTSPAnalyzerThread] Failed to open input:" << errBuf;
        return false;
    }

    ret = avformat_find_stream_info(m_formatContext, nullptr);
    if (ret < 0) {
        qWarning() << "[RTSPAnalyzerThread] Failed to find stream info";
        return false;
    }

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
    qDebug() << "[RTSPAnalyzerThread] Caught RTSP Message:" << message.size();
    
    RTSPHeaderParser parser;
    SignalingRecord record = parser.parseMessage(message);
    record.timestampMs = QDateTime::currentMSecsSinceEpoch() - m_sessionStartTimeMs;
    
    {
        QMutexLocker locker(&m_mutex);
        m_signalingRecords.append(record);
        if (m_signalingRecords.size() > MAX_SIGNaling_RECORDS) {
            m_signalingRecords.removeFirst();
        }

        // 如果包含 SDP，触发 SDP 解析
        if (record.headers.contains("Content-Type") && 
            record.headers["Content-Type"].contains("application/sdp")) {
            SDPParser sdpParser;
            m_sdpInfo = sdpParser.parse(record.rawBody);
            emit sdpParsed(m_sdpInfo);
        }
    }

    emit signalingRecordCaptured(record);
}

void RTSPAnalyzerThread::processRTPPacket(const uint8_t* data, int size)
{
    // 简易 RTP 指标提取
    if (size < 12) return;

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

} // namespace nccs
