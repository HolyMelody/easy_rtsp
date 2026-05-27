#pragma once

#include <QObject>
#include <QByteArray>
#include <string>
#include <memory>
#include <functional>
#include "analysis/RTSPDataModels.h"

namespace nccs {

enum class PlaybackMode {
    SelfResearch    // 鑷爺鎾斁锛圡yFFDecoder + D3D锛?
};

// 瑙嗛甯у洖璋?(pictType 瀵瑰簲 AVFormatContext.h 涓殑 AVPictureType)
using VideoFrameCallback = std::function<void(int channelId, const char* data, int rgbSize, int width, int height, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize)>;
using AudioFrameStatsCallback = std::function<void(int channelId, qint64 pts, int bitstreamSize, int pcmSize, int sampleRate, int channels)>;

// 娴佸厓鏁版嵁鍥炶皟 (Phase 1)
using MetadataCallback = std::function<void(int channelId, const StreamMetadata& metadata)>;

// SDP淇℃伅鍥炶皟
using SdpInfoCallback = std::function<void(int channelId, const SDPInfo& sdpInfo)>;

// 鐘舵€佸洖璋?
using StatusCallback = std::function<void(const std::string& status)>;

// 
using ErrorCallback = std::function<void(const std::string& error)>;

// 
using DisconnectionCallback = std::function<void()>;

class RTSPPlayerController : public QObject
{
    Q_OBJECT

public:
    // --- Lifecycle ---
    RTSPPlayerController();
    ~RTSPPlayerController() override;
    
    bool initialize();
    void cleanup();
    
    // --- Playback Control ---
    bool play(const std::string& url, int channelId = 0);
    bool stop(int channelId = 0);
    bool stopAll();
    
    // --- Getters & Status ---
    bool isPlaying(int channelId = 0) const;
    std::string getStatus() const;
    std::string getRenderFormat() const;
    bool getUseTcp() const;
    bool getEnableOsd() const;
    bool getEnableHardwareDecode() const;
    bool getMaintainAspectRatio() const;

    struct StreamStats {
        int64_t packetsReceived = 0;   // Total RTP packets received
        int64_t packetsLost = 0;       // RTP packets lost (from RTCP)
        int64_t packetsDisordered = 0; // Out-of-order packets
        int64_t corruptPackets = 0;    // Corrupt packets
        int64_t bytesReceived = 0;     // Total bytes received
        double rttMs = 0.0;            // Round-trip time
        int frameCount = 0;            // Frames decoded
        int64_t audioSinkWrites = 0;   // PCM chunks written to audio sink
        int64_t audioPartialWrites = 0; // PCM chunks partially written
        int64_t audioDroppedBytes = 0; // PCM bytes dropped due to backlog/backpressure
        int64_t audioBackpressureEvents = 0; // Times sink had no free bytes or backlog overflowed
    };
    StreamStats getStreamStats() const;

    // --- Setters & Configuration ---
    void setVideoFrameCallback(VideoFrameCallback callback);
    void setAudioFrameStatsCallback(AudioFrameStatsCallback callback);
    void setMetadataCallback(MetadataCallback callback);
    void setSdpInfoCallback(SdpInfoCallback callback);
    void setStatusCallback(StatusCallback callback);
    void setErrorCallback(ErrorCallback callback);
    void setDisconnectionCallback(DisconnectionCallback callback);
    
    void setRenderFormat(const std::string& format);
    void setRenderWindowHandle(void* hwnd);
    void setUseTcp(bool useTcp);
    void setEnableOsd(bool enable);
    void setEnableHardwareDecode(bool enable);
    void setMaintainAspectRatio(bool maintain);

signals:
    // --- Data Signals ---
    void frameReady(int channelId, const QByteArray& frameData, int width, int height, qint64 pts = -1, bool isAudio = false, bool isKeyFrame = false, int pictType = 0, int bitstreamSize = 0);
    void metadataReady(int channelId, const nccs::StreamMetadata& metadata);
    void sdpInfoReady(int channelId, const nccs::SDPInfo& sdpInfo);
    void audioPcmReady(int channelId, const QByteArray& pcmData, int sampleRate, int channels);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    
    // --- Internal Methods ---
    bool playSelfResearch();
    void readLoop(int videoStreamIndex, int audioStreamIndex);
    void drainAudioOutput();
};

} // namespace nccs
