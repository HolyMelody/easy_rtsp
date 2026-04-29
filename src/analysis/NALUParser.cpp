#include "NALUParser.h"
#include <QDebug>

namespace nccs {

NALUParser::NALUParser() {}

NALUInfo NALUParser::parseH264(const uint8_t* payload, int size, bool marker, qint64 timestampMs)
{
    if (size < 1) return {};

    uint8_t header = payload[0];
    uint8_t type = header & 0x1F;
    
    NALUInfo info;
    info.timestampMs = timestampMs;
    info.size = size;

    if (type >= 1 && type <= 23) {
        // Single NALU
        switch (type) {
            case 5: info.type = NALUType::IDR; info.isKeyFrame = true; break;
            case 7: info.type = NALUType::SPS; info.isKeyFrame = true; break;
            case 8: info.type = NALUType::PPS; info.isKeyFrame = true; break;
            case 6: info.type = NALUType::SEI; break;
            case 1: info.type = NALUType::Slice; break;
            default: info.type = NALUType::Other; break;
        }
        
        // 保存元数据/关键帧载荷 (单 NALU)
        if (info.isKeyFrame || info.type == NALUType::SEI) {
            info.payload = QByteArray(reinterpret_cast<const char*>(payload), size);
        }
        m_fuState.inProgress = false;
    } 
    else if (type == 24) {
        // STAP-A (Single-Time Aggregation Packet)
        // payload format: [STAP-A header][2 bytes NALU size][NALU bytes]...
        bool hasSps = false;
        bool hasPps = false;
        bool hasIdr = false;
        QByteArray metaData; // 存 SPS/PPS

        int offset = 1;
        while (offset + 2 <= size) {
            int naluSize = (payload[offset] << 8) | payload[offset + 1];
            offset += 2;
            if (naluSize <= 0 || offset + naluSize > size) break;

            uint8_t innerType = payload[offset] & 0x1F;
            if (innerType == 7) {
                hasSps = true;
                metaData.append(reinterpret_cast<const char*>(payload + offset), naluSize);
            }
            else if (innerType == 8) {
                hasPps = true;
                metaData.append(reinterpret_cast<const char*>(payload + offset), naluSize);
            }
            else if (innerType == 5) hasIdr = true;

            offset += naluSize;
        }

        if (hasSps) {
            info.type = NALUType::SPS;
            info.isKeyFrame = true;
            info.payload = metaData;
        } else if (hasPps) {
            info.type = NALUType::PPS;
            info.payload = metaData;
        } else if (hasIdr) {
            info.type = NALUType::IDR;
            info.isKeyFrame = true;
        } else {
            info.type = NALUType::Other;
        }
        m_fuState.inProgress = false;
    }
    else if (type == 28) {
        // FU-A Fragmentation Unit
        if (size < 2) return {};
        uint8_t fuHeader = payload[1];
        bool start = fuHeader & 0x80;
        bool end = fuHeader & 0x40;
        uint8_t actualType = fuHeader & 0x1F;

        if (start) {
            m_fuState.inProgress = true;
            switch (actualType) {
                case 5: info.type = NALUType::IDR; info.isKeyFrame = true; break;
                case 7: info.type = NALUType::SPS; info.isKeyFrame = true; break;
                case 8: info.type = NALUType::PPS; break;
                case 6: info.type = NALUType::SEI; break;
                case 1: info.type = NALUType::Slice; break;
                default: info.type = NALUType::Other; break;
            }
            m_fuState.currentType = info.type;
        } else if (m_fuState.inProgress) {
            info.type = m_fuState.currentType;
            info.isKeyFrame = (info.type == NALUType::IDR);
        }
        
        if (end) {
            m_fuState.inProgress = false;
        }
    }

    info.typeName = naluTypeToString(info.type);
    return info;
}

NALUInfo NALUParser::parseH265(const uint8_t* payload, int size, bool marker, qint64 timestampMs)
{
    if (size < 2) return {};

    uint16_t header = (payload[0] << 8) | payload[1];
    uint8_t type = (payload[0] >> 1) & 0x3F;
    
    NALUInfo info;
    info.timestampMs = timestampMs;
    info.size = size;

    if (type >= 0 && type <= 47) {
        // Single NALU
        switch (type) {
            case 19:
            case 20:
            case 21: info.type = NALUType::IDR; info.isKeyFrame = true; break;
            case 32: info.type = NALUType::VPS; info.isKeyFrame = true; break;
            case 33: info.type = NALUType::SPS; info.isKeyFrame = true; break;
            case 34: info.type = NALUType::PPS; info.isKeyFrame = true; break;
            case 39: info.type = NALUType::SEI; break;
            case 1:  info.type = NALUType::Slice; break;
            default: info.type = NALUType::Other; break;
        }

        // 保存元数据/关键帧载荷 (单 NALU)
        if (info.isKeyFrame || info.type == NALUType::SEI) {
            info.payload = QByteArray(reinterpret_cast<const char*>(payload), size);
        }
        m_fuState.inProgress = false;
    } 
    else if (type == 49) {
        // FU (Fragmentation Unit)
        if (size < 3) return {};
        uint8_t fuHeader = payload[2];
        bool start = fuHeader & 0x80;
        bool end = fuHeader & 0x40;
        uint8_t actualType = fuHeader & 0x3F;

        if (start) {
            m_fuState.inProgress = true;
            if (actualType >= 19 && actualType <= 21) {
                info.type = NALUType::IDR;
                info.isKeyFrame = true;
            } else if (actualType == 32) {
                info.type = NALUType::VPS;
                info.isKeyFrame = true;
            } else if (actualType == 33) {
                info.type = NALUType::SPS;
                info.isKeyFrame = true;
            } else if (actualType == 34) {
                info.type = NALUType::PPS;
            } else {
                info.type = NALUType::Slice;
            }
            m_fuState.currentType = info.type;
        } else if (m_fuState.inProgress) {
            info.type = m_fuState.currentType;
            info.isKeyFrame = (info.type == NALUType::IDR);
        }

        if (end) {
            m_fuState.inProgress = false;
        }
    }

    info.typeName = naluTypeToString(info.type);
    return info;
}

QString NALUParser::naluTypeToString(NALUType type)
{
    switch (type) {
        case NALUType::IDR:   return "IDR (Key)";
        case NALUType::SPS:   return "SPS";
        case NALUType::PPS:   return "PPS";
        case NALUType::VPS:   return "VPS";
        case NALUType::Slice: return "P/B Slice";
        case NALUType::SEI:   return "SEI";
        case NALUType::Other: return "Other";
        default:              return "Unknown";
    }
}

} // namespace nccs
