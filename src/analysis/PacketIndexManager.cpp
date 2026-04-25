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

void PacketIndexManager::addPacket(const PacketSummary& packet)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    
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
    emit bufferCleared();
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
