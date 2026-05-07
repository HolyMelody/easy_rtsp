#include "RTSPPlayerController.h"
#include "infrastructure/logging/FileLogger.h"
#include "analysis/SDPTranslator.h"
#include "analysis/SDPParser.h"
#include "analysis/NALUParser.h"
#include <QDateTime>

#include <iostream>
#include <memory>
#include <mutex>
#include <functional>
#include <thread>
#include <chrono>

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
#include <libswscale/swscale.h>
}

namespace nccs {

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
    SwsContext* swsCtx{nullptr};
    
    // Thread
    std::unique_ptr<std::thread> readThread;
    std::mutex mutex;
    std::mutex playStopMutex;
    std::atomic<bool> shouldStop{false};
    
    // Callbacks
    VideoFrameCallback videoFrameCallback;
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
    LOG_INFO(std::string("RTSPPlayerController::play() called with URL: ") + url + ", channel: " + std::to_string(channelId));
    
    // Serialize play/stop to avoid stop() freeing FFmpeg context while playSelfResearch() is still using it.
    std::lock_guard<std::mutex> playStopLock(m_impl->playStopMutex);

    std::cout << "[RTSPController] play() called with URL: " << url << ", channel: " << channelId << std::endl;

    ErrorCallback errorCb;
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);

        if (m_impl->isPlaying) {
            std::cout << "[RTSPController] ERROR: Already playing, cannot start new playback" << std::endl;
            errorCb = m_impl->errorCallback;
            // fallthrough: return false below (outside lock)
        } else {
            m_impl->currentUrl = url;
            m_impl->channelId = channelId;
            m_impl->shouldStop = false;
            // Mark playing early so that concurrent stop/play don't race while we connect.
            m_impl->isPlaying = true;
        }
    }

    if (errorCb) {
        errorCb("Already playing");
        return false;
    }

    LOG_INFO("[RTSP] Calling playSelfResearch in background thread...");
    
    // Run playSelfResearch in a separate thread to avoid blocking UI
    bool* resultPtr = new bool(false);
    std::thread playThread([this, resultPtr]() {
        *resultPtr = playSelfResearch();
    });
    playThread.detach();
    
    // Don't wait for the thread to complete - return immediately
    // The status callback will notify when connection succeeds or fails
    LOG_INFO("[RTSP] playSelfResearch started in background");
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

        if (!m_impl->isPlaying) {
            std::cout << "[RTSPController] Not currently playing, nothing to stop" << std::endl;
            return true;
        }

        std::cout << "[RTSPController] Stopping playback" << std::endl;
        m_impl->shouldStop = true;
    }

    // Join thread outside the lock to avoid deadlock
    if (m_impl->readThread && m_impl->readThread->joinable()) {
        std::cout << "[RTSPController] Joining read thread..." << std::endl;
        m_impl->readThread->join();
        m_impl->readThread.reset();
        std::cout << "[RTSPController] Read thread joined" << std::endl;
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

        if (m_impl->swsCtx) {
            std::cout << "[RTSPController] Cleaning up SWScale context" << std::endl;
            sws_freeContext(m_impl->swsCtx);
            m_impl->swsCtx = nullptr;
        }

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
    stats.packetsDisordered = m_impl->corruptPackets.load(std::memory_order_relaxed);
    stats.bytesReceived = m_impl->totalBytes.load(std::memory_order_relaxed);
    stats.frameCount = static_cast<int>(m_impl->decodedFrames.load(std::memory_order_relaxed));
    return stats;
}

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
    auto tryOpenWithTransport = [this](const char* transport, int& outRet) -> bool {
        LOG_INFO(std::string("[RTSP] Opening stream with transport=") + (transport && transport[0] != '\0' ? transport : "auto"));
        
        AVDictionary* options = nullptr;
        if (transport && transport[0] != '\0') {
            av_dict_set(&options, "rtsp_transport", transport, 0);
        }
        av_dict_set(&options, "user_agent", "NCCS-RTSP-Player", 0);
        av_dict_set(&options, "max_delay", "500000", 0);  // 500ms
        av_dict_set(&options, "analyzeduration", "1000000", 0);  // 1秒
        av_dict_set(&options, "probesize", "5000000", 0);  // 5MB
        av_dict_set(&options, "stimeout", "5000000", 0);  // 5秒超时（微秒）
        av_dict_set(&options, "rw_timeout", "5000000", 0);  // 读写超时5秒（微秒）
        av_dict_set(&options, "buffer_size", "327680", 0);  // 320KB

        std::cout << "[RTSP] Opening stream with transport="
                  << (transport && transport[0] != '\0' ? transport : "auto")
                  << " (timeout=5s)" << std::endl;

        LOG_INFO("[RTSP] Allocating format context...");
        m_impl->formatCtx = avformat_alloc_context();
        // 移除可能导致问题的标志
        // m_impl->formatCtx->flags |= AVFMT_FLAG_NOBUFFER;
        // m_impl->formatCtx->flags |= AVFMT_FLAG_DISCARD_CORRUPT;

        LOG_INFO("[RTSP] Calling avformat_open_input...");
        outRet = avformat_open_input(&m_impl->formatCtx, m_impl->currentUrl.c_str(), nullptr, &options);
        av_dict_free(&options);
        
        LOG_INFO(std::string("[RTSP] avformat_open_input returned: ") + std::to_string(outRet));
        
        if (outRet < 0) {
            char errBuf[128];
            av_strerror(outRet, errBuf, sizeof(errBuf));
            LOG_ERROR(std::string("[RTSP] avformat_open_input failed: ") + errBuf);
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
        LOG_INFO("[RTSP] Trying UDP transport...");
        opened = tryOpenWithTransport("udp", ret);
    }
    
    if (!opened) {
        char errBuf[128];
        av_strerror(ret, errBuf, sizeof(errBuf));
        std::string error = "Failed to open stream: " + std::string(errBuf);
        LOG_ERROR(std::string("[RTSP] ERROR: ") + error);
        std::cout << "[RTSP] ERROR: " << error << std::endl;
        
        m_impl->status = "Connection failed: " + std::string(errBuf);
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
        m_impl->isPlaying = false;  // 重置播放标志
        
        return false;
    }
    
    LOG_INFO("[RTSP] Stream opened successfully");
    std::cout << "[RTSP] Stream opened successfully" << std::endl;
    
    LOG_INFO("[RTSP] Calling avformat_find_stream_info...");
    ret = avformat_find_stream_info(m_impl->formatCtx, nullptr);
    LOG_INFO(std::string("[RTSP] avformat_find_stream_info returned: ") + std::to_string(ret));
    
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
        m_impl->isPlaying = false;  // 重置播放标志
        
        return false;
    }
    
    LOG_INFO(std::string("[RTSP] Found ") + std::to_string(m_impl->formatCtx->nb_streams) + " streams");
    std::cout << "[RTSP] Found " << m_impl->formatCtx->nb_streams << " streams" << std::endl;
    
    // Find video stream
    LOG_INFO("[RTSP] Finding video stream...");
    int videoStreamIndex = -1;
    for (unsigned int i = 0; i < m_impl->formatCtx->nb_streams; i++) {
        if (m_impl->formatCtx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            videoStreamIndex = i;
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
        m_impl->isPlaying = false;  // 重置播放标志
        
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
                media.payloadType = 97;
                media.clockRate = 8000;
                media.codec = avcodec_get_name(stream->codecpar->codec_id);
                media.controlUrl = "trackID=2";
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
    const AVCodec* codec = avcodec_find_decoder(codecId);
    if (!codec) {
        std::string error = std::string("Codec not found for codec_id=") + (codecName ? codecName : "unknown");
        LOG_ERROR(std::string("[RTSP] ERROR: ") + error);
        std::cout << "[RTSP] ERROR: " << error << std::endl;
        
        if (m_impl->errorCallback) {
            m_impl->errorCallback(error);
        }
        
        avformat_close_input(&m_impl->formatCtx);
        m_impl->formatCtx = nullptr;
        m_impl->isPlaying = false;  // 重置播放标志
        
        return false;
    }
    
    LOG_INFO(std::string("[RTSP] Codec found: ") + codec->name);
    std::cout << "[RTSP] Codec found: " << codec->name << std::endl;
    
    LOG_INFO("[RTSP] Allocating codec context...");
    m_impl->codecCtx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(m_impl->codecCtx, codecpar);
    
    // Quality-oriented decoding settings (V4.1 Fix)
    // Avoid LOW_DELAY and FAST as they cause artifacts in jittery network streams
    m_impl->codecCtx->flags &= ~AV_CODEC_FLAG_LOW_DELAY;
    m_impl->codecCtx->flags2 &= ~AV_CODEC_FLAG2_FAST;
    
    // Enable error concealment and robustness
    m_impl->codecCtx->err_recognition = AV_EF_CAREFUL | AV_EF_EXPLODE; 
    m_impl->codecCtx->error_concealment = FF_EC_GUESS_MVS | FF_EC_DEBLOCK;
    
    // Multi-threading for performance without sacrificing quality
    m_impl->codecCtx->thread_count = 0; // Auto threads
    m_impl->codecCtx->thread_type = FF_THREAD_FRAME; // Frame-level parallelism is more stable
    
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
        m_impl->isPlaying = false;  // 重置播放标志
        
        return false;
    }
    
    LOG_INFO("[RTSP] Codec opened successfully");
    LOG_INFO(std::string("[RTSP] Stream resolution: ") + std::to_string(m_impl->codecCtx->width) + "x" + std::to_string(m_impl->codecCtx->height));
    std::cout << "[RTSP] Codec opened successfully" << std::endl;
    std::cout << "[RTSP] Stream resolution: " << m_impl->codecCtx->width << "x" << m_impl->codecCtx->height << std::endl;
    
    m_impl->isPlaying = true;
    m_impl->shouldStop = false;
    m_impl->status = "Playing";
    
    LOG_INFO("[RTSP] Starting read thread...");
    std::cout << "[RTSP] Starting read thread..." << std::endl;
    
    if (m_impl->statusCallback) {
        m_impl->statusCallback(m_impl->status);
    }
    
    // Start read thread
    LOG_INFO("[RTSP] Creating read thread...");
    m_impl->readThread = std::make_unique<std::thread>([this, videoStreamIndex]() {
        readLoop(videoStreamIndex);
    });
    LOG_INFO("[RTSP] Read thread created");
    
    LOG_INFO("[RTSP] Playback started successfully");
    std::cout << "[RTSP] Playback started successfully" << std::endl;
    
    return true;
}

