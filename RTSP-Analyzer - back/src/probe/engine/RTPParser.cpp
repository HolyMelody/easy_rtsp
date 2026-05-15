#include "RTPParser.h"
#include <QDebug>
#include <QtEndian>

namespace nccs {

RTPParser::RTPParser()
    : m_maxPacketSize(1500)    // Default 1500 bytes
    , m_parseTimeoutMs(5000)   // Default 5 seconds
    , m_didTimeout(false)
{
}

void RTPParser::setMaxPacketSize(int maxSize)
{
    if (maxSize > 0) {
        m_maxPacketSize = maxSize;
    }
}

int RTPParser::getMaxPacketSize() const
{
    return m_maxPacketSize;
}

void RTPParser::setParseTimeout(int timeoutMs)
{
    if (timeoutMs > 0) {
        m_parseTimeoutMs = timeoutMs;
    }
}

int RTPParser::getParseTimeout() const
{
    return m_parseTimeoutMs;
}

bool RTPParser::didTimeout() const
{
    return m_didTimeout;
}

bool RTPParser::checkTimeout()
{
    if (m_parseTimer.elapsed() > m_parseTimeoutMs) {
        m_didTimeout = true;
        qWarning() << "RTP parse timeout after" << m_parseTimer.elapsed() << "ms";
        return true;
    }
    return false;
}

bool RTPParser::isValidRTPHeader(const QByteArray& data)
{
    // RTP header minimum size is 12 bytes
    if (data.size() < 12) {
        return false;
    }
    
    // First byte: version (2 bits), padding (1 bit), extension (1 bit), CSRC count (4 bits)
    uint8_t firstByte = static_cast<uint8_t>(data[0]);
    uint8_t version = (firstByte >> 6) & 0x03;
    
    // RTP version must be 2
    if (version != 2) {
        return false;
    }
    
    return true;
}

RTPPacket RTPParser::parse(const QByteArray& data)
{
    RTPPacket packet;
    packet.isValid = false;
    m_didTimeout = false;
    m_parseTimer.start();
    
    // Check packet size limit
    if (data.size() > m_maxPacketSize) {
        qWarning() << "RTP packet too large:" << data.size() << "bytes (max:" << m_maxPacketSize << ")";
        return packet;
    }
    
    if (data.size() < 12) {
        qWarning() << "RTP packet too small:" << data.size() << "bytes (min: 12)";
        return packet;
    }
    
    if (!isValidRTPHeader(data)) {
        qWarning() << "Invalid RTP header";
        return packet;
    }
    
    if (checkTimeout()) {
        return packet;
    }
    
    // Parse RTP header (12 bytes minimum)
    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(data.constData());
    
    // Byte 0: V(2) P(1) X(1) CC(4)
    uint8_t firstByte = ptr[0];
    packet.version = (firstByte >> 6) & 0x03;
    packet.padding = (firstByte >> 5) & 0x01;
    packet.extension = (firstByte >> 4) & 0x01;
    packet.csrcCount = firstByte & 0x0F;
    
    // Byte 1: M(1) PT(7)
    uint8_t secondByte = ptr[1];
    packet.marker = (secondByte >> 7) & 0x01;
    packet.payloadType = secondByte & 0x7F;
    
    // Bytes 2-3: Sequence Number
    packet.sequenceNumber = qFromBigEndian<quint16>(ptr + 2);
    
    // Bytes 4-7: Timestamp
    packet.timestamp = qFromBigEndian<quint32>(ptr + 4);
    
    // Bytes 8-11: SSRC
    packet.ssrc = qFromBigEndian<quint32>(ptr + 8);
    
    // Calculate header size (12 + 4 * CSRC count)
    int headerSize = 12 + (packet.csrcCount * 4);
    
    if (data.size() < headerSize) {
        qWarning() << "RTP packet too small for CSRC count";
        return packet;
    }
    
    // Extract payload (after header)
    if (data.size() > headerSize) {
        packet.payload = data.mid(headerSize);
    }
    
    packet.isValid = true;
    
    return packet;
}

} // namespace nccs
