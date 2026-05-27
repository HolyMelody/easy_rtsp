#include "RTSPPlayerController.h"
#include "infrastructure/logging/Logger.h"
#include "infrastructure/logging/FileLogger.h"
#include "analysis/SDPTranslator.h"
#include "analysis/SDPParser.h"
#include "analysis/NALUParser.h"
#include <QDateTime>
#include <QAudioSink>
#include <QAudioFormat>
#include <QMediaDevices>
#include <QIODevice>

#include <iostream>
#include <memory>
#include <mutex>
#include <functional>
#include <thread>
#include <chrono>
#include <future>
#include <atomic>
#include <algorithm>
#include <cctype>
#include <vector>

// Windows includes for D3D (winsock2.h must be before windows.h)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>

// FFmpeg includes
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/dict.h>
#include <libavutil/imgutils.h>
#include <libavutil/channel_layout.h>
#include <libavutil/samplefmt.h>
#include <libavutil/hwcontext.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace nccs {

namespace {

bool isRtspAuthFailureMessage(const std::string& text)
{
    std::string lowered = text;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lowered.find("401") != std::string::npos
        || lowered.find("unauthorized") != std::string::npos
        || lowered.find("authorization") != std::string::npos
        || lowered.find("authentication") != std::string::npos;
}

int defaultPayloadTypeForCodec(AVCodecID codecId)
{
    switch (codecId) {
    case AV_CODEC_ID_PCM_MULAW:
        return 0;
    case AV_CODEC_ID_PCM_ALAW:
        return 8;
    case AV_CODEC_ID_ADPCM_G722:
        return 9;
    case AV_CODEC_ID_PCM_S16BE:
        return 10;
    case AV_CODEC_ID_AAC:
    case AV_CODEC_ID_AAC_LATM:
        return 97;
    case AV_CODEC_ID_OPUS:
        return 111;
    default:
        return 96;
    }
}

QString audioCodecNameForStream(const AVCodecParameters* codecpar)
{
    if (!codecpar) {
        return QStringLiteral("audio");
    }

    switch (codecpar->codec_id) {
    case AV_CODEC_ID_PCM_MULAW:
        return QStringLiteral("PCMU");
    case AV_CODEC_ID_PCM_ALAW:
        return QStringLiteral("PCMA");
    case AV_CODEC_ID_ADPCM_G722:
        return QStringLiteral("G722");
    case AV_CODEC_ID_PCM_S16BE:
        return QStringLiteral("L16");
    case AV_CODEC_ID_AAC:
    case AV_CODEC_ID_AAC_LATM:
        return QStringLiteral("AAC");
    case AV_CODEC_ID_OPUS:
        return QStringLiteral("OPUS");
    default:
        return QString::fromUtf8(avcodec_get_name(codecpar->codec_id));
    }
}

constexpr int kAudioPcmUiEmitIntervalMs = 120;
constexpr int kMaxAudioBacklogMs = 250;

} // namespace

struct RTSPPlayerController::Impl
{
    std::string currentUrl;
    int channelId{0};
    bool isPlaying{false};
    std::string status{"Ready"};
    std::string renderFormat{"YUY2"};
    
    // Playback configuration options
    bool useTcp{true};
    bool enableOsd{false};
    bool enableHardwareDecode{false};
    bool maintainAspectRatio{true};
    
    // FFmpeg context
    AVFormatContext* formatCtx{nullptr};
    AVCodecContext* codecCtx{nullptr};
    AVCodecContext* audioCodecCtx{nullptr};
    SwsContext* swsCtx{nullptr};
    SwrContext* audioSwrCtx{nullptr};
    uint8_t* rgbBuffer{nullptr};
    int rgbBufferSize{0};
    int swsSrcWidth{0};
    int swsSrcHeight{0};
    AVPixelFormat swsSrcFormat{AV_PIX_FMT_NONE};
    std::chrono::steady_clock::time_point lastFrameDeliveryTime{};
    int targetRenderIntervalMs{66};
    int audioStreamIndex{-1};
    QAudioSink* audioSink{nullptr};
    QIODevice* audioDevice{nullptr};
    std::vector<uint8_t> audioPcmBuffer;
    std::vector<uint8_t> audioOutputBacklog;
    int audioPcmLineSize{0};
    qint64 lastAudioStatsPtsMs{-1};
    qint64 lastAudioBackpressureLogMs{0};
    qint64 lastAudioPcmUiEmitMs{0};
    int audioBytesPerFrame{0};

    std::atomic<int64_t> audioSinkWrites{0};
    std::atomic<int64_t> audioPartialWrites{0};
    std::atomic<int64_t> audioDroppedBytes{0};
    std::atomic<int64_t> audioBackpressureEvents{0};
    
    // Thread
    std::unique_ptr<std::thread> readThread;
    std::mutex mutex;
    std::mutex playStopMutex;
    std::atomic<bool> shouldStop{false};
    std::atomic<bool> connectPhase{false};
    
    // Callbacks
    VideoFrameCallback videoFrameCallback;
    AudioFrameStatsCallback audioFrameStatsCallback;
    MetadataCallback metadataCallback;
    SdpInfoCallback sdpInfoCallback;
    StatusCallback statusCallback;
    ErrorCallback errorCallback;
    DisconnectionCallback disconnectionCallback;

    HWND renderHwnd{nullptr};

    // VLC-style stream statistics (atomic for lock-free updates from read thread)
    std::atomic<int64_t> demuxedPackets{0};    // Packets read by av_read_frame (demuxed)
    std::atomic<int64_t> decodedFrames{0};    // Frames decoded by avcodec_receive_frame
    std::atomic<int64_t> lostPackets{0};       // Packets lost (read errors, corrupt, decode failures)
    std::atomic<int64_t> corruptPackets{0};    // Corrupt/unreadable packets
    std::atomic<int64_t> totalBytes{0};        // Total bytes read
};

RTSPPlayerController::RTSPPlayerController()
    : m_impl(std::make_unique<Impl>())
{
}

RTSPPlayerController::~RTSPPlayerController()
{
    cleanup();
}

bool RTSPPlayerController::initialize()
{
    LOG_INFO("RTSPPlayerController::initialize() called");
    
    try {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        
        LOG_INFO("Initializing FFmpeg network...");
        // Initialize FFmpeg
        avformat_network_init();
        LOG_INFO("FFmpeg network initialized successfully");
        
        m_impl->status = "Initialized";
        if (m_impl->statusCallback) {
            m_impl->statusCallback(m_impl->status);
        }
        
        LOG_INFO("RTSPPlayerController initialized successfully");
        return true;
    } catch (const std::exception& e) {
        LOG_ERROR(std::string("Exception in initialize: ") + e.what());
        std::cerr << "[RTSPController] Exception in initialize: " << e.what() << std::endl;
        if (m_impl->errorCallback) {
            m_impl->errorCallback(std::string("Initialization error: ") + e.what());
        }
        return false;
    } catch (...) {
        LOG_ERROR("Unknown exception in initialize");
        std::cerr << "[RTSPController] Unknown exception in initialize" << std::endl;
        if (m_impl->errorCallback) {
            m_impl->errorCallback("Unknown initialization error");
        }
        return false;
    }
}

void RTSPPlayerController::cleanup()
{
    LOG_INFO("RTSPPlayerController::cleanup() called");
    
    stopAll();
    
    // Wait for any background threads to finish
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    
    // Cleanup FFmpeg
    if (m_impl->swsCtx) {
        LOG_INFO("Freeing SWScale context");
        sws_freeContext(m_impl->swsCtx);
        m_impl->swsCtx = nullptr;
    }
        if (m_impl->rgbBuffer) {
            av_free(m_impl->rgbBuffer);
            m_impl->rgbBuffer = nullptr;
            m_impl->rgbBufferSize = 0;
        }
        if (m_impl->audioDevice) {
            m_impl->audioDevice->close();
            m_impl->audioDevice = nullptr;
        }
        if (m_impl->audioSink) {
            m_impl->audioSink->stop();
            delete m_impl->audioSink;
            m_impl->audioSink = nullptr;
        }
        if (m_impl->audioSwrCtx) {
            swr_free(&m_impl->audioSwrCtx);
        }
        if (m_impl->audioCodecCtx) {
            avcodec_free_context(&m_impl->audioCodecCtx);
            m_impl->audioCodecCtx = nullptr;
        }
        m_impl->audioPcmBuffer.clear();
        m_impl->audioOutputBacklog.clear();
        m_impl->audioPcmLineSize = 0;
        m_impl->lastAudioStatsPtsMs = -1;
        m_impl->lastAudioBackpressureLogMs = 0;
        m_impl->lastAudioPcmUiEmitMs = 0;
        m_impl->audioBytesPerFrame = 0;
        m_impl->audioSinkWrites.store(0, std::memory_order_relaxed);
        m_impl->audioPartialWrites.store(0, std::memory_order_relaxed);
        m_impl->audioDroppedBytes.store(0, std::memory_order_relaxed);
        m_impl->audioBackpressureEvents.store(0, std::memory_order_relaxed);
    
        if (m_impl->codecCtx) {
            LOG_INFO("Freeing codec context");
            avcodec_free_context(&m_impl->codecCtx);
            m_impl->codecCtx = nullptr;
    }
    
    if (m_impl->formatCtx) {
        LOG_INFO("Closing format context");
        avformat_close_input(&m_impl->formatCtx);
        m_impl->formatCtx = nullptr;
    }
    
    LOG_INFO("Deinitializing FFmpeg network");
    avformat_network_deinit();
    LOG_INFO("RTSPPlayerController cleanup completed");
}

