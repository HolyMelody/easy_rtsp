#include "ExpertTableModel.h"
#include <QColor>
#include <QBrush>

namespace nccs {

ExpertTableModel::ExpertTableModel(QObject* parent)
    : QAbstractTableModel(parent)
    , m_batchTimer(new QTimer(this))
{
    m_headers << "No." << "Time" << "Source" << "Destination" << "Protocol" << "Length" << "Info";
    
    m_batchTimer->setInterval(33); // ~30Hz
    connect(m_batchTimer, &QTimer::timeout, this, &ExpertTableModel::processBatchUpdates);
    m_batchTimer->start();
}

ExpertTableModel::~ExpertTableModel()
{
}

void ExpertTableModel::setManager(PacketIndexManager* manager)
{
    if (m_manager) {
        disconnect(m_manager, nullptr, this, nullptr);
    }
    m_manager = manager;
    if (m_manager) {
        connect(m_manager, &PacketIndexManager::packetAdded, this, &ExpertTableModel::onPacketAdded);
        connect(m_manager, &PacketIndexManager::bufferCleared, this, &ExpertTableModel::onBufferCleared);
    }
    beginResetModel();
    endResetModel();
}

int ExpertTableModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) return 0;
    return m_manager ? static_cast<int>(m_manager->count()) : 0;
}

int ExpertTableModel::columnCount(const QModelIndex& parent) const
{
    if (parent.isValid()) return 0;
    return m_headers.size();
}

QVariant ExpertTableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || !m_manager || index.row() >= static_cast<int>(m_manager->count()))
        return QVariant();

    PacketSummary pkt = m_manager->getAt(index.row());

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
            case 0: return (qulonglong)pkt.frameNumber;
            case 1: return QString::number(pkt.timestamp, 'f', 6);
            case 2: return pkt.srcIp;
            case 3: return pkt.dstIp;
            case 4: return pkt.protocol;
            case 5: return pkt.length;
            case 6: return pkt.info;
        }
    } else if (role == Qt::TextAlignmentRole) {
        if (index.column() == 5) return (int)(Qt::AlignRight | Qt::AlignVCenter);
        return (int)(Qt::AlignLeft | Qt::AlignVCenter);
    } else if (role == Qt::ForegroundRole) {
        // Color coding based on protocol
        if (pkt.protocol == "RTSP") return QColor("#0078D4"); // Blue
        if (pkt.protocol == "RTCP") return QColor("#D13438"); // Red
        if (pkt.protocol == "RTP") return QColor("#107C10");  // Green
        if (pkt.protocol == "SDP") return QColor("#68217A");  // Purple
    }

    return QVariant();
}

QVariant ExpertTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role == Qt::DisplayRole && orientation == Qt::Horizontal) {
        if (section < m_headers.size())
            return m_headers.at(section);
    }
    return QVariant();
}

void ExpertTableModel::onPacketAdded(const PacketSummary& packet)
{
    std::lock_guard<std::mutex> lock(m_pendingMutex);
    m_pendingPackets.push_back(packet);
}

void ExpertTableModel::onBufferCleared()
{
    {
        std::lock_guard<std::mutex> lock(m_pendingMutex);
        m_pendingPackets.clear();
    }
    beginResetModel();
    endResetModel();
}

void ExpertTableModel::processBatchUpdates()
{
    std::vector<PacketSummary> batch;
    {
        std::lock_guard<std::mutex> lock(m_pendingMutex);
        if (m_pendingPackets.empty()) return;
        batch.swap(m_pendingPackets);
    }

    if (!m_manager) return;

    // For large updates, or if we overflowed, just reset the model
    // Otherwise, use beginInsertRows for smoother UI
    if (batch.size() > 100) {
        beginResetModel();
        endResetModel();
    } else {
        int currentCount = static_cast<int>(m_manager->count());
        int startRow = currentCount - static_cast<int>(batch.size());
        int endRow = currentCount - 1;
        
        if (startRow >= 0 && endRow >= startRow) {
            beginInsertRows(QModelIndex(), startRow, endRow);
            endInsertRows();
        } else {
            beginResetModel();
            endResetModel();
        }
    }
}

PacketSummary ExpertTableModel::getPacket(int row) const
{
    if (!m_manager || row < 0 || row >= static_cast<int>(m_manager->count()))
        return PacketSummary();
    return m_manager->getAt(row);
}

} // namespace nccs
