#include "ExpertTableModel.h"
#include <QColor>

namespace nccs {

ExpertTableModel::ExpertTableModel(QObject* parent)
    : QAbstractTableModel(parent)
{
    m_headers << "No." << "Time" << "Source" << "Destination" << "Protocol" << "Length" << "Info";
}

int ExpertTableModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) return 0;
    return m_packets.size();
}

int ExpertTableModel::columnCount(const QModelIndex& parent) const
{
    if (parent.isValid()) return 0;
    return m_headers.size();
}

QVariant ExpertTableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_packets.size())
        return QVariant();

    const auto& pkt = m_packets.at(index.row());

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

void ExpertTableModel::addPacket(const PacketSummary& packet)
{
    beginInsertRows(QModelIndex(), m_packets.size(), m_packets.size());
    m_packets.append(packet);
    endInsertRows();
}

void ExpertTableModel::setPackets(const QVector<PacketSummary>& packets)
{
    beginResetModel();
    m_packets = packets;
    endResetModel();
}

void ExpertTableModel::clear()
{
    beginResetModel();
    m_packets.clear();
    endResetModel();
}

PacketSummary ExpertTableModel::getPacket(int row) const
{
    if (row < 0 || row >= m_packets.size())
        return PacketSummary();
    return m_packets.at(row);
}

} // namespace nccs
