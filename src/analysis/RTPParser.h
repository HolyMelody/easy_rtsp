#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <cstdint>

namespace nccs {

struct RTPPacket {
    uint8_t version;
    bool padding;
    bool extension;
    uint8_t csrcCount;
    bool marker;
    uint8_t payloadType;
    uint16_t sequenceNumber;
    uint32_t timestamp;
    uint32_t ssrc;
    QByteArray payload;
    bool isValid;
};

class RTPParser
{
public:
    RTPParser();
    ~RTPParser() = default;
    
    // Set maximum packet size (default 1500 bytes)
    void setMaxPacketSize(int maxSize);
    int getMaxPacketSize() const;
    
    // Set parse timeout in milliseconds (default 5000ms)
    void setParseTimeout(int timeoutMs);
    int getParseTimeout() const;
    
    // Parse RTP packet from raw bytes
    RTPPacket parse(const QByteArray& data);
    
    // Check if last parse timed out
    bool didTimeout() const;
    
    // Validate RTP packet header
    static bool isValidRTPHeader(const QByteArray& data);

private:
    bool checkTimeout();
    
    int m_maxPacketSize;    // Default 1500 bytes
    int m_parseTimeoutMs;  // Default 5000ms
    bool m_didTimeout;
    QElapsedTimer m_parseTimer;
};

} // namespace nccs
