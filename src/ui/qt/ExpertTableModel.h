#pragma once

#include <QAbstractTableModel>
#include <QVector>
#include <QTimer>
#include <QColor>
#include "analysis/RTSPDataModels.h"
#include "analysis/PacketIndexManager.h"

namespace nccs {

/**
 * @brief High-performance model for virtualized packet list.
 * Connects to PacketIndexManager and uses batch updates.
 */
class ExpertTableModel : public QAbstractTableModel {
    Q_OBJECT

public:
    explicit ExpertTableModel(QObject* parent = nullptr);
    ~ExpertTableModel();

    void setManager(PacketIndexManager* manager);

    // Basic Model API
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    // Helper to get packet info for details request
    PacketSummary getPacket(int row) const;

    // Sliding window: only show last N packets to keep view responsive
    static const int MAX_VISIBLE_ROWS = 5000;
    int visibleOffset() const;  // offset into PacketIndexManager for first visible row

    // Force the model to refresh (call after tab switch etc.)
    void forceRefresh();
    
    // Add debug helper
    int managerCount() const { return m_manager ? static_cast<int>(m_manager->count()) : -1; }

signals:
    void packetsUpdated();

private slots:
    void onPacketAdded(const PacketSummary& packet);
    void onBufferCleared();
    void processBatchUpdates();

private:
    PacketIndexManager* m_manager = nullptr;
    QStringList m_headers;
    
    QTimer* m_batchTimer;
    std::vector<PacketSummary> m_pendingPackets;
    mutable std::mutex m_pendingMutex;
    int m_lastOffset = 0;
    int m_lastVisibleCount = 0;
};

} // namespace nccs
