#pragma once

#include <QAbstractTableModel>
#include <QMap>
#include <QVector>
#include <QTimer>
#include <QColor>
#include <QStyledItemDelegate>
#include "analysis/RTSPDataModels.h"
#include "analysis/PacketIndexManager.h"

namespace nccs {

/**
 * @brief 绂佹鐪佺暐鍙风殑濮旀墭锛岀敤浜?Info 鍒?
 */
class NoElideDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        option->textElideMode = Qt::ElideNone;
    }
};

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
    QString getRowText(int row) const; // New: Get full row as tab-separated text

    // Sliding window: only show last N packets to keep view responsive
    static const int MAX_VISIBLE_ROWS = 5000;
    int visibleOffset() const;  // offset into PacketIndexManager for first visible row

    void forceRefresh();
    void updateRow(uint64_t frameNumber); // 鏍规嵁甯у彿鏇存柊鐗瑰畾琛?
    
    // Filtering
    void setFilter(const QString& src, const QString& dst, const QString& proto);
    
    // Freeze control: when frozen, lock rowCount so view stays static
    void setFrozen(bool frozen);
    bool isFrozen() const { return m_frozen; }

    // Filter control
    void setHideKeepAlive(bool hide);
    bool isHideKeepAlive() const { return m_hideKeepAlive; }
    
    // Add debug helper
    int managerCount() const { return m_manager ? static_cast<int>(m_manager->count()) : -1; }

    void setSmartInfo(uint64_t frameNumber, const QString& summary);
    void clearSmartInfoCache();

signals:
    void packetsUpdated();
    void forceRefreshSignal(); // 鏀瑰悕涓轰俊鍙峰悕锛岄伩鍏嶅啿绐?

private slots:
    void onPacketAdded(const PacketSummary& packet);
    void onBufferCleared();
    void processBatchUpdates();

private:
    void rebuildLiveWindowCache();

    PacketIndexManager* m_manager = nullptr;
    bool m_hideKeepAlive = false;
    QStringList m_headers;
    
    QTimer* m_batchTimer;
    std::vector<PacketSummary> m_pendingPackets;
    mutable std::mutex m_pendingMutex;
    int m_lastOffset = 0;
    bool m_frozen = false;
    int m_frozenRowCount = -1;   // 鍐荤粨鏃堕攣瀹氱殑琛屾暟锛?1 琛ㄧず鍔ㄦ€?
    int m_frozenOffset = -1;     // 鍐荤粨鏃堕攣瀹氱殑鍋忕Щ
    QVector<PacketSummary> m_frozenDataCache; // 鍐荤粨鏁版嵁鐗╃悊蹇収
    QVector<int> m_frozenFilteredIndices;    // 鍐荤粨绛涢€夌储寮曞揩鐓?
    int m_lastVisibleCount = 0;

    // Filter state
    QString m_filterSrc;
    QString m_filterDst;
    QString m_filterProto;
    QVector<int> m_filteredIndices; // Indices into manager that match filter
    bool m_isFiltering = false;
    QVector<PacketSummary> m_liveWindowCache;
    int m_liveWindowOffset = 0;

    QMap<uint64_t, QString> m_smartInfoCache;
};

} // namespace nccs
