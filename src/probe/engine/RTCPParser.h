#pragma once

#include <QByteArray>
#include <QVector>
#include <cstdint>

namespace nccs {

// RTCP Packet Types (RFC 3550 Section 6.4.1)
enum class RTCPPacketType : uint8_t {
    SR = 200,      // Sender Report
    RR = 201,      // Receiver Report
    SDES = 202,    // Source Description
    BYE = 203,     // Goodbye
    APP = 204,     // Application-defined
    RTPFB = 205,   // Generic RTP Feedback
    PSFB = 206     // Payload-specific Feedback
};

// RTCP Sender Report (SR) - RFC 3550 Section 6.4.1
struct RTCPSenderReport {
    uint32_t ssrc;                 // Synchronization source identifier
    uint64_t ntpTimestamp;         // NTP timestamp (seconds + fraction)
    uint32_t rtpTimestamp;         // RTP timestamp
    uint32_t packetCount;          // Sender's packet count
    uint32_t octetCount;           // Sender's octet count
    
    // Report blocks (0 to 31)
    QVector<uint32_t> ssrcList;     // SSRC of source
    QVector<uint8_t> fractionLost; // Fraction lost (0-255)
    QVector<uint32_t> cumulativeLost; // Cumulative packets lost
    QVector<uint16_t> extendedSeqNum; // Extended highest sequence number
    QVector<uint32_t> jitter;      // Interarrival jitter
    QVector<uint32_t> lsr;         // Last SR timestamp
    QVector<uint32_t> dlsr;        // Delay since last SR
};

// RTCP Receiver Report (RR) - RFC 3550 Section 6.4.1
struct RTCPReceiverReport {
    uint32_t ssrc;                 // Synchronization source identifier
    
    // Report blocks (0 to 31)
    QVector<uint32_t> ssrcList;     // SSRC of source
    QVector<uint8_t> fractionLost; // Fraction lost (0-255)
    QVector<uint32_t> cumulativeLost; // Cumulative packets lost
    QVector<uint16_t> extendedSeqNum; // Extended highest sequence number
    QVector<uint32_t> jitter;      // Interarrival jitter
    QVector<uint32_t> lsr;         // Last SR timestamp
    QVector<uint32_t> dlsr;        // Delay since last SR
};

// RTCP SDES (Source Description) - RFC 3550 Section 6.5
struct SDESItem {
    uint8_t type;      // SDES type (CNAME, NAME, EMAIL, etc.)
    QByteArray data;   // SDES data
};

struct RTCPSDES {
    uint32_t ssrc;                 // Synchronization source identifier
    QVector<SDESItem> items;       // SDES items
};

// RTCP BYE (Goodbye) - RFC 3550 Section 6.6
struct RTCPBye {
    QVector<uint32_t> ssrcList;     // SSRC of sources leaving
    QByteArray reason;               // Reason for leaving (optional)
};

// Parsed RTCP Packet
struct RTCPPacket {
    RTCPPacketType type;
    bool isValid;
    
    // Union of possible packet types
    RTCPSenderReport sr;
    RTCPReceiverReport rr;
    RTCPSDES sdes;
    RTCPBye bye;
};

class RTCPParser
{
public:
    RTCPParser();
    ~RTCPParser() = default;
    
    // Parse RTCP packet from raw bytes
    RTCPPacket parse(const QByteArray& data);
    
    // Parse compound RTCP packet (multiple RTCP packets)
    QVector<RTCPPacket> parseCompound(const QByteArray& data);
    
    // Check if data is valid RTCP
    static bool isValidRTCP(const QByteArray& data);
    
    // Calculate RTT from RTCP RR
    // RTT = (A - LSR) - (DLSR / 65536)
    // A: current time in NTP format
    // LSR: last SR timestamp from RR
    // DLSR: delay since last SR from RR
    static double calculateRTT(uint64_t currentTimeNTP, uint32_t lsr, uint32_t dlsr);
    
    // Convert fraction lost to percentage (0-255 -> 0-100%)
    static double fractionLostToPercentage(uint8_t fractionLost);

private:
    // Parse SR packet
    RTCPPacket parseSR(const uint8_t* data, int size);
    
    // Parse RR packet
    RTCPPacket parseRR(const uint8_t* data, int size);
    
    // Parse SDES packet
    RTCPPacket parseSDES(const uint8_t* data, int size);
    
    // Parse BYE packet
    RTCPPacket parseBYE(const uint8_t* data, int size);
    
    // Parse report block (common to SR and RR)
    void parseReportBlock(const uint8_t* data, uint32_t& ssrc, uint8_t& fractionLost,
                         uint32_t& cumulativeLost, uint16_t& extendedSeqNum,
                         uint32_t& jitter, uint32_t& lsr, uint32_t& dlsr);
    
    // Convert NTP timestamp to seconds
    static double ntpToSeconds(uint64_t ntpTimestamp);
};

} // namespace nccs
