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
    
    // Counter for global sequence mapping (归一化序号)
    uint64_t getNextSequence();
    void resetSequence(uint64_t startValue = 0);
    void setForceOverwriteSequence(bool enable);

    size_t count() const;
    PacketSummary getAt(size_t index) const;

    size_t capacity() const { return m_capacity; }

signals:
    void packetAdded(const PacketSummary& packet);
    void bufferCleared();
    void overflowOccurred();

private:
    size_t m_capacity;
    uint64_t m_globalSequence = 0;
    std::deque<PacketSummary> m_packets;
    mutable std::mutex m_mutex;
    bool m_forceOverwrite = false;
};

} // namespace nccs
