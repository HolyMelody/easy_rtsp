#pragma once

#include <QString>
#include <QVector>
#include <QMetaType>
#include <cstdint>

#include "common/Types.h"

namespace nccs {

class NALUParser
{
public:
    NALUParser();
    
    // Parse H.264 NALU from RTP payload (handles FU-A)
    NALUInfo parseH264(const uint8_t* payload, int size, bool marker, qint64 timestampMs);
    
    // Parse H.265 NALU from RTP payload (handles FU)
    NALUInfo parseH265(const uint8_t* payload, int size, bool marker, qint64 timestampMs);

    // Deep parse SPS to get resolution, profile, level
    static MediaStreamInfo parseSPS(const QByteArray& spsData);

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
