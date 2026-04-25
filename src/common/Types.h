#pragma once

#include <string>
#include <vector>
#include <QString>

namespace nccs {

// NALU Type (H.264/H.265)
enum class NALUType {
    Unknown = 0,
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
    NALUType type;
    QString typeName;
    int size;
    qint64 timestampMs;
    QByteArray rawHeader;
    bool isKeyFrame = false;
};

struct NetworkInterface {
    std::string name;
    std::string ipAddress;
};

struct ExpertAnomaly {
    QString level; // "Warning", "Error"
    QString title;
    QString description;
    QString suggestion;
};

using NetworkInterfaceList = std::vector<NetworkInterface>;

} // namespace nccs
