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

// 娴佸厓鏁版嵁鍥炶皟 (Phase 1)
using MetadataCallback = std::function<void(int channelId, const StreamMetadata& metadata)>;

// SDP淇℃伅鍥炶皟
using SdpInfoCallback = std::function<void(int channelId, const SDPInfo& sdpInfo)>;

// 鐘舵€佸洖璋?
using StatusCallback = std::function<void(const std::string& status)>;

// 閿欒鍥炶皟
using ErrorCallback = std::function<void(const std::string& error)>;

// 鏂嚎鍥炶皟
using DisconnectionCallback = std::function<void()>;

class RTSPPlayerController : public QObject
{
    Q_OBJECT

public:
    RTSPPlayerController();
    ~RTSPPlayerController();
    
    // 鍒濆鍖?娓呯悊
    bool initialize();
    void cleanup();
    
    // 鎾斁鎺у埗
    bool play(const std::string& url, int channelId = 0);
    bool stop(int channelId = 0);
    bool stopAll();
    
    // 鍥炶皟璁剧疆
    void setVideoFrameCallback(VideoFrameCallback callback);
    void setMetadataCallback(MetadataCallback callback);
    void setSdpInfoCallback(SdpInfoCallback callback);
    void setStatusCallback(StatusCallback callback);
    void setErrorCallback(ErrorCallback callback);
    void setDisconnectionCallback(DisconnectionCallback callback);
    
    // 鐘舵€佹煡璇?
    bool isPlaying(int channelId = 0) const;
    std::string getStatus() const;
    
    // 娓叉煋鏍煎紡
    void setRenderFormat(const std::string& format);
    std::string getRenderFormat() const;

    void setRenderWindowHandle(void* hwnd);

    // 鎾斁閰嶇疆閫夐」
    void setUseTcp(bool useTcp);
    bool getUseTcp() const;
    
    void setEnableOsd(bool enable);
    bool getEnableOsd() const;
    
    void setEnableHardwareDecode(bool enable);
    bool getEnableHardwareDecode() const;
    
    void setMaintainAspectRatio(bool maintain);
    bool getMaintainAspectRatio() const;
    
    // Stream statistics from FFmpeg (for QoS analysis)
    struct StreamStats {
        int64_t packetsReceived = 0;   // Total RTP packets received
        int64_t packetsLost = 0;       // RTP packets lost (from RTCP)
        int64_t packetsDisordered = 0; // Out-of-order packets
        int64_t corruptPackets = 0;    // Corrupt packets (Fix for stats misplacement)
        int64_t bytesReceived = 0;     // Total bytes received
        double rttMs = 0.0;            // Round-trip time
        int frameCount = 0;            // Frames decoded
    };
    StreamStats getStreamStats() const;

signals:
    void frameReady(int channelId, const QByteArray& frameData, int width, int height, qint64 pts = -1, bool isAudio = false, bool isKeyFrame = false, int pictType = 0, int bitstreamSize = 0);
    void metadataReady(int channelId, const nccs::StreamMetadata& metadata);
    void sdpInfoReady(int channelId, const nccs::SDPInfo& sdpInfo);
    // Note: sdpInfoReady signal is kept for compatibility but the callback mechanism is preferred for cross-thread delivery

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    
    // 绉佹湁鏂规硶
    bool playSelfResearch();
    void readLoop(int videoStreamIndex);
};

} // namespace nccs
