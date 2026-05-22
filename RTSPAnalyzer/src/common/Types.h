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
    QByteArray payload; // 鍏抽敭甯ц浇鑽?(SPS/PPS/VPS/IDR)

    // Semantic diagnostics for live SPS/PPS/VPS
    QString fingerprint;
    QString spsSummary;
    QString changeType;   // "new", "changed", "stable", "unknown"
    QString matchedSdpId; // best-effort link to SDP declaration

    // Sprint 4: Frame/GOP Mapping
    uint64_t videoFrameNo = 0;   // Monotonic decoded frame number
    uint64_t gopIndex = 0;       // Sequential GOP index for band grouping

    // Compliance metadata
    bool complianceValid = true;
    QString complianceError;

    QString getFingerprint() const {
        if (!fingerprint.isEmpty()) return fingerprint;
        if (payload.isEmpty()) return "";
        return QString(QCryptographicHash::hash(payload, QCryptographicHash::Md5).toHex().left(8)).toUpper();
    }
};

struct NetworkInterface {
    std::string name;
    std::string ipAddress;
};

// Probe Message Types (Deep Diagnosis Center)
enum class ProbeMessageType : uint32_t {
    HEARTBEAT = 0,
    START_CAPTURE = 1,
    STOP_CAPTURE = 2,
    GET_DETAIL = 3,
    RESET_CAPTURE = 4, // 寮哄埗閲嶇疆鎸囦护锛岃В鍐虫崲娴佸穿婧?
    SUBSCRIBE_DIAGNOSIS = 10,
    
    PROBE_SUMMARY = 100,
    PACKET_INDEX = 101,
    PACKET_DETAIL = 102,
    MEDIA_INFO = 110,
    HEARTBEAT_ACK = 999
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