bool RTSPPlayerController::play(const std::string& url, int channelId)
{
    std::lock_guard<std::mutex> playStopLock(m_impl->playStopMutex);

    std::cout << "\n[RTSP][UI_ENTRY] play(url, id) called! URL: " << url << " ID: " << channelId << std::endl;
    
    // Stop old thread first
    m_impl->shouldStop = true;
    
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        m_impl->currentUrl = url;
        m_impl->channelId = channelId;
        m_impl->isPlaying = false;
    }
    
    // Execute in new thread: wait for old thread to finish, then start new connection
    // This ensures UI thread is never blocked
    auto oldThread = std::move(m_impl->readThread);
    m_impl->readThread = std::make_unique<std::thread>([this, oldThread = std::move(oldThread)]() mutable {
        // Wait for old thread to finish
        if (oldThread && oldThread->joinable()) {
            oldThread->join();
        }
        
        m_impl->shouldStop = false; // 重置停止标志，允许新线程运行
        playSelfResearch();
    });
    
    return true;
}

bool RTSPPlayerController::stop(int channelId)
{
    // Serialize play/stop to avoid races with playSelfResearch().
    std::lock_guard<std::mutex> playStopLock(m_impl->playStopMutex);

    std::cout << "[RTSPController] stop() called for channel: " << channelId << std::endl;
    
    StatusCallback cb;
    std::string status;

    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        m_impl->connectPhase = false;

        const bool hasJoinableThread = m_impl->readThread && m_impl->readThread->joinable();
        if (!m_impl->isPlaying && !hasJoinableThread) {
            std::cout << "[RTSPController] Not currently playing, nothing to stop" << std::endl;
            return true;
        }

        std::cout << "[RTSPController] Stopping playback" << std::endl;
        m_impl->shouldStop = true;
    }

    // Join thread outside the lock to avoid deadlock
    if (m_impl->readThread && m_impl->readThread->joinable()) {
        if (std::this_thread::get_id() == m_impl->readThread->get_id()) {
            std::cout << "[RTSPController] Stop called from read thread, skipping self-join" << std::endl;
            return true;
        } else {
        std::cout << "[RTSPController] Joining read thread..." << std::endl;
        m_impl->readThread->join();
        m_impl->readThread.reset();
        std::cout << "[RTSPController] Read thread joined" << std::endl;
        }
    }

    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);

        // Cleanup FFmpeg context
        if (m_impl->formatCtx) {
            std::cout << "[RTSPController] Cleaning up FFmpeg format context" << std::endl;
            avformat_close_input(&m_impl->formatCtx);
            m_impl->formatCtx = nullptr;
        }

        if (m_impl->codecCtx) {
            std::cout << "[RTSPController] Cleaning up FFmpeg codec context" << std::endl;
            avcodec_free_context(&m_impl->codecCtx);
            m_impl->codecCtx = nullptr;
        }
        if (m_impl->audioDevice) {
            m_impl->audioDevice->close();
            m_impl->audioDevice = nullptr;
        }
        if (m_impl->audioSink) {
            m_impl->audioSink->stop();
            delete m_impl->audioSink;
            m_impl->audioSink = nullptr;
        }
        if (m_impl->audioSwrCtx) {
            swr_free(&m_impl->audioSwrCtx);
        }
        if (m_impl->audioCodecCtx) {
            avcodec_free_context(&m_impl->audioCodecCtx);
            m_impl->audioCodecCtx = nullptr;
        }

        if (m_impl->swsCtx) {
            std::cout << "[RTSPController] Cleaning up SWScale context" << std::endl;
            sws_freeContext(m_impl->swsCtx);
            m_impl->swsCtx = nullptr;
        }
        if (m_impl->rgbBuffer) {
            av_free(m_impl->rgbBuffer);
            m_impl->rgbBuffer = nullptr;
            m_impl->rgbBufferSize = 0;
        }
        m_impl->audioPcmBuffer.clear();
        m_impl->audioOutputBacklog.clear();
        m_impl->audioPcmLineSize = 0;
        m_impl->lastAudioStatsPtsMs = -1;
        m_impl->lastAudioBackpressureLogMs = 0;
        m_impl->lastAudioPcmUiEmitMs = 0;
        m_impl->audioBytesPerFrame = 0;
        m_impl->audioSinkWrites.store(0, std::memory_order_relaxed);
        m_impl->audioPartialWrites.store(0, std::memory_order_relaxed);
        m_impl->audioDroppedBytes.store(0, std::memory_order_relaxed);
        m_impl->audioBackpressureEvents.store(0, std::memory_order_relaxed);

        m_impl->isPlaying = false;
        m_impl->shouldStop = false;
        m_impl->status = "Stopped";

        cb = m_impl->statusCallback;
        status = m_impl->status;
    }

    std::cout << "[RTSPController] Stop completed, status: " << status << std::endl;
    if (cb) {
        cb(status);
    }

    return true;
}

bool RTSPPlayerController::stopAll()
{
    return stop(0);
}

void RTSPPlayerController::setVideoFrameCallback(VideoFrameCallback callback)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->videoFrameCallback = callback;
}

void RTSPPlayerController::setAudioFrameStatsCallback(AudioFrameStatsCallback callback)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->audioFrameStatsCallback = callback;
}

void RTSPPlayerController::setMetadataCallback(MetadataCallback callback)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->metadataCallback = callback;
}

void RTSPPlayerController::setSdpInfoCallback(SdpInfoCallback callback)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->sdpInfoCallback = callback;
}

void RTSPPlayerController::setStatusCallback(StatusCallback callback)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->statusCallback = callback;
}

void RTSPPlayerController::setErrorCallback(ErrorCallback callback)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->errorCallback = callback;
}

void RTSPPlayerController::setDisconnectionCallback(DisconnectionCallback callback)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->disconnectionCallback = callback;
}

bool RTSPPlayerController::isPlaying(int channelId) const
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->isPlaying;
}

std::string RTSPPlayerController::getStatus() const
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->status;
}

void RTSPPlayerController::setRenderFormat(const std::string& format)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->renderFormat = format;
}

std::string RTSPPlayerController::getRenderFormat() const
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->renderFormat;
}

void RTSPPlayerController::setRenderWindowHandle(void* hwnd)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->renderHwnd = static_cast<HWND>(hwnd);
}

void RTSPPlayerController::setUseTcp(bool useTcp)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->useTcp = useTcp;
}

bool RTSPPlayerController::getUseTcp() const
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->useTcp;
}

void RTSPPlayerController::setEnableOsd(bool enable)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->enableOsd = enable;
}

bool RTSPPlayerController::getEnableOsd() const
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->enableOsd;
}

void RTSPPlayerController::setEnableHardwareDecode(bool enable)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->enableHardwareDecode = enable;
}

bool RTSPPlayerController::getEnableHardwareDecode() const
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->enableHardwareDecode;
}

void RTSPPlayerController::setMaintainAspectRatio(bool maintain)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->maintainAspectRatio = maintain;
}

bool RTSPPlayerController::getMaintainAspectRatio() const
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->maintainAspectRatio;
}

RTSPPlayerController::StreamStats RTSPPlayerController::getStreamStats() const
{
    StreamStats stats;
    // Read atomic counters (no lock needed)
    stats.packetsReceived = m_impl->demuxedPackets.load(std::memory_order_relaxed);
    stats.packetsLost = m_impl->lostPackets.load(std::memory_order_relaxed);
    stats.corruptPackets = m_impl->corruptPackets.load(std::memory_order_relaxed);
    stats.packetsDisordered = 0; // TODO: implement disordered packet tracking
    stats.bytesReceived = m_impl->totalBytes.load(std::memory_order_relaxed);
    stats.frameCount = static_cast<int>(m_impl->decodedFrames.load(std::memory_order_relaxed));
    stats.audioSinkWrites = m_impl->audioSinkWrites.load(std::memory_order_relaxed);
    stats.audioPartialWrites = m_impl->audioPartialWrites.load(std::memory_order_relaxed);
    stats.audioDroppedBytes = m_impl->audioDroppedBytes.load(std::memory_order_relaxed);
    stats.audioBackpressureEvents = m_impl->audioBackpressureEvents.load(std::memory_order_relaxed);
    return stats;
}

