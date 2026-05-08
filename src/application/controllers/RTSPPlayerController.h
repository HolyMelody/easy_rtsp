#pragma once

#include <QObject>
#include <QByteArray>
#include <string>
#include <memory>
#include <functional>
#include "analysis/RTSPDataModels.h"

namespace nccs {

enum class PlaybackMode {
    SelfResearch    // 自研播放（MyFFDecoder + D3D）
};

// 视频帧回调 (pictType 对应 AVFormatContext.h 中的 AVPictureType)
using VideoFrameCallback = std::function<void(int channelId, const char* data, int rgbSize, int width, int height, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize)>;

// 流元数据回调 (Phase 1)
using MetadataCallback = std::function<void(int channelId, const StreamMetadata& metadata)>;

// SDP信息回调
using SdpInfoCallback = std::function<void(int channelId, const SDPInfo& sdpInfo)>;

// 状态回调
using StatusCallback = std::function<void(const std::string& status)>;

// 错误回调
using ErrorCallback = std::function<void(const std::string& error)>;

// 断线回调
using DisconnectionCallback = std::function<void()>;

class RTSPPlayerController : public QObject
{
    Q_OBJECT

public:
    RTSPPlayerController();
    ~RTSPPlayerController();
    
    // 初始化/清理
    bool initialize();
    void cleanup();
    
    // 播放控制
    bool play(const std::string& url, int channelId = 0);
    bool stop(int channelId = 0);
    bool stopAll();
    
    // 回调设置
    void setVideoFrameCallback(VideoFrameCallback callback);
    void setMetadataCallback(MetadataCallback callback);
    void setSdpInfoCallback(SdpInfoCallback callback);
    void setStatusCallback(StatusCallback callback);
    void setErrorCallback(ErrorCallback callback);
    void setDisconnectionCallback(DisconnectionCallback callback);
    
    // 状态查询
    bool isPlaying(int channelId = 0) const;
    std::string getStatus() const;
    
    // 渲染格式
    void setRenderFormat(const std::string& format);
    std::string getRenderFormat() const;

    void setRenderWindowHandle(void* hwnd);

    // 播放配置选项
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
    
    // 私有方法
    bool playSelfResearch();
    void readLoop(int videoStreamIndex);
};

} // namespace nccs