void RTSPPlayerController::readLoop(int videoStreamIndex)
{
    LOG_INFO(std::string("[RTSP] Read loop started for stream index: ") + std::to_string(videoStreamIndex));
    std::cout << "[RTSP] Read loop started for stream index: " << videoStreamIndex << std::endl;
    
    LOG_INFO("[RTSP] Allocating packet...");
    AVPacket* packet = av_packet_alloc();
    int frameCount = 0;
    int noFrameCount = 0;  // 连续无帧计数器
    const int MAX_NO_FRAME_COUNT = 100;  // 连续100次无帧认为断线
    
    LOG_INFO("[RTSP] Entering read loop...");
    while (!m_impl->shouldStop && m_impl->formatCtx) {
        int ret = av_read_frame(m_impl->formatCtx, packet);
        
        if (frameCount % 30 == 0) {
            LOG_INFO(std::string("[RTSP] Read frame ") + std::to_string(frameCount) + ", ret=" + std::to_string(ret));
        }
        frameCount++;
        
        if (ret < 0) {
            // Read error = lost packet at demux level
            m_impl->lostPackets.fetch_add(1, std::memory_order_relaxed);
            char errBuf[128];
            av_strerror(ret, errBuf, sizeof(errBuf));
            LOG_ERROR(std::string("[RTSP] Read frame failed: ") + errBuf + " (ret=" + std::to_string(ret) + ")");
            std::cout << "[RTSP] Read frame failed: " << errBuf << " (ret=" << ret << ")" << std::endl;
            
            // 检测断线并在控制台明确打印
            if (ret == AVERROR_EOF || avio_feof(m_impl->formatCtx->pb)) {
                m_impl->status = "Connection lost (EOF)";
                std::cout << "[RTSP] ERROR: Connection lost (EOF) for " << m_impl->currentUrl << std::endl;
            } else {
                m_impl->status = "Read error: " + std::string(errBuf);
                std::cout << "[RTSP] ERROR: Read error: " << errBuf << " for " << m_impl->currentUrl << std::endl;
            }

            if (m_impl->statusCallback) {
                m_impl->statusCallback(m_impl->status);
            }

            // 触发断开回调
            DisconnectionCallback cb;
            {
                std::lock_guard<std::mutex> lock(m_impl->mutex);
                cb = m_impl->disconnectionCallback;
            }
            if (cb) {
                std::cout << "[RTSP] Triggering disconnection callback..." << std::endl;
                cb();
            }
            break; 
        }
        
        if (frameCount % 30 == 0) {
            std::cout << "[RTSP] Read " << frameCount << " frames..." << std::endl;
        }
        
        if (packet->stream_index == videoStreamIndex) {
            m_impl->demuxedPackets.fetch_add(1, std::memory_order_relaxed);
            m_impl->totalBytes.fetch_add(packet->size, std::memory_order_relaxed);
            try {
                // Decode frame
                ret = avcodec_send_packet(m_impl->codecCtx, packet);
                if (ret < 0) {
                    std::cout << "[RTSP] avcodec_send_packet failed: " << ret << std::endl;
                    m_impl->corruptPackets.fetch_add(1, std::memory_order_relaxed);
                    av_packet_unref(packet);
                    continue;
                }
                
                AVFrame* frame = av_frame_alloc();
                int decodedFrameCount = 0;
                while (ret >= 0) {
                    ret = avcodec_receive_frame(m_impl->codecCtx, frame);
                    if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
                        break;
                    } else if (ret < 0) {
                        std::cout << "[RTSP] avcodec_receive_frame failed: " << ret << std::endl;
                        av_frame_free(&frame);
                        break;
                    }
                    
                    decodedFrameCount++;
                    m_impl->decodedFrames.fetch_add(1, std::memory_order_relaxed);
                    if (decodedFrameCount % 30 == 0) {
                        std::cout << "[RTSP] Decoded " << decodedFrameCount << " frames..." << std::endl;
                    }
                    
                    // Convert to RGB
                    // Check if resolution changed
                    if (m_impl->swsCtx && (m_impl->codecCtx->width != frame->width || m_impl->codecCtx->height != frame->height)) {
                        sws_freeContext(m_impl->swsCtx);
                        m_impl->swsCtx = nullptr;
                    }

                    if (!m_impl->swsCtx) {
                        m_impl->swsCtx = sws_getContext(
                            frame->width, frame->height, (AVPixelFormat)frame->format,
                            frame->width, frame->height, AV_PIX_FMT_RGB24,
                            SWS_BILINEAR, nullptr, nullptr, nullptr
                        );
                    }
                    
                    if (m_impl->swsCtx) {
                        AVFrame* rgbFrame = av_frame_alloc();
                        rgbFrame->width = frame->width;
                        rgbFrame->height = frame->height;
                        rgbFrame->format = AV_PIX_FMT_RGB24;
                        av_frame_get_buffer(rgbFrame, 0);
                        
                        sws_scale(m_impl->swsCtx, frame->data, frame->linesize, 0, frame->height,
                                  rgbFrame->data, rgbFrame->linesize);
                        
                        // Send RGB frame to UI via callback
                        if (m_impl->videoFrameCallback) {
                            try {
                                // RGB buffer size for rendering
                                int rgbSize = rgbFrame->linesize[0] * rgbFrame->height;
                                // Compressed bitstream size for analysis
                                int bitstreamSize = packet->size;

                                bool isKeyFrame = (frame->flags & AV_FRAME_FLAG_KEY);

                                // [HEVC/H264] Universal NALU Sniffer (Supports Annex-B in bitstream)
                                if (packet->size > 5) {
                                    const uint8_t* p = packet->data;
                                    int pSize = packet->size;
                                    for (int i = 0; i < pSize - 4; ++i) {
                                        if (p[i] == 0 && p[i+1] == 0 && p[i+2] == 0 && p[i+3] == 1) {
                                            if (m_impl->codecCtx->codec_id == AV_CODEC_ID_H264) {
                                                uint8_t type = p[i+4] & 0x1F;
                                                if (type == 7 || type == 8) { // SPS=7, PPS=8
                                                    // Extract NALU for deep parsing
                                                    int start = i + 4;
                                                    int end = pSize;
                                                    for (int j = start; j < pSize - 3; ++j) {
                                                        if (p[j] == 0 && p[j+1] == 0 && (p[j+2] == 1 || (p[j+2] == 0 && p[j+3] == 1))) {
                                                            end = j; break;
                                                        }
                                                    }
                                                    QByteArray naluData((const char*)(p + start), end - start);
                                                    
                                                    if (type == 7) {
                                                        MediaStreamInfo spsInfo = NALUParser::parseSPS(naluData);
                                                        if (spsInfo.width > 0 && m_impl->metadataCallback) {
                                                            StreamMetadata meta;
                                                            meta.width = spsInfo.width;
                                                            meta.height = spsInfo.height;
                                                            meta.codec = spsInfo.codec;
                                                            meta.profile = spsInfo.profile;
                                                            meta.level = static_cast<int>(spsInfo.level.toDouble() * 10);
                                                            meta.extra = spsInfo.extra;
                                                            meta.lastUpdateMs = QDateTime::currentMSecsSinceEpoch();
                                                            m_impl->metadataCallback(m_impl->channelId, meta);
                                                        }
                                                    }

                                                    if (m_impl->videoFrameCallback) {
                                                        m_impl->videoFrameCallback(m_impl->channelId, nullptr, 0, 0, 0, 
                                                            QDateTime::currentMSecsSinceEpoch(), false, false, type, naluData.size());
                                                    }
                                                    i = end - 1;
                                                }
                                            } else if (m_impl->codecCtx->codec_id == AV_CODEC_ID_HEVC || m_impl->codecCtx->codec_id == AV_CODEC_ID_H265) {
                                                uint8_t type = (p[i+4] >> 1) & 0x3F;
                                                if (type == 32 || type == 33 || type == 34) { // VPS=32, SPS=33, PPS=34
                                                    // Similar deep parse can be added for HEVC
                                                    if (m_impl->videoFrameCallback) {
                                                        m_impl->videoFrameCallback(m_impl->channelId, nullptr, 0, 0, 0, 
                                                            QDateTime::currentMSecsSinceEpoch(), false, false, type, 10);
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                
                                qint64 ptsMs = -1;
                                if (frame->pts != AV_NOPTS_VALUE && videoStreamIndex >= 0) {
                                    AVRational msTimeBase = {1, 1000};
                                    AVRational streamTimeBase = m_impl->formatCtx->streams[videoStreamIndex]->time_base;
                                    ptsMs = av_rescale_q(frame->pts, streamTimeBase, msTimeBase);
                                }
                                
                                m_impl->videoFrameCallback(
                                    m_impl->channelId,
                                    (const char*)rgbFrame->data[0],
                                    rgbSize,
                                    rgbFrame->width,
                                    rgbFrame->height,
                                    ptsMs,
                                    false,
                                    isKeyFrame,
                                    frame->pict_type,
                                    bitstreamSize
                                );
                            } catch (...) {
                                // Ignore callback errors
                            }
                        }
                        
                        av_frame_free(&rgbFrame);
                    }
                    
                    av_frame_unref(frame);
                }
                
                av_frame_free(&frame);
            } catch (...) {
                std::cout << "[RTSP] Exception in decode loop" << std::endl;
            }
        }
        
        av_packet_unref(packet);
    }
    
    LOG_INFO("[RTSP] Read loop ended");
    av_packet_free(&packet);
}

} // namespace nccs