void RTSPPlayerController::drainAudioOutput()
{
    if (!m_impl->audioSink || !m_impl->audioDevice || !m_impl->audioDevice->isOpen()) {
        return;
    }

    if (m_impl->audioOutputBacklog.empty()) {
        return;
    }

    const qint64 bytesFree = m_impl->audioSink->bytesFree();
    if (bytesFree <= 0) {
        m_impl->audioBackpressureEvents.fetch_add(1, std::memory_order_relaxed);
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (nowMs - m_impl->lastAudioBackpressureLogMs >= 1000) {
            std::cout << "[RTSP] audio sink backpressure, backlog bytes="
                      << m_impl->audioOutputBacklog.size() << std::endl;
            m_impl->lastAudioBackpressureLogMs = nowMs;
        }
        return;
    }

    const qint64 bytesToWrite = qMin<qint64>(bytesFree, static_cast<qint64>(m_impl->audioOutputBacklog.size()));
    if (bytesToWrite <= 0) {
        return;
    }

    const qint64 written = m_impl->audioDevice->write(
        reinterpret_cast<const char*>(m_impl->audioOutputBacklog.data()),
        bytesToWrite);
    if (written <= 0) {
        m_impl->audioBackpressureEvents.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    m_impl->audioSinkWrites.fetch_add(1, std::memory_order_relaxed);
    if (written < static_cast<qint64>(m_impl->audioOutputBacklog.size())) {
        m_impl->audioPartialWrites.fetch_add(1, std::memory_order_relaxed);
    }

    if (written >= static_cast<qint64>(m_impl->audioOutputBacklog.size())) {
        m_impl->audioOutputBacklog.clear();
    } else {
        m_impl->audioOutputBacklog.erase(
            m_impl->audioOutputBacklog.begin(),
            m_impl->audioOutputBacklog.begin() + static_cast<std::ptrdiff_t>(written));
    }
}

// ...
bool RTSPPlayerController::playSelfResearch()
{
    LOG_INFO(std::string("[RTSP] Starting playback for URL: ") + m_impl->currentUrl);
    std::cout << "[RTSP] Starting playback for URL: " << m_impl->currentUrl << std::endl;
    
    m_impl->status = "Connecting...";
    if (m_impl->statusCallback) {
        m_impl->statusCallback(m_impl->status);
    }
    
    LOG_INFO("[RTSP] Status updated to: Connecting...");
    
    // Open RTSP stream with FFmpeg
    // Use interrupt callback to force timeout, since stimeout may not work on Windows
    auto connectStartTime = std::chrono::steady_clock::now();
    const int connectTimeoutSec = 10; // 10s connection timeout (some cameras respond slowly)
    
    auto tryOpenWithTransport = [this, &connectStartTime, connectTimeoutSec](const char* transport, int& outRet) -> bool {
        LOG_INFO(std::string("[RTSP] Opening stream with transport=") + (transport && transport[0] != '\0' ? transport : "auto"));
        
        AVDictionary* options = nullptr;
        if (transport && transport[0] != '\0') {
            av_dict_set(&options, "rtsp_transport", transport, 0);
        }
        av_dict_set(&options, "user_agent", "NCCS-RTSP-Player", 0);
        av_dict_set(&options, "max_delay", "500000", 0);  // 500ms
        av_dict_set(&options, "analyzeduration", "1000000", 0);  // 1秒
        av_dict_set(&options, "probesize", "5000000", 0);  // 5MB
        av_dict_set(&options, "stimeout", "10000000", 0);  // 10秒超时（微秒）
        av_dict_set(&options, "buffer_size", "1048576", 0);  // 1MB
        av_dict_set(&options, "reorder_queue_size", "64", 0); 
        // 只在自动模式下设置prefer_tcp；显式TCP/UDP不应被覆盖
        if (!transport || transport[0] == '\0') {
            av_dict_set(&options, "rtsp_flags", "prefer_tcp", 0);
        }

        std::cout << "[RTSP] Opening stream with transport="
                  << (transport && transport[0] != '\0' ? transport : "auto")
                  << " (timeout=" << connectTimeoutSec << "s)" << std::endl;

        LOG_INFO("[RTSP] Allocating format context...");
        m_impl->formatCtx = avformat_alloc_context();
        
        // Set interrupt callback: abort on timeout or shouldStop
        struct InterruptCtx {
            std::chrono::steady_clock::time_point* startTime;
            std::atomic<bool>* shouldStop;
            std::atomic<bool>* connectPhase;
            int timeoutSec;
        };
        static thread_local InterruptCtx interruptCtx;
        interruptCtx.startTime = &connectStartTime;
        interruptCtx.shouldStop = &m_impl->shouldStop;
        interruptCtx.connectPhase = &m_impl->connectPhase;
        interruptCtx.timeoutSec = connectTimeoutSec;

        m_impl->formatCtx->interrupt_callback.opaque = &interruptCtx;
        m_impl->formatCtx->interrupt_callback.callback = [](void* opaque) -> int {
            auto* ctx = static_cast<InterruptCtx*>(opaque);
            if (ctx->shouldStop->load(std::memory_order_relaxed)) {
                return 1;
            }
            if (ctx->connectPhase->load(std::memory_order_relaxed)) {
                auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::steady_clock::now() - *ctx->startTime).count();
                return (elapsed >= ctx->timeoutSec) ? 1 : 0;
            }
            return 0;
        };
        m_impl->connectPhase = true;

        // [FIX] On Windows, FFmpeg's interrupt callback is not called during TCP connect()
        // causing avformat_open_input to hang indefinitely on unreachable hosts.
        // Use std::async + wait_for to implement hard timeout: set shouldStop to force abort if timeout.
        LOG_INFO("[RTSP] Calling avformat_open_input (with hard timeout)...");
        
        // Capture options by raw pointer so async thread can free it
        AVDictionary** pOptions = new AVDictionary*(options);
        auto openFuture = std::async(std::launch::async, [this, pOptions]() -> int {
            int r = avformat_open_input(&m_impl->formatCtx, m_impl->currentUrl.c_str(), nullptr, pOptions);
            av_dict_free(pOptions);
            delete pOptions;
            return r;
        });
        
        auto timeoutMs = std::chrono::milliseconds(connectTimeoutSec * 1000 + 2000); // 2s longer than interrupt callback
        auto status = openFuture.wait_for(timeoutMs);
        
        if (status == std::future_status::timeout) {
            // Hard timeout: interrupt callback couldn't abort FFmpeg (Windows TCP connect blocked)
            LOG_ERROR("[RTSP] HARD TIMEOUT: avformat_open_input did not return within timeout, forcing abort");
            std::cout << "[RTSP] HARD TIMEOUT: forcing abort after " << connectTimeoutSec << "s" << std::endl;
            m_impl->shouldStop = true;
            // Wait for the async worker to actually finish. std::launch::async future destructor blocks anyway;
            // doing it here explicitly lets us release the AVFormatContext to avoid native heap leaks across retries.
            openFuture.wait();
            (void)openFuture.get();
            if (m_impl->formatCtx) {
                avformat_close_input(&m_impl->formatCtx);
                m_impl->formatCtx = nullptr;
            }
            m_impl->shouldStop = false;
            m_impl->connectPhase = false;
            outRet = AVERROR_EXIT;
            LOG_ERROR("[RTSP] avformat_open_input hard timeout, resources released");
            return false;
        }
        
        outRet = openFuture.get();
        
        LOG_INFO(std::string("[RTSP] avformat_open_input returned: ") + std::to_string(outRet));
        
        if (outRet < 0) {
            char errBuf[128];
            av_strerror(outRet, errBuf, sizeof(errBuf));
            LOG_ERROR(std::string("[RTSP] avformat_open_input failed: ") + errBuf);
        } else {
            // Keep the interrupt callback active after connect so stop() can interrupt av_read_frame().
            // The callback only enforces the connection timeout while connectPhase is true.
        }
        
        return outRet >= 0;
    };

    int ret = 0;

    // 1) Let FFmpeg auto-negotiate transport first
    LOG_INFO("[RTSP] Trying auto transport...");
    bool opened = tryOpenWithTransport(nullptr, ret);
    if (!opened) {
        char errBuf[128];
        av_strerror(ret, errBuf, sizeof(errBuf));
        LOG_ERROR(std::string("[RTSP] Auto transport open failed: ") + errBuf + ", retrying with TCP...");
        std::cout << "[RTSP] Auto transport open failed: " << errBuf << ", retrying with TCP..." << std::endl;

        if (m_impl->formatCtx) {
            avformat_free_context(m_impl->formatCtx);
            m_impl->formatCtx = nullptr;
        }

        // 2) Force TCP
        connectStartTime = std::chrono::steady_clock::now(); // Reset timeout timer
        LOG_INFO("[RTSP] Trying TCP transport...");
        opened = tryOpenWithTransport("tcp", ret);
    }

    if (!opened) {
        char errBuf[128];
        av_strerror(ret, errBuf, sizeof(errBuf));
        LOG_ERROR(std::string("[RTSP] TCP open failed: ") + errBuf + ", retrying with UDP...");
        std::cout << "[RTSP] TCP open failed: " << errBuf << ", retrying with UDP..." << std::endl;

        if (m_impl->formatCtx) {
            avformat_free_context(m_impl->formatCtx);
            m_impl->formatCtx = nullptr;
        }

        // 3) Force UDP
        connectStartTime = std::chrono::steady_clock::now(); // Reset timeout timer
        LOG_INFO("[RTSP] Trying UDP transport...");
        opened = tryOpenWithTransport("udp", ret);
    }
    
    if (!opened) {
        char errBuf[128];
        av_strerror(ret, errBuf, sizeof(errBuf));
        const bool authFailure = isRtspAuthFailureMessage(errBuf);
        std::string error = authFailure
            ? "RTSP authentication failed: " + std::string(errBuf)
            : "Failed to open stream: " + std::string(errBuf);
        LOG_ERROR(std::string("[RTSP] ERROR: ") + error);
        std::cout << "[RTSP] ERROR: " << error << std::endl;
        
        m_impl->status = authFailure
            ? "Authentication failed"
            : "Connection failed: " + std::string(errBuf);
        if (m_impl->statusCallback) {
            m_impl->statusCallback(m_impl->status);
        }
        
        if (m_impl->errorCallback) {
            m_impl->errorCallback(error);
        }
        
        if (m_impl->formatCtx) {
            avformat_free_context(m_impl->formatCtx);
            m_impl->formatCtx = nullptr;
        }
        m_impl->connectPhase = false;
        m_impl->isPlaying = false;  // Reset playback flag
        
        return false;
    }
    
    LOG_INFO("[RTSP] Stream opened successfully");
    std::cout << "[RTSP] Stream opened successfully" << std::endl;
    
    // Connection timeout is only enforced while connectPhase is true.
    // After stream info is available, keep the callback alive so stop() can interrupt read_frame().
    std::cout << "[RTSP] Connection phase complete; runtime stop remains interruptible" << std::endl;

    LOG_INFO("[RTSP] Calling avformat_find_stream_info...");
    ret = avformat_find_stream_info(m_impl->formatCtx, nullptr);
    LOG_INFO(std::string("[RTSP] avformat_find_stream_info returned: ") + std::to_string(ret));
    m_impl->connectPhase = false;
    
    if (ret < 0) {
        char errBuf[128];
        av_strerror(ret, errBuf, sizeof(errBuf));
        std::string error = "Failed to find stream info: " + std::string(errBuf);
        LOG_ERROR(std::string("[RTSP] ERROR: ") + error);
        std::cout << "[RTSP] ERROR: " << error << std::endl;
        
        if (m_impl->errorCallback) {
            m_impl->errorCallback(error);
        }
        
        avformat_close_input(&m_impl->formatCtx);
        m_impl->formatCtx = nullptr;
        m_impl->connectPhase = false;
        m_impl->isPlaying = false;  // Reset playback flag
        
        return false;
    }
    
    LOG_INFO(std::string("[RTSP] Found ") + std::to_string(m_impl->formatCtx->nb_streams) + " streams");
    std::cout << "[RTSP] Found " << m_impl->formatCtx->nb_streams << " streams" << std::endl;
    
    // Find video stream.
    LOG_INFO("[RTSP] Finding video stream...");
    int videoStreamIndex = -1;
    for (unsigned int i = 0; i < m_impl->formatCtx->nb_streams; i++) {
        if (m_impl->formatCtx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            videoStreamIndex = static_cast<int>(i);
            break;
        }
    }
    
    if (videoStreamIndex == -1) {
        std::string error = "No video stream found";
        LOG_ERROR(std::string("[RTSP] ERROR: ") + error);
        std::cout << "[RTSP] ERROR: " << error << std::endl;
        
        if (m_impl->errorCallback) {
            m_impl->errorCallback(error);
        }
        
        avformat_close_input(&m_impl->formatCtx);
        m_impl->formatCtx = nullptr;
        m_impl->connectPhase = false;
        m_impl->isPlaying = false;  // Reset playback flag
        
        return false;
    }
    
    LOG_INFO(std::string("[RTSP] Video stream found at index ") + std::to_string(videoStreamIndex));
    std::cout << "[RTSP] Video stream found at index " << videoStreamIndex << std::endl;

    // Extract Metadata (Phase 1)
    {
        AVStream* vStream = m_impl->formatCtx->streams[videoStreamIndex];
        StreamMetadata meta;
        meta.width = vStream->codecpar->width;
        meta.height = vStream->codecpar->height;
        meta.codec = (vStream->codecpar->codec_id == AV_CODEC_ID_H264) ? "H264" : 
                     (vStream->codecpar->codec_id == AV_CODEC_ID_HEVC) ? "H265" : "Unknown";
        
        const char* profile_name = avcodec_profile_name(vStream->codecpar->codec_id, vStream->codecpar->profile);
        meta.profile = profile_name ? profile_name : "Unknown";
        meta.level = vStream->codecpar->level;
        
        const char* pix_fmt_name = av_get_pix_fmt_name((AVPixelFormat)vStream->codecpar->format);
        meta.pixelFormat = pix_fmt_name ? pix_fmt_name : "Unknown";
        
        if (vStream->avg_frame_rate.den > 0) {
            meta.fps = av_q2d(vStream->avg_frame_rate);
        }
        
        if (vStream->codecpar->extradata_size > 0) {
            meta.extradata = QByteArray((const char*)vStream->codecpar->extradata, vStream->codecpar->extradata_size);
        }
        
        meta.lastUpdateMs = QDateTime::currentMSecsSinceEpoch();
        
        if (m_impl->metadataCallback) {
            m_impl->metadataCallback(m_impl->channelId, meta);
        }
        emit metadataReady(m_impl->channelId, meta);
    }
    
    // Extract SDP Info from format context (fixes empty SDP translation)
    // The FFmpeg log interception cannot capture the full SDP body,
    // so we reconstruct it from the format context's stream parameters.
    {
        SDPInfo sdpInfo;
        sdpInfo.sessionName = "RTSP Stream";
        sdpInfo.origin = "- 0 1 IN IP4 0.0.0.0";
        sdpInfo.connectionAddr = "IN IP4 0.0.0.0";
        
        for (unsigned int i = 0; i < m_impl->formatCtx->nb_streams; i++) {
            AVStream* stream = m_impl->formatCtx->streams[i];
            SDPMediaDesc media;
            
            if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
                media.mediaType = "video";
                media.port = 0;
                media.transport = "RTP/AVP";
                media.payloadType = 96;
                media.clockRate = 90000;
                
                if (stream->codecpar->codec_id == AV_CODEC_ID_H264) {
                    media.codec = "H264";
                } else if (stream->codecpar->codec_id == AV_CODEC_ID_HEVC) {
                    media.codec = "H265";
                } else {
                    media.codec = avcodec_get_name(stream->codecpar->codec_id);
                }
                
                // [H265/H264] Universal Metadata Extraction (Supports HVCC, AVCC, and AnnexB)
                if (stream->codecpar->extradata_size > 4) {
                    const uint8_t* ex = stream->codecpar->extradata;
                    int exSize = stream->codecpar->extradata_size;

                    if (stream->codecpar->codec_id == AV_CODEC_ID_H264) {
                        if (ex[0] == 1) { // AVCC format
                            uint8_t profile = ex[1];
                            uint8_t compat = ex[2];
                            uint8_t level = ex[3];
                            char plid[8];
                            snprintf(plid, sizeof(plid), "%02X%02X%02X", profile, compat, level);
                            media.profileLevelId = plid;

                            int spsCount = ex[5] & 0x1F;
                            int offset = 6;
                            QString spropSets;
                            for (int j = 0; j < spsCount && offset + 2 <= exSize; j++) {
                                int spsLen = (ex[offset] << 8) | ex[offset + 1];
                                offset += 2;
                                if (offset + spsLen <= exSize) {
                                    QByteArray nal((const char*)(ex + offset), spsLen);
                                    if (!spropSets.isEmpty()) spropSets += ",";
                                    spropSets += nal.toBase64();
                                }
                                offset += spsLen;
                            }
                            if (offset < exSize) {
                                int ppsCount = ex[offset++];
                                for (int j = 0; j < ppsCount && offset + 2 <= exSize; j++) {
                                    int ppsLen = (ex[offset] << 8) | ex[offset + 1];
                                    offset += 2;
                                    if (offset + ppsLen <= exSize) {
                                        QByteArray nal((const char*)(ex + offset), ppsLen);
                                        if (!spropSets.isEmpty()) spropSets += ",";
                                        spropSets += nal.toBase64();
                                    }
                                    offset += ppsLen;
                                }
                            }
                            media.spropParameterSets = spropSets;
                        } else { // AnnexB format for H264
                            QString spropSets;
                            for (int i = 0; i < exSize - 4; ++i) {
                                if (ex[i] == 0 && ex[i+1] == 0 && ex[i+2] == 0 && ex[i+3] == 1) {
                                    int start = i + 4;
                                    int end = exSize;
                                    for (int j = start; j < exSize - 3; ++j) {
                                        if (ex[j] == 0 && ex[j+1] == 0 && (ex[j+2] == 1 || (ex[j+2] == 0 && ex[j+3] == 1))) {
                                            end = j; break;
                                        }
                                    }
                                    QByteArray nal((const char*)(ex + start), end - start);
                                    if (!spropSets.isEmpty()) spropSets += ",";
                                    spropSets += nal.toBase64();
                                    i = end - 1;
                                }
                            }
                            media.spropParameterSets = spropSets;
                        }
                    } else if (stream->codecpar->codec_id == AV_CODEC_ID_HEVC) {
                        QString vpsB64, spsB64, ppsB64;
                        if (ex[0] == 1) { // HVCC Mode
                            int offset = 23;
                            if (offset < exSize) {
                                uint8_t numOfArrays = ex[offset++];
                                for (uint8_t ai = 0; ai < numOfArrays && offset + 3 <= exSize; ++ai) {
                                    uint8_t nalUnitType = ex[offset++] & 0x3F;
                                    uint16_t numNalus = (static_cast<uint16_t>(ex[offset]) << 8) | ex[offset + 1];
                                    offset += 2;
                                    for (uint16_t ni = 0; ni < numNalus && offset + 2 <= exSize; ++ni) {
                                        uint16_t nalLen = (static_cast<uint16_t>(ex[offset]) << 8) | ex[offset + 1];
                                        offset += 2;
                                        if (offset + nalLen > exSize) break;
                                        QByteArray nal((const char*)(ex + offset), nalLen);
                                        if (nalUnitType == 32) { if(!vpsB64.isEmpty()) vpsB64+=","; vpsB64 += nal.toBase64(); }
                                        else if (nalUnitType == 33) { if(!spsB64.isEmpty()) spsB64+=","; spsB64 += nal.toBase64(); }
                                        else if (nalUnitType == 34) { if(!ppsB64.isEmpty()) ppsB64+=","; ppsB64 += nal.toBase64(); }
                                        offset += nalLen;
                                    }
                                }
                            }
                        } else { // AnnexB Mode for HEVC
                            for (int i = 0; i < exSize - 5; ++i) {
                                if (ex[i] == 0 && ex[i+1] == 0 && ex[i+2] == 0 && ex[i+3] == 1) {
                                    uint8_t type = (ex[i+4] >> 1) & 0x3F;
                                    int start = i + 4;
                                    int end = exSize;
                                    for (int j = start; j < exSize - 3; ++j) {
                                        if (ex[j] == 0 && ex[j+1] == 0 && (ex[j+2] == 1 || (ex[j+2] == 0 && ex[j+3] == 1))) {
                                            end = j; break;
                                        }
                                    }
                                    QByteArray nal((const char*)(ex + start), end - start);
                                    if (type == 32) { if(!vpsB64.isEmpty()) vpsB64+=","; vpsB64 += nal.toBase64(); }
                                    else if (type == 33) { if(!spsB64.isEmpty()) spsB64+=","; spsB64 += nal.toBase64(); }
                                    else if (type == 34) { if(!ppsB64.isEmpty()) ppsB64+=","; ppsB64 += nal.toBase64(); }
                                    i = end - 1;
                                }
                            }
                        }
                        if (!vpsB64.isEmpty()) media.attributes["sprop-vps"] = vpsB64;
                        if (!spsB64.isEmpty()) media.attributes["sprop-sps"] = spsB64;
                        if (!ppsB64.isEmpty()) media.attributes["sprop-pps"] = ppsB64;
                    }
                }
                
                media.controlUrl = "trackID=1";
                sdpInfo.mediaStreams.append(media);
            } else if (stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
                media.mediaType = "audio";
                media.port = 0;
                media.transport = "RTP/AVP";
                media.payloadType = defaultPayloadTypeForCodec(stream->codecpar->codec_id);
                media.codec = audioCodecNameForStream(stream->codecpar);
                media.clockRate = stream->codecpar->sample_rate > 0 ? stream->codecpar->sample_rate : 48000;
                media.controlUrl = QString("trackID=%1").arg(i + 1);

                const int channels = stream->codecpar->ch_layout.nb_channels;
                if (channels > 0) {
                    media.attributes["channels"] = QString::number(channels);
                }
                if (stream->codecpar->bit_rate > 0) {
                    media.attributes["bitrate-bps"] = QString::number(stream->codecpar->bit_rate);
                }

                sdpInfo.mediaStreams.append(media);
            }
        }
        
        // Build raw SDP lines for the translation display
        QStringList rawSdp;
        rawSdp << "v=0";
        rawSdp << QString("o=%1").arg(sdpInfo.origin);
        rawSdp << QString("s=%1").arg(sdpInfo.sessionName);
        rawSdp << QString("c=%1").arg(sdpInfo.connectionAddr);
        rawSdp << "t=0 0";
        for (const auto& media : sdpInfo.mediaStreams) {
            rawSdp << QString("m=%1 %2 %3 %4").arg(media.mediaType).arg(media.port).arg(media.transport).arg(media.payloadType);
            rawSdp << QString("a=rtpmap:%1 %2/%3").arg(media.payloadType).arg(media.codec).arg(media.clockRate);
            
            QString fmtp = QString("a=fmtp:%1").arg(media.payloadType);
            bool hasFmtp = false;

            if (!media.profileLevelId.isEmpty()) {
                fmtp += QString(" profile-level-id=%1").arg(media.profileLevelId);
                hasFmtp = true;
            }

            if (media.codec.toUpper() == "H265" || media.codec.toUpper() == "HEVC") {
                // H.265 Specific reconstruction
                if (media.attributes.contains("sprop-vps")) { fmtp += (hasFmtp ? ";" : " ") + QString("sprop-vps=%1").arg(media.attributes["sprop-vps"]); hasFmtp = true; }
                if (media.attributes.contains("sprop-sps")) { fmtp += (hasFmtp ? ";" : " ") + QString("sprop-sps=%1").arg(media.attributes["sprop-sps"]); hasFmtp = true; }
                if (media.attributes.contains("sprop-pps")) { fmtp += (hasFmtp ? ";" : " ") + QString("sprop-pps=%1").arg(media.attributes["sprop-pps"]); hasFmtp = true; }
            } else {
                // H.264 Fallback
                if (!media.spropParameterSets.isEmpty()) {
                    fmtp += (hasFmtp ? ";" : " ") + QString("sprop-parameter-sets=%1").arg(media.spropParameterSets);
                    hasFmtp = true;
                }
            }

            if (hasFmtp) rawSdp << fmtp;
            rawSdp << QString("a=control:%1").arg(media.controlUrl);
        }
        sdpInfo.rawLines = rawSdp;
        
        // Translate using SDPTranslator
        SDPTranslator translator;
        sdpInfo.translatedDescription = translator.translate(sdpInfo);
        
        if (m_impl->sdpInfoCallback) {
            m_impl->sdpInfoCallback(m_impl->channelId, sdpInfo);
        }
        emit sdpInfoReady(m_impl->channelId, sdpInfo);
    }
    
    // Get codec
    const AVCodecParameters* codecpar = m_impl->formatCtx->streams[videoStreamIndex]->codecpar;
    const AVCodecID codecId = codecpar ? static_cast<AVCodecID>(codecpar->codec_id) : AV_CODEC_ID_NONE;
    const char* codecName = avcodec_get_name(codecId);
    LOG_INFO(std::string("[RTSP] Finding decoder for codec_id=") + (codecName ? codecName : "unknown") +
             " (" + std::to_string(static_cast<int>(codecId)) + ")...");

    // Try hardware decoder first when enabled
    const AVCodec* codec = nullptr;
    bool hwDecodeActive = false;
    if (m_impl->enableHardwareDecode) {
        // Try D3D11VA hardware decoders
        if (codecId == AV_CODEC_ID_H264) {
            codec = avcodec_find_decoder_by_name("h264_d3d11va");
        } else if (codecId == AV_CODEC_ID_HEVC) {
            codec = avcodec_find_decoder_by_name("hevc_d3d11va");
        }
        if (codec) {
            hwDecodeActive = true;
            LOG_INFO(std::string("[RTSP] Using hardware decoder: ") + codec->name);
        }
    }
    if (!codec) {
        codec = avcodec_find_decoder(codecId);
    }
    if (!codec) {
        std::string error = std::string("Codec not found for codec_id=") + (codecName ? codecName : "unknown");
        LOG_ERROR(std::string("[RTSP] ERROR: ") + error);
        std::cout << "[RTSP] ERROR: " << error << std::endl;
        
        if (m_impl->errorCallback) {
            m_impl->errorCallback(error);
        }
        
        avformat_close_input(&m_impl->formatCtx);
        m_impl->formatCtx = nullptr;
        m_impl->isPlaying = false;  // Reset playback flag
        
        return false;
    }
    
    LOG_INFO(std::string("[RTSP] Codec found: ") + codec->name);
    std::cout << "[RTSP] Codec found: " << codec->name << std::endl;
    
    LOG_INFO("[RTSP] Allocating codec context...");
    m_impl->codecCtx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(m_impl->codecCtx, codecpar);

    // Set up D3D11 hardware device context if using hw decoder
    if (hwDecodeActive) {
        AVBufferRef* hwDeviceCtx = nullptr;
        int hwErr = av_hwdevice_ctx_create(&hwDeviceCtx, AV_HWDEVICE_TYPE_D3D11VA, nullptr, nullptr, 0);
        if (hwErr == 0 && hwDeviceCtx) {
            m_impl->codecCtx->hw_device_ctx = av_buffer_ref(hwDeviceCtx);
            LOG_INFO("[RTSP] D3D11 hardware device context created successfully");
            av_buffer_unref(&hwDeviceCtx);
        } else {
            LOG_WARNING("[RTSP] Failed to create D3D11 device context, falling back to software decode");
            hwDecodeActive = false;
            // Re-find software decoder
            codec = avcodec_find_decoder(codecId);
            if (codec) {
                avcodec_free_context(&m_impl->codecCtx);
                m_impl->codecCtx = avcodec_alloc_context3(codec);
                avcodec_parameters_to_context(m_impl->codecCtx, codecpar);
            }
        }
    }
    
    // Quality-oriented decoding settings (V4.1 Fix)
    // Avoid LOW_DELAY and FAST as they cause artifacts in jittery network streams
    m_impl->codecCtx->flags &= ~AV_CODEC_FLAG_LOW_DELAY;
    m_impl->codecCtx->flags2 &= ~AV_CODEC_FLAG2_FAST;
    
    // Enable error concealment and robustness (AV_EF_EXPLODE removed - too aggressive for network streams)
    m_impl->codecCtx->err_recognition = AV_EF_CAREFUL;
    m_impl->codecCtx->error_concealment = FF_EC_GUESS_MVS | FF_EC_DEBLOCK;
    
    const unsigned int hwThreads = std::thread::hardware_concurrency();
    const unsigned int decodeThreads = (std::min)((std::max)(hwThreads, 2u), 8u);
    m_impl->codecCtx->thread_count = static_cast<int>(decodeThreads);
    m_impl->codecCtx->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
    
    // Do NOT skip loop filter/IDCT as it causes blocking artifacts
    m_impl->codecCtx->skip_loop_filter = AVDISCARD_DEFAULT;
    m_impl->codecCtx->skip_idct = AVDISCARD_DEFAULT;
    m_impl->codecCtx->skip_frame = AVDISCARD_DEFAULT;

    LOG_INFO(std::string("[RTSP] codecpar extradata_size=") + std::to_string(codecpar ? codecpar->extradata_size : 0) +
             " width=" + std::to_string(codecpar ? codecpar->width : 0) +
             " height=" + std::to_string(codecpar ? codecpar->height : 0));
    
    LOG_INFO("[RTSP] Opening codec...");
    int openRet = avcodec_open2(m_impl->codecCtx, codec, nullptr);
    if (openRet < 0) {
        char errBuf[256];
        av_strerror(openRet, errBuf, sizeof(errBuf));
        std::string error = std::string("Failed to open codec: ") + errBuf;
        LOG_ERROR(std::string("[RTSP] ERROR: ") + error);
        std::cout << "[RTSP] ERROR: " << error << std::endl;
        
        if (m_impl->errorCallback) {
            m_impl->errorCallback(error);
        }
        
        avcodec_free_context(&m_impl->codecCtx);
        m_impl->codecCtx = nullptr;
        avformat_close_input(&m_impl->formatCtx);
        m_impl->formatCtx = nullptr;
        m_impl->connectPhase = false;
        m_impl->isPlaying = false;  // Reset playback flag
        
        return false;
    }
    
    LOG_INFO("[RTSP] Codec opened successfully");
    std::cout << "[RTSP][DIAG] Codec opened successfully" << std::endl;
    LOG_INFO(std::string("[RTSP] Stream resolution: ") + std::to_string(m_impl->codecCtx->width) + "x" + std::to_string(m_impl->codecCtx->height));
    std::cout << "[RTSP][DIAG] Stream resolution: " << m_impl->codecCtx->width << "x" << m_impl->codecCtx->height << std::endl;
    
    // Find video and audio streams.
    int audioStreamIndex = -1;
    videoStreamIndex = -1;
    for (unsigned int i = 0; i < m_impl->formatCtx->nb_streams; i++) {
        const auto type = m_impl->formatCtx->streams[i]->codecpar->codec_type;
        if (type == AVMEDIA_TYPE_VIDEO && videoStreamIndex == -1) {
            videoStreamIndex = static_cast<int>(i);
        } else if (type == AVMEDIA_TYPE_AUDIO && audioStreamIndex == -1) {
            audioStreamIndex = static_cast<int>(i);
        }
    }

    if (videoStreamIndex == -1) {
        std::cout << "[RTSP] ERROR: No video stream found!" << std::endl;
        avformat_close_input(&m_impl->formatCtx);
        m_impl->formatCtx = nullptr;
        m_impl->connectPhase = false;
        m_impl->isPlaying = false;
        return false;
    }

    std::cout << "[RTSP] Found video stream at index: " << videoStreamIndex << std::endl;

    m_impl->audioStreamIndex = audioStreamIndex;
    if (audioStreamIndex >= 0) {
        const AVStream* audioStream = m_impl->formatCtx->streams[audioStreamIndex];
        const AVCodecParameters* audioCodecpar = audioStream->codecpar;
        const AVCodec* audioCodec = avcodec_find_decoder(audioCodecpar->codec_id);
        if (audioCodec) {
            m_impl->audioCodecCtx = avcodec_alloc_context3(audioCodec);
            if (m_impl->audioCodecCtx && avcodec_parameters_to_context(m_impl->audioCodecCtx, audioCodecpar) >= 0) {
                if (m_impl->audioCodecCtx->sample_rate <= 0) {
                    m_impl->audioCodecCtx->sample_rate = audioCodecpar->sample_rate > 0 ? audioCodecpar->sample_rate : 48000;
                }
                if (m_impl->audioCodecCtx->ch_layout.nb_channels <= 0) {
                    av_channel_layout_default(&m_impl->audioCodecCtx->ch_layout,
                                              audioCodecpar->ch_layout.nb_channels > 0 ? audioCodecpar->ch_layout.nb_channels : 2);
                }
                if (avcodec_open2(m_impl->audioCodecCtx, audioCodec, nullptr) >= 0) {
                    QAudioFormat audioFormat;
                    audioFormat.setSampleRate(m_impl->audioCodecCtx->sample_rate > 0 ? m_impl->audioCodecCtx->sample_rate : 48000);
                    audioFormat.setChannelCount(m_impl->audioCodecCtx->ch_layout.nb_channels > 0 ? m_impl->audioCodecCtx->ch_layout.nb_channels : 2);
                    audioFormat.setSampleFormat(QAudioFormat::Int16);

                    if (audioFormat.isValid()) {
                        const QAudioDevice outputDevice = QMediaDevices::defaultAudioOutput();
                        m_impl->audioSink = new QAudioSink(outputDevice, audioFormat);
                        m_impl->audioSink->setBufferSize(qMax(4096, audioFormat.sampleRate() * audioFormat.channelCount() * 2 / 2));
                        m_impl->audioDevice = m_impl->audioSink->start();
                        m_impl->audioBytesPerFrame = qMax(1, audioFormat.channelCount() * 2);
                        m_impl->audioOutputBacklog.clear();

                        AVChannelLayout outLayout;
                        av_channel_layout_default(&outLayout, audioFormat.channelCount());
                        if (swr_alloc_set_opts2(&m_impl->audioSwrCtx,
                                                &outLayout,
                                                AV_SAMPLE_FMT_S16,
                                                audioFormat.sampleRate(),
                                                &m_impl->audioCodecCtx->ch_layout,
                                                m_impl->audioCodecCtx->sample_fmt,
                                                m_impl->audioCodecCtx->sample_rate,
                                                0,
                                                nullptr) >= 0
                            && swr_init(m_impl->audioSwrCtx) >= 0) {
                            std::cout << "[RTSP] Audio output initialized: "
                                      << audioFormat.sampleRate() << " Hz, "
                                      << audioFormat.channelCount() << " ch" << std::endl;
                        } else {
                            std::cout << "[RTSP] WARNING: audio resampler init failed, audio playback disabled" << std::endl;
                            if (m_impl->audioSwrCtx) {
                                swr_free(&m_impl->audioSwrCtx);
                            }
                        }
                        av_channel_layout_uninit(&outLayout);
                    } else {
                        std::cout << "[RTSP] WARNING: invalid audio format, audio playback disabled" << std::endl;
                    }
                } else {
                    std::cout << "[RTSP] WARNING: failed to open audio codec, playback disabled" << std::endl;
                    if (m_impl->audioCodecCtx) {
                        avcodec_free_context(&m_impl->audioCodecCtx);
                    }
                }
            }
        }
    }

    m_impl->isPlaying = true;
    m_impl->shouldStop = false;
    m_impl->status = "Playing";
    
    if (m_impl->statusCallback) {
        m_impl->statusCallback(m_impl->status);
    }
    
    // playSelfResearch() 
    std::cout << "[RTSP] Starting readLoop (already in background thread)..." << std::endl;
    readLoop(videoStreamIndex, audioStreamIndex);
    
    return true;
}

