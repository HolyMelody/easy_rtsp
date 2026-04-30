#include "PacketIndexManager.h"

namespace nccs {

PacketIndexManager::PacketIndexManager(size_t capacity, QObject* parent)
    : QObject(parent)
    , m_capacity(capacity)
{
}

PacketIndexManager::~PacketIndexManager()
{
}

void PacketIndexManager::addPacket(PacketSummary& packet)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    
    // Assign global sequence (序号归一化)
    // 如果开启了强制重写，或者原序号为 0，则重新编号
    if (m_forceOverwrite || packet.frameNumber == 0) {
        packet.frameNumber = ++m_globalSequence;
    }
    
    if (m_packets.size() >= m_capacity) {
        m_packets.pop_front();
        emit overflowOccurred();
    }
    
    m_packets.push_back(packet);
    emit packetAdded(packet);
}

void PacketIndexManager::clear()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_packets.clear();
    m_globalSequence = 0;
    emit bufferCleared();
}

uint64_t PacketIndexManager::getNextSequence()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return ++m_globalSequence;
}

void PacketIndexManager::resetSequence(uint64_t startValue)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_globalSequence = startValue;
}

void PacketIndexManager::setForceOverwriteSequence(bool enable)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_forceOverwrite = enable;
}

size_t PacketIndexManager::count() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_packets.size();
}

PacketSummary PacketIndexManager::getAt(size_t index) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (index < m_packets.size()) {
        return m_packets[index];
    }
    return PacketSummary();
}

} // namespace nccs
