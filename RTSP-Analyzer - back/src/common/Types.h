#pragma once

#include <string>
#include <vector>
#include <QString>
#include <QMap>
#include <QByteArray>
#include <QCryptographicHash>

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
    NALUType type = NALUType::Unknown;
    QString typeName;
    int size = 0;
    qint64 timestampMs = 0;
    bool isKeyFrame = false;
    QByteArray payload; // 鍏抽敭甯ц浇鑽?(SPS/PPS/VPS/IDR)

    QString getFingerprint() const {
        if (payload.isEmpty()) return "";
        return QString(QCryptographicHash::hash(payload, QCryptographicHash::Md5).toHex().left(8)).toUpper();
    }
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

struct MediaStreamInfo {
    QString codec;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    QString profile;
    QString level;
    QMap<QString, QString> extra;
};

using NetworkInterfaceList = std::vector<NetworkInterface>;

} // namespace nccs
