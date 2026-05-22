#pragma once

#include <QObject>
#include <deque>
#include <mutex>
#include "analysis/RTSPDataModels.h"

namespace nccs {

/**
 * @brief PacketIndexManager manages a high-performance circular buffer for packet summaries.
 * Designed for Deep Diagnosis Center to handle up to 1,000,000 records.
 */
class PacketIndexManager : public QObject {
    Q_OBJECT

public:
    explicit PacketIndexManager(size_t capacity = 1000000, QObject* parent = nullptr);
    ~PacketIndexManager();

    void addPacket(PacketSummary& packet);
    void clear();
    
    // Mapping: FrameNo -> List<RTP Sequence Numbers> (Sprint 4)
    void mapPacketToFrame(uint64_t packetId, uint64_t videoFrameNo);
    QList<uint64_t> getPacketsForFrame(uint64_t videoFrameNo) const;
    
    // 杩斿洖璇ュ抚鐨勬姤鏂囧仴搴峰垎甯?(0=姝ｅ父, 1=涓㈠寘, 2=涔卞簭)
    // 鐢ㄤ簬 GOP 瀵嗗害鏉℃覆鏌?
    QVector<int> getFrameHealthMap(uint64_t videoFrameNo) const;

    // Shadow Signal Upgrade: 杩斿洖璇ュ抚鐨勬渶楂樺仴搴风姸鎬?(HEALTHY/DAMAGED/CRITICAL)
    // 鐢ㄤ簬 GOP Bar 涓夎壊娓叉煋
    PacketSummary::Health getFrameHealthStatus(uint64_t videoFrameNo) const;

    // Shadow Signal Upgrade: 杩斿洖璇ュ抚鐨勬€讳涪鍖呮暟
    uint16_t getFrameLossCount(uint64_t videoFrameNo) const;
    
    // Counter for global sequence mapping (褰掍竴鍖栧簭鍙?
    uint64_t getNextSequence();
    uint64_t currentSequence() const;
    void resetSequence(uint64_t startValue = 0);
    void setForceOverwriteSequence(bool enable);

    size_t count() const;
    PacketSummary getAt(size_t index) const;
    PacketSummary getById(uint64_t frameNumber) const;

    size_t capacity() const { return m_capacity; }

    bool isKeepAlive = false;  // 鏄惁淇濇椿淇′护 (GET_PARAMETER/OPTIONS with no body)
    
    // Noise Reduction: 鍒ゅ畾閫昏緫
    void setHideKeepAlive(bool hide);
    bool isVisible(const PacketSummary& packet) const;

signals:
    void packetAdded(const PacketSummary& packet);
    void bufferCleared();
    void overflowOccurred();

private:
    bool m_hideKeepAlive = true;
    size_t m_capacity;
    uint64_t m_globalSequence = 0;
    std::deque<PacketSummary> m_packets;
    mutable std::mutex m_mutex;
    bool m_forceOverwrite = false;

    // Sprint 4: Frame Mapping
    std::map<uint64_t, QList<uint64_t>> m_frameToPackets;

    struct FrameDiag {
        PacketSummary::Health health = PacketSummary::HEALTHY;
        uint16_t lossCount = 0;
        PacketSummary::TruthSource truthSource = PacketSummary::NONE;
    };

    // Shadow Signal Upgrade: aggregated per-frame diagnostics (monotonic upgrade)
    std::map<uint64_t, FrameDiag> m_frameDiag;
};

} // namespace nccs
