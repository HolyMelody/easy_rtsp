#include "NALUParser.h"
#include "BitReader.h"
#include <QDebug>
#include <QCryptographicHash>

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
        
        // 淇濆瓨鍏冩暟鎹?鍏抽敭甯ц浇鑽?(鍗?NALU)
        if (info.isKeyFrame || info.type == NALUType::SEI || info.type == NALUType::PPS) {
            info.payload = QByteArray(reinterpret_cast<const char*>(payload), size);
            info.fingerprint = info.getFingerprint();
            info.changeType = "new";
            if (info.type == NALUType::SPS) {
                const MediaStreamInfo deepInfo = NALUParser::parseSPS(info.payload);
                if (deepInfo.width > 0 && deepInfo.height > 0) {
                    info.spsSummary = QString("%1x%2 profile %3 level %4")
                        .arg(deepInfo.width)
                        .arg(deepInfo.height)
                        .arg(deepInfo.profile)
                        .arg(deepInfo.level);
                } else {
                    info.spsSummary = QString("SPS payload %1 bytes").arg(size);
                }
                info.typeName = QString("[SPS] Fingerprint: %1").arg(info.getFingerprint());
            } else if (info.type == NALUType::PPS) {
                info.spsSummary = QString("PPS payload %1 bytes").arg(size);
                info.typeName = QString("[PPS] Fingerprint: %1").arg(info.getFingerprint());
            }
        }
        m_fuState.inProgress = false;
    } 
    else if (type == 24) {
        // STAP-A (Single-Time Aggregation Packet)
        // payload format: [STAP-A header][2 bytes NALU size][NALU bytes]...
        bool hasSps = false;
        bool hasPps = false;
        bool hasIdr = false;
        QByteArray metaData; // 瀛?SPS/PPS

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
            info.fingerprint = info.getFingerprint();
            info.changeType = "new";
            const MediaStreamInfo deepInfo = NALUParser::parseSPS(info.payload);
            if (deepInfo.width > 0 && deepInfo.height > 0) {
                info.spsSummary = QString("%1x%2 profile %3 level %4")
                    .arg(deepInfo.width)
                    .arg(deepInfo.height)
                    .arg(deepInfo.profile)
                    .arg(deepInfo.level);
            } else {
                info.spsSummary = QString("SPS payload %1 bytes").arg(metaData.size());
            }
            info.typeName = QString("[SPS] Fingerprint: %1").arg(info.getFingerprint());
        } else if (hasPps) {
            info.type = NALUType::PPS;
            info.payload = metaData;
            info.fingerprint = info.getFingerprint();
            info.changeType = "new";
            info.spsSummary = QString("PPS payload %1 bytes").arg(metaData.size());
            info.typeName = QString("[PPS] Fingerprint: %1").arg(info.getFingerprint());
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

        // 淇濆瓨鍏冩暟鎹?鍏抽敭甯ц浇鑽?(鍗?NALU)
        if (info.isKeyFrame || info.type == NALUType::SEI || info.type == NALUType::PPS) {
            info.payload = QByteArray(reinterpret_cast<const char*>(payload), size);
            info.fingerprint = info.getFingerprint();
            info.changeType = "new";
            if (info.type == NALUType::VPS) {
                info.spsSummary = QString("VPS payload %1 bytes").arg(size);
                info.typeName = QString("[VPS] Fingerprint: %1").arg(info.getFingerprint());
            } else if (info.type == NALUType::SPS) {
                const MediaStreamInfo deepInfo = NALUParser::parseSPS(info.payload);
                if (deepInfo.width > 0 && deepInfo.height > 0) {
                    info.spsSummary = QString("%1x%2 profile %3 level %4")
                        .arg(deepInfo.width)
                        .arg(deepInfo.height)
                        .arg(deepInfo.profile)
                        .arg(deepInfo.level);
                } else {
                    info.spsSummary = QString("SPS payload %1 bytes").arg(size);
                }
                info.typeName = QString("[SPS] Fingerprint: %1").arg(info.getFingerprint());
            } else if (info.type == NALUType::PPS) {
                info.spsSummary = QString("PPS payload %1 bytes").arg(size);
                info.typeName = QString("[PPS] Fingerprint: %1").arg(info.getFingerprint());
            }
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
        case NALUType::IDR:     return "IDR (Key)";
        case NALUType::SPS:     return "SPS";
        case NALUType::PPS:     return "PPS";
        case NALUType::VPS:     return "VPS";
        case NALUType::Slice:   return "P/B Slice";
        case NALUType::P_Slice: return "P Slice";
        case NALUType::B_Slice: return "B Slice";
        case NALUType::SEI:     return "SEI";
        case NALUType::Other:   return "Other";
        default:                return "Unknown";
    }
}

