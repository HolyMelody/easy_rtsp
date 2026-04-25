#pragma once

#include <QAbstractTableModel>
#include <QVector>
#include "analysis/RTSPDataModels.h"

namespace nccs {

/**
 * @brief High-performance model for virtualized packet list.
 * Only stores lightweight PacketSummary indices.
 */
class ExpertTableModel : public QAbstractTableModel {
    Q_OBJECT

public:
    explicit ExpertTableModel(QObject* parent = nullptr);

    // Basic Model API
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    // Data management
    void addPacket(const PacketSummary& packet);
    void setPackets(const QVector<PacketSummary>& packets);
    void clear();
    
    // Helper to get packet info for details request
    PacketSummary getPacket(int row) const;

private:
    QVector<PacketSummary> m_packets;
    QStringList m_headers;
};

} // namespace nccs
