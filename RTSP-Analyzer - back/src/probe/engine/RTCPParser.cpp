#include "RTCPParser.h"
#include <QDebug>
#include <QtEndian>

namespace nccs {

RTCPParser::RTCPParser()
{
}

bool RTCPParser::isValidRTCP(const QByteArray& data)
{
    // RTCP packet minimum size is 8 bytes (4-byte header + 4-byte SSRC for SR/RR)
    if (data.size() < 8) {
        return false;
    }
    
    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(data.constData());
    
    // First byte: V(2) P(1) RC(5)
    uint8_t firstByte = ptr[0];
    uint8_t version = (firstByte >> 6) & 0x03;
    
    // RTCP version must be 2
    if (version != 2) {
        return false;
    }
    
    // Packet type must be in valid range (200-207)
    uint8_t packetType = ptr[1];
    if (packetType < 200 || packetType > 207) {
        return false;
    }
    
    return true;
}

RTCPPacket RTCPParser::parse(const QByteArray& data)
{
    RTCPPacket packet;
    packet.isValid = false;
    
    if (!isValidRTCP(data)) {
        qWarning() << "Invalid RTCP packet";
        return packet;
    }
    
    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(data.constData());
    
    // First byte: V(2) P(1) RC(5)
    uint8_t firstByte = ptr[0];
    uint8_t packetType = ptr[1];
    
    // Length in 32-bit words (excluding header)
    uint16_t lengthInWords = qFromBigEndian<uint16_t>(ptr + 2);
    int lengthInBytes = (lengthInWords + 1) * 4;
    
    if (data.size() < lengthInBytes) {
        qWarning() << "RTCP packet truncated";
        return packet;
    }
    
    packet.type = static_cast<RTCPPacketType>(packetType);
    
    switch (packet.type) {
        case RTCPPacketType::SR:
            packet = parseSR(ptr, lengthInBytes);
            break;
        case RTCPPacketType::RR:
            packet = parseRR(ptr, lengthInBytes);
            break;
        case RTCPPacketType::SDES:
            packet = parseSDES(ptr, lengthInBytes);
            break;
        case RTCPPacketType::BYE:
            packet = parseBYE(ptr, lengthInBytes);
            break;
        default:
            qWarning() << "Unsupported RTCP packet type:" << packetType;
            packet.isValid = false;
            break;
    }
    
    return packet;
}

QVector<RTCPPacket> RTCPParser::parseCompound(const QByteArray& data)
{
    QVector<RTCPPacket> packets;
    
    int offset = 0;
    while (offset < data.size()) {
        // Check if we have at least 4 bytes for the header
        if (offset + 4 > data.size()) {
            break;
        }
        
        const uint8_t* ptr = reinterpret_cast<const uint8_t*>(data.constData()) + offset;
        
        // Get length in 32-bit words
        uint16_t lengthInWords = qFromBigEndian<uint16_t>(ptr + 2);
        int lengthInBytes = (lengthInWords + 1) * 4;
        
        // Check if we have the full packet
        if (offset + lengthInBytes > data.size()) {
            break;
        }
        
        // Extract single RTCP packet
        QByteArray singlePacket = data.mid(offset, lengthInBytes);
        RTCPPacket packet = parse(singlePacket);
        
        if (packet.isValid) {
            packets.append(packet);
        }
        
        offset += lengthInBytes;
    }
    
    return packets;
}

double RTCPParser::calculateRTT(uint64_t currentTimeNTP, uint32_t lsr, uint32_t dlsr)
{
    // RTT = (A - LSR) - (DLSR / 65536)
    // A: current time in NTP format (seconds since 1900)
    // LSR: last SR timestamp (middle 32 bits of NTP timestamp)
    // DLSR: delay since last SR (in 1/65536 seconds)
    
    if (lsr == 0 || dlsr == 0) {
        return 0.0;  // Not enough information
    }
    
    // Convert current NTP to seconds
    double currentTime = ntpToSeconds(currentTimeNTP);
    
    // Convert LSR to seconds (LSR is the middle 32 bits of NTP)
    double lsrSeconds = lsr / 65536.0;
    
    // Convert DLSR to seconds
    double dlsrSeconds = dlsr / 65536.0;
    
    // Calculate RTT in seconds
    double rtt = (currentTime - lsrSeconds) - dlsrSeconds;
    
    // Convert to milliseconds
    return rtt * 1000.0;
}

double RTCPParser::fractionLostToPercentage(uint8_t fractionLost)
{
    return (fractionLost / 255.0) * 100.0;
}

RTCPPacket RTCPParser::parseSR(const uint8_t* data, int size)
{
    RTCPPacket packet;
    packet.type = RTCPPacketType::SR;
    packet.isValid = false;
    
    // SR minimum size: 8 (header) + 24 (sender info) = 28 bytes
    if (size < 28) {
        qWarning() << "SR packet too small";
        return packet;
    }
    
    // First byte: V(2) P(1) RC(5)
    uint8_t rc = data[0] & 0x1F;  // Report count
    
    // Parse sender info (bytes 4-27)
    packet.sr.ssrc = qFromBigEndian<uint32_t>(data + 4);
    
    // NTP timestamp (bytes 8-15)
    uint32_t ntpSeconds = qFromBigEndian<uint32_t>(data + 8);
    uint32_t ntpFraction = qFromBigEndian<uint32_t>(data + 12);
    packet.sr.ntpTimestamp = (static_cast<uint64_t>(ntpSeconds) << 32) | ntpFraction;
    
    // RTP timestamp (bytes 16-19)
    packet.sr.rtpTimestamp = qFromBigEndian<uint32_t>(data + 16);
    
    // Packet count (bytes 20-23)
    packet.sr.packetCount = qFromBigEndian<uint32_t>(data + 20);
    
    // Octet count (bytes 24-27)
    packet.sr.octetCount = qFromBigEndian<uint32_t>(data + 24);
    
    // Parse report blocks (if any)
    int offset = 28;  // Start of first report block
    for (uint8_t i = 0; i < rc; i++) {
        if (offset + 24 > size) {
            break;
        }
        
        uint32_t ssrc, cumulativeLost, jitter, lsr, dlsr;
        uint8_t fractionLost;
        uint16_t extendedSeqNum;
        
        parseReportBlock(data + offset, ssrc, fractionLost, cumulativeLost,
                        extendedSeqNum, jitter, lsr, dlsr);
        
        packet.sr.ssrcList.append(ssrc);
        packet.sr.fractionLost.append(fractionLost);
        packet.sr.cumulativeLost.append(cumulativeLost);
        packet.sr.extendedSeqNum.append(extendedSeqNum);
        packet.sr.jitter.append(jitter);
        packet.sr.lsr.append(lsr);
        packet.sr.dlsr.append(dlsr);
        
        offset += 24;
    }
    
    packet.isValid = true;
    return packet;
}

RTCPPacket RTCPParser::parseRR(const uint8_t* data, int size)
{
    RTCPPacket packet;
    packet.type = RTCPPacketType::RR;
    packet.isValid = false;
    
    // RR minimum size: 8 (header) + 4 (SSRC) = 12 bytes
    if (size < 12) {
        qWarning() << "RR packet too small";
        return packet;
    }
    
    // First byte: V(2) P(1) RC(5)
    uint8_t rc = data[0] & 0x1F;  // Report count
    
    // Parse SSRC (bytes 4-7)
    packet.rr.ssrc = qFromBigEndian<uint32_t>(data + 4);
    
    // Parse report blocks (if any)
    int offset = 8;  // Start of first report block
    for (uint8_t i = 0; i < rc; i++) {
        if (offset + 24 > size) {
            break;
        }
        
        uint32_t ssrc, cumulativeLost, jitter, lsr, dlsr;
        uint8_t fractionLost;
        uint16_t extendedSeqNum;
        
        parseReportBlock(data + offset, ssrc, fractionLost, cumulativeLost,
                        extendedSeqNum, jitter, lsr, dlsr);
        
        packet.rr.ssrcList.append(ssrc);
        packet.rr.fractionLost.append(fractionLost);
        packet.rr.cumulativeLost.append(cumulativeLost);
        packet.rr.extendedSeqNum.append(extendedSeqNum);
        packet.rr.jitter.append(jitter);
        packet.rr.lsr.append(lsr);
        packet.rr.dlsr.append(dlsr);
        
        offset += 24;
    }
    
    packet.isValid = true;
    return packet;
}

RTCPPacket RTCPParser::parseSDES(const uint8_t* data, int size)
{
    RTCPPacket packet;
    packet.type = RTCPPacketType::SDES;
    packet.isValid = false;
    
    // SDES minimum size: 8 (header) + 4 (SSRC) = 12 bytes
    if (size < 12) {
        qWarning() << "SDES packet too small";
        return packet;
    }
    
    // First byte: V(2) P(1) SC(5)
    uint8_t sc = data[0] & 0x1F;  // Source count
    
    // Parse SSRC (bytes 4-7)
    packet.sdes.ssrc = qFromBigEndian<uint32_t>(data + 4);
    
    // Parse SDES items
    int offset = 8;
    for (uint8_t i = 0; i < sc; i++) {
        while (offset < size) {
            if (offset + 1 > size) {
                break;
            }
            
            uint8_t type = data[offset];
            
            // End of list
            if (type == 0) {
                offset++;
                break;
            }
            
            // Skip padding
            if (type > 8) {
                offset++;
                continue;
            }
            
            if (offset + 2 > size) {
                break;
            }
            
            uint8_t length = data[offset + 1];
            
            if (offset + 2 + length > size) {
                break;
            }
            
            SDESItem item;
            item.type = type;
            item.data = QByteArray(reinterpret_cast<const char*>(data + offset + 2), length);
            
            packet.sdes.items.append(item);
            
            offset += 2 + length;
            
            // Align to 32-bit boundary
            while ((offset % 4) != 0 && offset < size) {
                offset++;
            }
        }
    }
    
    packet.isValid = true;
    return packet;
}

RTCPPacket RTCPParser::parseBYE(const uint8_t* data, int size)
{
    RTCPPacket packet;
    packet.type = RTCPPacketType::BYE;
    packet.isValid = false;
    
    // BYE minimum size: 8 (header) + 4 (SSRC) = 12 bytes
    if (size < 8) {
        qWarning() << "BYE packet too small";
        return packet;
    }
    
    // First byte: V(2) P(1) SC(5)
    uint8_t sc = data[0] & 0x1F;  // Source count
    
    // Parse SSRC list
    int offset = 4;
    for (uint8_t i = 0; i < sc; i++) {
        if (offset + 4 > size) {
            break;
        }
        
        uint32_t ssrc = qFromBigEndian<uint32_t>(data + offset);
        packet.bye.ssrcList.append(ssrc);
        
        offset += 4;
    }
    
    // Parse reason (if present)
    if (offset < size) {
        // Check for length byte
        if (offset + 1 <= size) {
            uint8_t length = data[offset];
            if (offset + 1 + length <= size) {
                packet.bye.reason = QByteArray(reinterpret_cast<const char*>(data + offset + 1), length);
            }
        }
    }
    
    packet.isValid = true;
    return packet;
}

void RTCPParser::parseReportBlock(const uint8_t* data, uint32_t& ssrc, uint8_t& fractionLost,
                                 uint32_t& cumulativeLost, uint16_t& extendedSeqNum,
                                 uint32_t& jitter, uint32_t& lsr, uint32_t& dlsr)
{
    // SSRC (bytes 0-3)
    ssrc = qFromBigEndian<uint32_t>(data);
    
    // Fraction lost (byte 4)
    fractionLost = data[4];
    
    // Cumulative lost (bytes 5-8, 24-bit)
    cumulativeLost = (static_cast<uint32_t>(data[5]) << 16) |
                     (static_cast<uint32_t>(data[6]) << 8) |
                     static_cast<uint32_t>(data[7]);
    
    // Extended sequence number (bytes 8-9)
    extendedSeqNum = qFromBigEndian<uint16_t>(data + 8);
    
    // Jitter (bytes 10-13)
    jitter = qFromBigEndian<uint32_t>(data + 10);
    
    // Last SR timestamp (bytes 14-17)
    lsr = qFromBigEndian<uint32_t>(data + 14);
    
    // Delay since last SR (bytes 18-21)
    dlsr = qFromBigEndian<uint32_t>(data + 18);
}

double RTCPParser::ntpToSeconds(uint64_t ntpTimestamp)
{
    // NTP timestamp: 64-bit fixed-point number
    // High 32 bits: seconds since 1900-01-01
    // Low 32 bits: fraction of second (2^-32)
    
    uint32_t seconds = static_cast<uint32_t>(ntpTimestamp >> 32);
    uint32_t fraction = static_cast<uint32_t>(ntpTimestamp & 0xFFFFFFFF);
    
    return static_cast<double>(seconds) + (fraction / 4294967296.0);
}

} // namespace nccs
