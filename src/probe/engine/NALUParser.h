#pragma once

#include <QString>
#include <QVector>
#include <QMetaType>
#include <cstdint>

namespace nccs {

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
};

class NALUParser
{
public:
    NALUParser();
    
    // Parse H.264 NALU from RTP payload (handles FU-A)
    NALUInfo parseH264(const uint8_t* payload, int size, bool marker, qint64 timestampMs);
    
    // Parse H.265 NALU from RTP payload (handles FU)
    NALUInfo parseH265(const uint8_t* payload, int size, bool marker, qint64 timestampMs);

    static QString naluTypeToString(NALUType type);

    // Check if currently in a fragmented unit sequence
    bool isFuInProgress() const { return m_fuState.inProgress; }

private:
    // State tracking for fragmented units
    struct {
        bool inProgress = false;
        NALUType currentType = NALUType::Unknown;
        int accumulatedSize = 0;
    } m_fuState;
};

} // namespace nccs

Q_DECLARE_METATYPE(nccs::NALUInfo)