void RTSPPlayerController::readLoop(int videoStreamIndex, int audioStreamIndex)
{
    std::cout << "[RTSP] >>> readLoop EXECUTING <<<" << std::endl;
    AVPacket* packet = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    
    int consecutiveErrors = 0;
    const int MAX_CONSECUTIVE_ERRORS = 30; // ~3s at 100ms sleep

    int frameReadCount = 0;
    while (!m_impl->shouldStop && m_impl->formatCtx) {
        if (m_impl->shouldStop.load(std::memory_order_relaxed)) {
            break;
        }

        int ret = av_read_frame(m_impl->formatCtx, packet);
        if (ret < 0) {
            consecutiveErrors++;
            m_impl->lostPackets.fetch_add(1, std::memory_order_relaxed);
            char errBuf[128] = {0};
            av_strerror(ret, errBuf, sizeof(errBuf));
            std::cout << "[RTSP] read_frame error #" << consecutiveErrors
                      << ": code=" << ret << " (" << errBuf << ")"
                      << " shouldStop=" << m_impl->shouldStop.load()
                      << " formatCtx=" << (m_impl->formatCtx ? "ok" : "null") << std::endl;
            if (ret == AVERROR_EOF) {
                std::cout << "[RTSP] EOF reached, stopping readLoop" << std::endl;
                break;
            }
            if (consecutiveErrors >= MAX_CONSECUTIVE_ERRORS) {
                std::cout << "[RTSP] Too many consecutive read errors (" << consecutiveErrors << "), stopping" << std::endl;
                break;
            }
            // Transient error: wait briefly and retry
            av_packet_unref(packet);
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        consecutiveErrors = 0; // Reset on successful read
        
        if (packet->stream_index == audioStreamIndex) {
            m_impl->demuxedPackets.fetch_add(1, std::memory_order_relaxed);
            m_impl->totalBytes.fetch_add(packet->size, std::memory_order_relaxed);

            if (m_impl->audioCodecCtx) {
                ret = avcodec_send_packet(m_impl->audioCodecCtx, packet);
                if (ret < 0) {
                    char errBuf[128] = {0};
                    av_strerror(ret, errBuf, sizeof(errBuf));
                    std::cout << "[RTSP] audio avcodec_send_packet failed: code=" << ret
                              << " (" << errBuf << ")" << std::endl;
                    av_packet_unref(packet);
                    continue;
                }

                while (ret >= 0) {
                    if (m_impl->shouldStop.load(std::memory_order_relaxed)) {
                        break;
                    }

                    ret = avcodec_receive_frame(m_impl->audioCodecCtx, frame);
                    if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
                        break;
                    }
                    if (ret < 0) {
                        char errBuf[128] = {0};
                        av_strerror(ret, errBuf, sizeof(errBuf));
                        std::cout << "[RTSP] audio avcodec_receive_frame failed: code=" << ret
                                  << " (" << errBuf << ")" << std::endl;
                        break;
                    }

                    int pcmSize = 0;
                    int outChannels = 0;
                    int outSampleRate = 0;
                    if (m_impl->audioSwrCtx && m_impl->audioSink && m_impl->audioDevice) {
                        outChannels = qMax(1, m_impl->audioSink->format().channelCount());
                        outSampleRate = qMax(1, m_impl->audioSink->format().sampleRate());
                        const int srcSampleRate = frame->sample_rate > 0
                            ? frame->sample_rate
                            : qMax(1, m_impl->audioCodecCtx->sample_rate);
                        const int maxOutSamples = av_rescale_rnd(
                            swr_get_delay(m_impl->audioSwrCtx, srcSampleRate) + frame->nb_samples,
                            outSampleRate,
                            srcSampleRate,
                            AV_ROUND_UP);

                        if (maxOutSamples > 0) {
                            const int requiredPcmSize = av_samples_get_buffer_size(
                                &m_impl->audioPcmLineSize,
                                outChannels,
                                maxOutSamples,
                                AV_SAMPLE_FMT_S16,
                                1);
                            if (requiredPcmSize > 0) {
                                if (static_cast<int>(m_impl->audioPcmBuffer.size()) < requiredPcmSize) {
                                    m_impl->audioPcmBuffer.resize(requiredPcmSize);
                                }
                                uint8_t* outputData = m_impl->audioPcmBuffer.data();
                                int outputLineSize = m_impl->audioPcmLineSize;
                                const int converted = swr_convert(
                                    m_impl->audioSwrCtx,
                                    &outputData,
                                    maxOutSamples,
                                    const_cast<const uint8_t**>(frame->extended_data),
                                    frame->nb_samples);
                                if (converted > 0) {
                                    pcmSize = av_samples_get_buffer_size(
                                        &outputLineSize,
                                        outChannels,
                                        converted,
                                        AV_SAMPLE_FMT_S16,
                                        1);
                                    if (pcmSize > 0 && m_impl->audioDevice->isOpen()) {
                                        // Keep the decode loop append-only; audio device writes are drained separately
                                        // so sink backpressure does not turn every frame into a blocking write path.
                                        const size_t oldBacklogSize = m_impl->audioOutputBacklog.size();
                                        m_impl->audioOutputBacklog.insert(
                                            m_impl->audioOutputBacklog.end(),
                                            m_impl->audioPcmBuffer.begin(),
                                            m_impl->audioPcmBuffer.begin() + pcmSize);

                                        const int bytesPerSecond = qMax(1, outSampleRate * outChannels * 2);
                                        const size_t maxBacklogBytes = static_cast<size_t>(
                                            qMax(bytesPerSecond / 8, (bytesPerSecond * kMaxAudioBacklogMs) / 1000));
                                        if (m_impl->audioOutputBacklog.size() > maxBacklogBytes) {
                                            const size_t overflow = m_impl->audioOutputBacklog.size() - maxBacklogBytes;
                                            m_impl->audioOutputBacklog.erase(
                                                m_impl->audioOutputBacklog.begin(),
                                                m_impl->audioOutputBacklog.begin() + static_cast<std::ptrdiff_t>(overflow));
                                            m_impl->audioDroppedBytes.fetch_add(static_cast<int64_t>(overflow), std::memory_order_relaxed);
                                            m_impl->audioBackpressureEvents.fetch_add(1, std::memory_order_relaxed);
                                            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
                                            if (nowMs - m_impl->lastAudioBackpressureLogMs >= 1000) {
                                                std::cout << "[RTSP] audio backlog overflow, dropped bytes="
                                                          << overflow << " backlog=" << m_impl->audioOutputBacklog.size() << std::endl;
                                                m_impl->lastAudioBackpressureLogMs = nowMs;
                                            }
                                        } else if (oldBacklogSize > 0) {
                                            m_impl->audioBackpressureEvents.fetch_add(1, std::memory_order_relaxed);
                                        }

                                        drainAudioOutput();

                                        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
                                        if (nowMs - m_impl->lastAudioPcmUiEmitMs >= kAudioPcmUiEmitIntervalMs) {
                                            m_impl->lastAudioPcmUiEmitMs = nowMs;
                                            const int snapshotBytes = qMin(pcmSize, bytesPerSecond / 10);
                                            if (snapshotBytes > 0) {
                                                const QByteArray pcmBytes(
                                                    reinterpret_cast<const char*>(m_impl->audioPcmBuffer.data()),
                                                    snapshotBytes);
                                                emit audioPcmReady(m_impl->channelId,
                                                                   pcmBytes,
                                                                   outSampleRate,
                                                                   outChannels);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    if (m_impl->audioFrameStatsCallback) {
                        const AVRational timeBase = m_impl->formatCtx->streams[audioStreamIndex]->time_base;
                        const qint64 ptsMs = frame->pts != AV_NOPTS_VALUE
                            ? av_rescale_q(frame->pts, timeBase, AVRational{1, 1000})
                            : (packet->pts != AV_NOPTS_VALUE
                                ? av_rescale_q(packet->pts, timeBase, AVRational{1, 1000})
                                : -1);
                        const bool shouldEmitAudioStats =
                            ptsMs >= 0
                            && (m_impl->lastAudioStatsPtsMs < 0 || (ptsMs - m_impl->lastAudioStatsPtsMs) >= 15);
                        if (shouldEmitAudioStats) {
                            m_impl->lastAudioStatsPtsMs = ptsMs;
                            m_impl->audioFrameStatsCallback(
                                m_impl->channelId,
                                ptsMs,
                                packet->size,
                                pcmSize,
                                outSampleRate,
                                outChannels);
                        }
                    }

                    av_frame_unref(frame);
                }
            }
        } else if (packet->stream_index == videoStreamIndex) {
            frameReadCount++;
            m_impl->demuxedPackets.fetch_add(1, std::memory_order_relaxed);
            m_impl->totalBytes.fetch_add(packet->size, std::memory_order_relaxed);
            
            if (frameReadCount <= 5 || frameReadCount % 100 == 0) {
                std::cout << "[RTSP] read_frame #" << frameReadCount
                          << " size=" << packet->size
                          << " key=" << ((packet->flags & AV_PKT_FLAG_KEY) ? 1 : 0)
                          << std::endl;
            }
            ret = avcodec_send_packet(m_impl->codecCtx, packet);
            if (ret < 0) {
                char errBuf[128] = {0};
                av_strerror(ret, errBuf, sizeof(errBuf));
                std::cout << "[RTSP] avcodec_send_packet failed: code=" << ret
                          << " (" << errBuf << ")" << std::endl;
                av_packet_unref(packet);
                continue;
            }

            while (ret >= 0) {
                if (m_impl->shouldStop.load(std::memory_order_relaxed)) {
                    break;
                }
                ret = avcodec_receive_frame(m_impl->codecCtx, frame);
                if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) break;
                else if (ret < 0) {
                    char errBuf[128] = {0};
                    av_strerror(ret, errBuf, sizeof(errBuf));
                    std::cout << "[RTSP] avcodec_receive_frame failed: code=" << ret
                              << " (" << errBuf << ")" << std::endl;
                    break;
                }

                static int decodedCount = 0;
                decodedCount++;
                m_impl->decodedFrames.fetch_add(1, std::memory_order_relaxed);

                if (decodedCount <= 3 || decodedCount % 100 == 0) {
                    std::cout << "[RTSP] decoded #" << decodedCount
                              << " " << frame->width << "x" << frame->height
                              << " key=" << ((frame->flags & AV_FRAME_FLAG_KEY) ? 1 : 0)
                              << std::endl;
                }

                // Frame pacing: skip rendering if too soon since last frame
                if (m_impl->targetRenderIntervalMs > 0) {
                    auto now = std::chrono::steady_clock::now();
                    auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                        now - m_impl->lastFrameDeliveryTime).count();
                    if (elapsedMs < m_impl->targetRenderIntervalMs) {
                        av_frame_unref(frame);
                        continue;
                    }
                }

                if (m_impl->videoFrameCallback) {
                    const int srcWidth = frame->width > 0 ? frame->width : m_impl->codecCtx->width;
                    const int srcHeight = frame->height > 0 ? frame->height : m_impl->codecCtx->height;
                    const AVPixelFormat srcFormat = static_cast<AVPixelFormat>(frame->format);
                    if (srcWidth <= 0 || srcHeight <= 0 || srcFormat == AV_PIX_FMT_NONE) {
                        av_frame_unref(frame);
                        continue;
                    }

                    // Download hardware frame to CPU memory if needed
                    AVFrame* workFrame = frame;
                    AVFrame* hwFrame = nullptr;
                    if (frame->hw_frames_ctx) {
                        hwFrame = av_frame_alloc();
                        if (av_hwframe_transfer_data(hwFrame, frame, 0) < 0) {
                            av_frame_free(&hwFrame);
                            av_frame_unref(frame);
                            continue;
                        }
                        workFrame = hwFrame;
                    }

                    const AVPixelFormat workFormat = static_cast<AVPixelFormat>(workFrame->format);

                    if (m_impl->swsCtx &&
                        (m_impl->swsSrcWidth != srcWidth ||
                         m_impl->swsSrcHeight != srcHeight ||
                         m_impl->swsSrcFormat != workFormat)) {
                        sws_freeContext(m_impl->swsCtx);
                        m_impl->swsCtx = nullptr;
                    }

                    if (!m_impl->swsCtx) {
                        m_impl->swsCtx = sws_getContext(srcWidth, srcHeight,
                            workFormat, srcWidth, srcHeight,
                            AV_PIX_FMT_RGB24, SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
                        m_impl->swsSrcWidth = srcWidth;
                        m_impl->swsSrcHeight = srcHeight;
                        m_impl->swsSrcFormat = workFormat;
                    }

                    if (m_impl->swsCtx) {
                        const int rgbSize = av_image_get_buffer_size(AV_PIX_FMT_RGB24, srcWidth, srcHeight, 1);
                        if (rgbSize <= 0) {
                            av_frame_unref(frame);
                            continue;
                        }
                        if (!m_impl->rgbBuffer || m_impl->rgbBufferSize < rgbSize) {
                            if (m_impl->rgbBuffer) {
                                av_free(m_impl->rgbBuffer);
                            }
                            m_impl->rgbBuffer = static_cast<uint8_t*>(av_malloc(rgbSize));
                            m_impl->rgbBufferSize = rgbSize;
                        }
                        if (!m_impl->rgbBuffer) {
                            av_frame_unref(frame);
                            continue;
                        }

                        uint8_t* dstData[4] = { m_impl->rgbBuffer, nullptr, nullptr, nullptr };
                        int dstLinesize[4] = { 3 * srcWidth, 0, 0, 0 };

                        sws_scale(m_impl->swsCtx, workFrame->data, workFrame->linesize, 0, srcHeight, dstData, dstLinesize);

                        m_impl->lastFrameDeliveryTime = std::chrono::steady_clock::now();
                        const qint64 ptsMs = frame->pts != AV_NOPTS_VALUE
                            ? av_rescale_q(frame->pts, m_impl->formatCtx->streams[videoStreamIndex]->time_base, AVRational{1, 1000})
                            : -1;
                        m_impl->videoFrameCallback(m_impl->channelId, reinterpret_cast<const char*>(m_impl->rgbBuffer), rgbSize,
                            srcWidth, srcHeight, ptsMs, false,
                            (frame->flags & AV_FRAME_FLAG_KEY) != 0, frame->pict_type, packet->size);
                    }
                    if (hwFrame) av_frame_free(&hwFrame);
                }
                av_frame_unref(frame);
            }
        }
        av_packet_unref(packet);
        if (!m_impl->audioOutputBacklog.empty()) {
            drainAudioOutput();
        }
    }
    
    av_frame_free(&frame);
    av_packet_free(&packet);
    
    // Cleanup playback state and FFmpeg resources
    if (m_impl->swsCtx) {
        sws_freeContext(m_impl->swsCtx);
        m_impl->swsCtx = nullptr;
    }
    if (m_impl->rgbBuffer) {
        av_free(m_impl->rgbBuffer);
        m_impl->rgbBuffer = nullptr;
        m_impl->rgbBufferSize = 0;
    }
    if (m_impl->codecCtx) {
        avcodec_free_context(&m_impl->codecCtx);
        m_impl->codecCtx = nullptr;
    }
    if (m_impl->formatCtx) {
        avformat_close_input(&m_impl->formatCtx);
        m_impl->formatCtx = nullptr;
    }
    m_impl->connectPhase = false;
    m_impl->isPlaying = false;
    m_impl->status = "Stopped";
    std::cout << "[RTSP] readLoop EXITING: shouldStop=" << m_impl->shouldStop.load()
              << " formatCtx=" << (m_impl->formatCtx ? "ok" : "null")
              << " consecutiveErrors=" << consecutiveErrors << std::endl;
    if (m_impl->statusCallback) {
        m_impl->statusCallback(m_impl->status);
    }
    
    std::cout << "[RTSP] readLoop FINISHED, resources cleaned up" << std::endl;
}

} // namespace nccs
