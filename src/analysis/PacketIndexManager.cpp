#include "PacketIndexManager.h"

namespace nccs {

PacketIndexManager::PacketIndexManager(size_t capacity, QObject* parent)
    : QObject(parent)
    , m_capacity(capacity)
{
}

void PacketIndexManager::setHideKeepAlive(bool hide)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_hideKeepAlive = hide;
}

bool PacketIndexManager::isVisible(const PacketSummary& packet) const
{
    if (m_hideKeepAlive && packet.isKeepAlive) return false;
    return true;
}

PacketIndexManager::~PacketIndexManager()
{
}

void PacketIndexManager::addPacket(PacketSummary& packet)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    
    // Assign global sequence (搴忓彿褰掍竴鍖?
    if (m_forceOverwrite || packet.frameNumber == 0) {
        packet.frameNumber = ++m_globalSequence;
    }
    
    // Sprint 4: 鑷姩寤虹珛 Frame -> Packets 鏄犲皠
    if (packet.videoFrameNo > 0) {
        m_frameToPackets[packet.videoFrameNo].append(packet.frameNumber);

        // Shadow Signal Upgrade: aggregated per-frame diagnostics (monotonic upgrade)
        auto& diag = m_frameDiag[packet.videoFrameNo];
        // Truth source only upgrades
        if (packet.truthSource > diag.truthSource) {
            diag.truthSource = packet.truthSource;
        }
        // Loss count only accumulates/increases
        if (packet.lossCount > 0) {
            uint32_t sum = static_cast<uint32_t>(diag.lossCount) + static_cast<uint32_t>(packet.lossCount);
            diag.lossCount = static_cast<uint16_t>(qMin<uint32_t>(sum, 0xFFFF));
        }
        // Health only worsens
        if (packet.healthStatus == PacketSummary::CRITICAL) {
            diag.health = PacketSummary::CRITICAL;
        } else if (packet.healthStatus == PacketSummary::DAMAGED && diag.health == PacketSummary::HEALTHY) {
            diag.health = PacketSummary::DAMAGED;
        }
    }
    
    if (m_packets.size() >= m_capacity) {
        uint64_t removedId = m_packets.front().frameNumber;
        uint64_t removedFrame = m_packets.front().videoFrameNo;
        
        // 娓呯悊鏄犲皠琛ㄤ腑鐨勮繃鏈熸暟鎹?
        if (removedFrame > 0 && m_frameToPackets.contains(removedFrame)) {
            m_frameToPackets[removedFrame].removeAll(removedId);
            if (m_frameToPackets[removedFrame].isEmpty()) {
                m_frameToPackets.erase(removedFrame);
                m_frameDiag.erase(removedFrame);
            }
        }
        
        m_packets.pop_front();
        emit overflowOccurred();
    }
    
    m_packets.push_back(packet);
    emit packetAdded(packet);
}

void PacketIndexManager::mapPacketToFrame(uint64_t packetId, uint64_t videoFrameNo)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_frameToPackets[videoFrameNo].append(packetId);
}

QList<uint64_t> PacketIndexManager::getPacketsForFrame(uint64_t videoFrameNo) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_frameToPackets.find(videoFrameNo);
    if (it != m_frameToPackets.end()) {
        return it->second;
    }
    return QList<uint64_t>();
}

QVector<int> PacketIndexManager::getFrameHealthMap(uint64_t videoFrameNo) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    QVector<int> healthMap;
    
    auto itMapping = m_frameToPackets.find(videoFrameNo);
    if (itMapping == m_frameToPackets.end()) return healthMap;

    const QList<uint64_t>& packetIds = itMapping->second;
    for (uint64_t id : packetIds) {
        // 浜屽垎鏌ユ壘鎶ユ枃璇︽儏
        auto itPkt = std::lower_bound(m_packets.begin(), m_packets.end(), id, 
            [](const PacketSummary& a, uint64_t id) {
                return a.frameNumber < id;
            });
        
        if (itPkt != m_packets.end() && itPkt->frameNumber == id) {
            healthMap.append(itPkt->status);
        }
    }
    return healthMap;
}

PacketSummary::Health PacketIndexManager::getFrameHealthStatus(uint64_t videoFrameNo) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_frameDiag.find(videoFrameNo);
    if (it == m_frameDiag.end()) return PacketSummary::HEALTHY;
    return it->second.health;
}

uint16_t PacketIndexManager::getFrameLossCount(uint64_t videoFrameNo) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_frameDiag.find(videoFrameNo);
    if (it == m_frameDiag.end()) return 0;
    return it->second.lossCount;
}

void PacketIndexManager::clear()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_packets.clear();
    m_frameToPackets.clear();
    m_frameDiag.clear();
    m_globalSequence = 0;
    emit bufferCleared();
}

PacketSummary PacketIndexManager::getById(uint64_t frameNumber) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // Since packets are added with increasing frameNumber, we can use binary search
    auto it = std::lower_bound(m_packets.begin(), m_packets.end(), frameNumber, 
        [](const PacketSummary& a, uint64_t id) {
            return a.frameNumber < id;
        });
    
    if (it != m_packets.end() && it->frameNumber == frameNumber) {
        return *it;
    }
    return PacketSummary();
}

uint64_t PacketIndexManager::getNextSequence()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return ++m_globalSequence;
}

uint64_t PacketIndexManager::currentSequence() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_globalSequence;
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
