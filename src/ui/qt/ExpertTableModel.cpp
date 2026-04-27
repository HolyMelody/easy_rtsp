#include "ExpertTableModel.h"
#include <QColor>
#include <QBrush>
#include <QThread>

namespace nccs {

ExpertTableModel::ExpertTableModel(QObject* parent)
    : QAbstractTableModel(parent)
    , m_batchTimer(new QTimer(this))
{
    m_headers << "No." << "Time" << "Source" << "Destination" << "Protocol" << "Length" << "Info";
    
    m_batchTimer->setInterval(200); // 5Hz - avoid starving paint events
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
    m_lastOffset = 0;
    m_lastVisibleCount = 0;
    if (m_manager) {
        connect(m_manager, &PacketIndexManager::packetAdded,
                this, &ExpertTableModel::onPacketAdded,
                Qt::QueuedConnection);
        connect(m_manager, &PacketIndexManager::bufferCleared,
                this, &ExpertTableModel::onBufferCleared,
                Qt::QueuedConnection);
    }
    beginResetModel();
    endResetModel();
}

int ExpertTableModel::visibleOffset() const
{
    if (!m_manager) return 0;
    size_t total = m_manager->count();
    if (total <= MAX_VISIBLE_ROWS) return 0;
    return static_cast<int>(total - MAX_VISIBLE_ROWS);
}

int ExpertTableModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) return 0;
    if (!m_manager) return 0;
    size_t total = m_manager->count();
    return static_cast<int>(qMin(total, static_cast<size_t>(MAX_VISIBLE_ROWS)));
}

int ExpertTableModel::columnCount(const QModelIndex& parent) const
{
    if (parent.isValid()) return 0;
    return m_headers.size();
}

QVariant ExpertTableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || !m_manager) return QVariant();

    // rowCount() returns min(total, 5000). index.row() is within this range.
    int rowCountInView = rowCount();
    if (index.row() >= rowCountInView) return QVariant();

    int actualRow = visibleOffset() + index.row();
    if (actualRow >= static_cast<int>(m_manager->count())) return QVariant();

    PacketSummary pkt = m_manager->getAt(actualRow);

    static bool loggedOnce = false;
    if (!loggedOnce && role == Qt::DisplayRole) {
        loggedOnce = true;
        qDebug() << "[DeepDiagnosis][DBG] data() called, row=" << index.row()
                 << "col=" << index.column()
                 << "actualRow=" << actualRow
                 << "frame=" << (qulonglong)pkt.frameNumber;
    }

    if (role == Qt::BackgroundRole) return QVariant(); 
    if (role == Qt::ForegroundRole) {
        if (index.column() == 4) { // Protocol coloring
            if (pkt.protocol == "RTSP") return QBrush(QColor("#0078D4"));
            if (pkt.protocol == "RTP") return QBrush(QColor("#107C10"));
            if (pkt.protocol == "RTCP") return QBrush(QColor("#D13438"));
            if (pkt.protocol == "SDP") return QBrush(QColor("#68217A"));
        }
        return QVariant();
    }

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
            case 0: return (qulonglong)pkt.frameNumber;
            case 1: return QString::number(pkt.timestamp, 'f', 6);
            case 2: return pkt.srcIp;
            case 3: return pkt.dstIp;
            case 4: return pkt.protocol;
            case 5: return (qulonglong)pkt.length;
            case 6: return pkt.info;
        }
    } else if (role == Qt::TextAlignmentRole) {
        if (index.column() == 5) return (int)(Qt::AlignRight | Qt::AlignVCenter);
        return (int)(Qt::AlignLeft | Qt::AlignVCenter);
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
    static bool loggedOnce = false;
    if (!loggedOnce) {
        loggedOnce = true;
        qDebug() << "[DeepDiagnosis][DBG] onPacketAdded called, firstFrame=" << packet.frameNumber
                 << "thread=" << QThread::currentThread();
    }
    std::lock_guard<std::mutex> lock(m_pendingMutex);
    m_pendingPackets.push_back(packet);
}

void ExpertTableModel::onBufferCleared()
{
    {
        std::lock_guard<std::mutex> lock(m_pendingMutex);
        m_pendingPackets.clear();
    }
    m_lastOffset = 0;
    m_lastVisibleCount = 0;
    beginResetModel();
    endResetModel();
}

void ExpertTableModel::forceRefresh()
{
    beginResetModel();
    endResetModel();
}

void ExpertTableModel::processBatchUpdates()
{
    std::lock_guard<std::mutex> lock(m_pendingMutex);
    if (m_pendingPackets.empty()) return;

    // 使用 layoutChanged 这种更轻量但更强制的方式通知 View
    // 它会强制 View 重新调用 rowCount() 和 data()
    emit layoutAboutToBeChanged();
    m_pendingPackets.clear(); 
    emit layoutChanged();
    
    qDebug() << "[ExpertTableModel] Layout changed. Total rows in manager:" << (m_manager ? m_manager->count() : 0);
    emit packetsUpdated();
}

PacketSummary ExpertTableModel::getPacket(int row) const
{
    if (!m_manager || row < 0) return PacketSummary();
    int actualRow = visibleOffset() + row;
    if (actualRow >= static_cast<int>(m_manager->count())) return PacketSummary();
    return m_manager->getAt(actualRow);
}

} // namespace nccs
