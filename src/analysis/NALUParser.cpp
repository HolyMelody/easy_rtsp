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
            case 8: info.type = NALUType::PPS; break;
            case 6: info.type = NALUType::SEI; break;
            case 1: info.type = NALUType::Slice; break;
            default: info.type = NALUType::Other; break;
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
            case 34: info.type = NALUType::PPS; break;
            case 39: info.type = NALUType::SEI; break;
            case 1:  info.type = NALUType::Slice; break;
            default: info.type = NALUType::Other; break;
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
