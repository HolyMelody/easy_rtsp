#ifndef PROBE_HUB_PROTOCOL_H
#define PROBE_HUB_PROTOCOL_H

#include <cstdint>
#include <QByteArray>
#include <QDataStream>
#include <QString>
#include <QMap>

namespace protocol {

// Magic Number for frame validation (Optional, used for raw sync)
const uint32_t MAGIC_NUM = 0x52545350; // "RTSP" in HEX

// Message Types - Unified with Hub's ProbeMessageType
enum class MessageType : uint32_t {
    HEARTBEAT = 0,
    START_CAPTURE = 1,
    STOP_CAPTURE = 2,
    GET_DETAIL = 3,
    RESET_CAPTURE = 4, // 
    SUBSCRIBE_DIAGNOSIS = 10,
    
    // Response
    HEARTBEAT_ACK = 999, // Match Hub's 999
    PROBE_SUMMARY = 100,
    PACKET_INDEX = 101,
    PACKET_DETAIL = 102,
    MEDIA_INFO = 110
};

// Structures for binary layout (used by sendFrame/onReadyRead)
#pragma pack(push, 1)
struct FrameHeader {
    uint32_t magic;      // MAGIC_NUM
    uint32_t length;     // Total frame length (including header)
    uint32_t type;       // MessageType
};

struct ProbeSummary {
    double pps;
    double bps;
    double jitter;
    double loss_rate;
    uint32_t rtt_ms;
    
    // Phase 4: Virtual Buffer metrics
    double buffer_watermark;    // 0.0 - 1.0
    uint32_t buffer_overflows;
    uint32_t buffer_underflows;
};

struct PacketIndex {
    uint64_t frame_id;
    double timestamp;
    char protocol[64];
    char info[256];
    uint8_t status;    // 0: Normal, 1: Loss, 2: Disorder, 3: Duplicate
    uint16_t rtp_seq;  // Real RTP Sequence Number
};

struct MediaInfo {
    int width;
    int height;
    int profile;
    int level;
    int ref_frames;
    char codec_name[32];
};
#pragma pack(pop)

} // namespace protocol

#endif // PROBE_HUB_PROTOCOL_H
