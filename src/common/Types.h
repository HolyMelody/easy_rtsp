#pragma once

#include <string>
#include <vector>
#include <QString>

namespace nccs {

// NALU Type (H.264/H.265)
enum class NALUType {
    Unknown = 0,
    Slice,    // Non-IDR P/B Frame
    IDR,      // Key Frame
    SPS,      // Sequence Parameter Set
    PPS,      // Picture Parameter Set
    VPS,      // Video Parameter Set (H.265)
    SEI       // Supplemental Enhancement Information
};

struct NALUInfo {
    NALUType type;
    QString typeName;
    int size;
    qint64 timestampMs;
    QByteArray rawHeader;
};

struct NetworkInterface {
    std::string name;
    std::string ipAddress;
};

using NetworkInterfaceList = std::vector<NetworkInterface>;

} // namespace nccs
