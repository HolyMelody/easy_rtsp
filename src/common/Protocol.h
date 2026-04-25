#ifndef PROBE_HUB_PROTOCOL_H
#define PROBE_HUB_PROTOCOL_H

#include <cstdint>

namespace protocol {

// Magic Number for frame validation
const uint32_t MAGIC_NUM = 0x52545350; // "RTSP" in HEX

// Message Types
enum class MessageType : uint32_t {
    // Hub -> Probe
    HEARTBEAT = 0,
    START_CAPTURE = 1,
    STOP_CAPTURE = 2,
    GET_DETAIL = 3,
    GET_ADAPTERS = 4,

    // Probe -> Hub
    HEARTBEAT_ACK = 10,
    PROBE_SUMMARY = 100,  // Real-time QoS: PPS, BPS, Jitter, etc.
    PACKET_INDEX = 101,   // Lightweight packet summary for virtual list
    PACKET_DETAIL = 102,  // Full JSON content for a specific frame
    ADAPTER_LIST = 103,   // List of available network interfaces
    ANOMALY_EVENT = 104,  // Protocol errors, jitter spikes, etc.
    MEDIA_INFO = 110      // FFmpeg parsed SPS/PPS details
};

#pragma pack(push, 1)
// Frame Header
struct FrameHeader {
    uint32_t magic;      // MAGIC_NUM
    uint32_t length;     // Total frame length (including header)
    uint32_t type;       // MessageType
};

// Example Payload: PROBE_SUMMARY
struct ProbeSummary {
    double pps;
    double bps;
    double jitter;
    double loss_rate;
    uint32_t rtt_ms;
};

// Example Payload: PACKET_INDEX
struct PacketIndex {
    uint64_t frame_id;
    double timestamp;
    char protocol[16];
    char info[128];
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
