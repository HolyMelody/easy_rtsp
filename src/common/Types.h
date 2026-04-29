#pragma once

#include <string>
#include <vector>
#include <QString>
#include <QMap>

namespace nccs {

// NALU Type (H.264/H.265)
enum class NALUType {
    Unknown,
    SPS,
    PPS,
    VPS,
    IDR,    // H.264: 5, H.265: 16-21
    Slice,  // General slice
    P_Slice,
    B_Slice,
    SEI,
    Other
};

struct NALUInfo {
    NALUType type = NALUType::Unknown;
    QString typeName;
    int size = 0;
    qint64 timestampMs = 0;
    bool isKeyFrame = false;
    // === V4.0 新增 ===
    uint64_t frameId = 0;              // 关联 Probe Frame ID (0 = 未关联)
    QByteArray payloadSample;           // IDR/SPS/PPS 帧的前 256 字节原始载荷
};

struct NetworkInterface {
    std::string name;
    std::string ipAddress;
};

// Probe Message Types (Deep Diagnosis Center)
enum class ProbeMessageType : uint32_t {
    HEARTBEAT = 0,
    START_CAPTURE = 1,
    STOP_CAPTURE = 2,
    GET_DETAIL = 3,
    RESET_CAPTURE = 4, // 强制重置指令，解决换流崩溃
    SUBSCRIBE_DIAGNOSIS = 10,
    
    PROBE_SUMMARY = 100,
    PACKET_INDEX = 101,
    PACKET_DETAIL = 102,
    MEDIA_INFO = 110,
    HEARTBEAT_ACK = 999
};

struct MediaStreamInfo {
    QString codec;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    QString profile;
    QString level;
    QMap<QString, QString> extra;
};

using NetworkInterfaceList = std::vector<NetworkInterface>;

} // namespace nccs