MediaStreamInfo NALUParser::parseSPS(const QByteArray& spsData)
{
    if (spsData.size() < 4) return {};

    MediaStreamInfo info;
    info.codec = "H.264";

    // Remove emulation prevention bytes
    std::vector<uint8_t> rbsp = removeEmulationPrevention(
        reinterpret_cast<const uint8_t*>(spsData.constData()), spsData.size());
    
    // Skip NALU header (1 byte)
    BitReader reader(rbsp.data() + 1, rbsp.size() - 1);

    uint8_t profileIdc = reader.readBits(8);
    reader.skipBits(1); // constraint_set0_flag
    reader.skipBits(1); // constraint_set1_flag
    reader.skipBits(1); // constraint_set2_flag
    reader.skipBits(1); // constraint_set3_flag
    reader.skipBits(1); // constraint_set4_flag
    reader.skipBits(1); // constraint_set5_flag
    reader.skipBits(2); // reserved_zero_2bits
    uint8_t levelIdc = reader.readBits(8);
    reader.readUE(); // seq_parameter_set_id

    info.profile = QString::number(profileIdc);
    info.level = QString::number(levelIdc / 10.0, 'f', 1);

    if (profileIdc == 100 || profileIdc == 110 || profileIdc == 122 || 
        profileIdc == 244 || profileIdc == 44 || profileIdc == 83 || 
        profileIdc == 86 || profileIdc == 118 || profileIdc == 128) {
        uint32_t chromaFormatIdc = reader.readUE();
        if (chromaFormatIdc == 3) {
            reader.skipBits(1); // separate_colour_plane_flag
        }
        reader.readUE(); // bit_depth_luma_minus8
        reader.readUE(); // bit_depth_chroma_minus8
        reader.skipBits(1); // qpprime_y_zero_transform_bypass_flag
        if (reader.readBit()) { // seq_scaling_matrix_present_flag
            int count = (chromaFormatIdc != 3) ? 8 : 12;
            for (int i = 0; i < count; i++) {
                if (reader.readBit()) { // seq_scaling_list_present_flag
                    // Skip scaling list
                    int size = (i < 6) ? 16 : 64;
                    int lastScale = 8, nextScale = 8;
                    for (int j = 0; j < size; j++) {
                        if (nextScale != 0) {
                            int deltaScale = reader.readSE();
                            nextScale = (lastScale + deltaScale + 256) % 256;
                        }
                        lastScale = (nextScale == 0) ? lastScale : nextScale;
                    }
                }
            }
        }
    }

    reader.readUE(); // log2_max_frame_num_minus4
    uint32_t picOrderCntType = reader.readUE();
    if (picOrderCntType == 0) {
        reader.readUE(); // log2_max_pic_order_cnt_lsb_minus4
    } else if (picOrderCntType == 1) {
        reader.skipBits(1); // delta_pic_order_always_zero_flag
        reader.readSE(); // offset_for_non_ref_pic
        reader.readSE(); // offset_for_top_to_bottom_field
        uint32_t numRefFramesInPicOrderCntCycle = reader.readUE();
        for (uint32_t i = 0; i < numRefFramesInPicOrderCntCycle; i++) {
            reader.readSE(); // offset_for_ref_frame[i]
        }
    }

    info.extra["max_num_ref_frames"] = QString::number(reader.readUE());
    reader.skipBits(1); // gaps_in_frame_num_value_allowed_flag
    
    uint32_t picWidthInMbsMinus1 = reader.readUE();
    uint32_t picHeightInMapUnitsMinus1 = reader.readUE();
    bool frameMbsOnlyFlag = reader.readBit();
    if (!frameMbsOnlyFlag) {
        reader.skipBits(1); // mb_adaptive_frame_field_flag
    }
    reader.skipBits(1); // direct_8x8_inference_flag
    
    uint32_t frameCropLeftOffset = 0;
    uint32_t frameCropRightOffset = 0;
    uint32_t frameCropTopOffset = 0;
    uint32_t frameCropBottomOffset = 0;

    if (reader.readBit()) { // frame_cropping_flag
        frameCropLeftOffset = reader.readUE();
        frameCropRightOffset = reader.readUE();
        frameCropTopOffset = reader.readUE();
        frameCropBottomOffset = reader.readUE();
    }

    info.width = (picWidthInMbsMinus1 + 1) * 16 - (frameCropLeftOffset + frameCropRightOffset) * 2;
    info.height = (2 - frameMbsOnlyFlag) * (picHeightInMapUnitsMinus1 + 1) * 16 - (frameCropTopOffset + frameCropBottomOffset) * 2;

    return info;
}

} // namespace nccs
