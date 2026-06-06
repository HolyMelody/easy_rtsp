#include "ExpertTableModel.h"
#include <QColor>
#include <QBrush>
#include <QElapsedTimer>
#include <QThread>

#include <QMap>

namespace nccs {

namespace {

bool packetMatchesFilter(const PacketSummary& pkt,
                         const QString& src,
                         const QString& dst,
                         const QString& proto,
                         bool hideKeepAlive)
{
    if (hideKeepAlive && pkt.isKeepAlive) {
        return false;
    }
    if (!src.isEmpty() && pkt.srcIp != src && !pkt.srcIp.contains(src, Qt::CaseInsensitive)) {
        return false;
    }
    if (!dst.isEmpty() && pkt.dstIp != dst && !pkt.dstIp.contains(dst, Qt::CaseInsensitive)) {
        return false;
    }
    if (!proto.isEmpty() && !pkt.protocol.contains(proto, Qt::CaseInsensitive)) {
        return false;
    }
    return true;
}

QString infoPrefixForStatus(const PacketSummary& pkt)
{
    QString prefix;
    if (pkt.hasSeqGap && pkt.lossCount > 0) {
        prefix += QString("[Loss:%1] ").arg(pkt.lossCount);
    }
    if (pkt.status == 1) {
        prefix += "[L] ";
        return prefix;
    }
    if (pkt.status == 2) {
        prefix += "[D] ";
        return prefix;
    }
    if (pkt.status == 3) {
        prefix += "[Duplicate] ";
        return prefix;
    }
    if (pkt.healthStatus == PacketSummary::CRITICAL) {
        prefix += "[Critical] ";
    } else if (pkt.healthStatus == PacketSummary::DAMAGED) {
        prefix += "[Damaged] ";
    }
    return prefix;
}

bool shouldLogHotPath(quint64 count)
{
    return count <= 5 || (count % 100) == 0;
}

} // namespace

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
    m_liveWindowCache.clear();
    m_liveWindowOffset = 0;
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
    // [鏆村姏閿佹] 鍐荤粨鏃跺己鍒惰繑鍥炲揩鐓у亸绉伙紝缁濆闈欐
    if (m_frozen) {
        return (m_frozenOffset >= 0) ? m_frozenOffset : 0;
    }
    
    if (m_isFiltering) return 0; // 绛涢€夋ā寮忎笉浣跨敤婊戝姩鍋忕Щ
    if (m_liveWindowOffset >= 0) {
        return m_liveWindowOffset;
    }
    if (!m_manager) return 0;
    size_t total = m_manager->count();
    if (total <= MAX_VISIBLE_ROWS) return 0;
    return static_cast<int>(total - MAX_VISIBLE_ROWS);
}

int ExpertTableModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) return 0;
    
    // [鏆村姏閿佹] 鍐荤粨鏃跺己鍒惰繑鍥炲揩鐓ц鏁帮紝鏃犺鏄惁鍦ㄧ瓫閫?
    if (m_frozen) {
        return (m_frozenRowCount >= 0) ? m_frozenRowCount : 0;
    }
    
    if (!m_manager) return 0;
    if (m_isFiltering) return m_filteredIndices.size();
    return m_liveWindowCache.size();
}

int ExpertTableModel::columnCount(const QModelIndex& parent) const
{
    if (parent.isValid()) return 0;
    return m_headers.size();
}

QVariant ExpertTableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || !m_manager) return QVariant();

    int rowCountInView = rowCount();
    if (index.row() >= rowCountInView) return QVariant();

    PacketSummary pkt;
    // [缁堟瀬閿佹] 濡傛灉宸插喕缁擄紝鐩存帴浠庣墿鐞嗙紦瀛樹腑鍙栨暟锛屽畬鍏ㄦ棤瑙嗗簳灞?manager
    if (m_frozen) {
        if (index.row() < m_frozenDataCache.size()) {
            pkt = m_frozenDataCache[index.row()];
        } else {
            return QVariant();
        }
    } else {
        int actualRow;
        if (m_isFiltering) {
            if (index.row() >= m_filteredIndices.size()) return QVariant();
            actualRow = m_filteredIndices[index.row()];
            if (actualRow >= static_cast<int>(m_manager->count())) return QVariant();
            pkt = m_manager->getAt(actualRow);
        } else {
            if (index.row() >= m_liveWindowCache.size()) {
                return QVariant();
            }
            pkt = m_liveWindowCache.at(index.row());
        }
    }

    static bool loggedOnce = false;
    if (!loggedOnce && role == Qt::DisplayRole) {
        loggedOnce = true;
        qDebug() << "[DeepDiagnosis][DBG] data() called, row=" << index.row()
                 << "col=" << index.column()
                 << "frozen=" << m_frozen
                 << "frame=" << (qulonglong)pkt.frameNumber;
    }

    if (role == Qt::BackgroundRole) {
        // 鍗忚鑳屾櫙鏌撹壊锛屾彁楂樺彲璇绘€?
        if (pkt.protocol == "RTSP") return QBrush(QColor("#E1F5FE")); // 娴呰摑
        if (pkt.protocol == "SDP")  return QBrush(QColor("#F3E5F5")); // 娴呯传
        if (pkt.protocol == "RTCP") return QBrush(QColor("#FFF3E0")); // 娴呮
        return QVariant();
    }
    
    if (role == Qt::ForegroundRole) {
        if (pkt.status == 1) return QBrush(QColor(Qt::red)); // 涓㈠寘绾㈣壊
        if (pkt.status == 2) return QBrush(QColor(Qt::darkYellow)); // 涔卞簭娣遍粍
        
        if (index.column() == 4) { // Protocol coloring (鏂囧瓧棰滆壊)
            if (pkt.protocol == "RTSP") return QBrush(QColor("#0288D1"));
            if (pkt.protocol == "RTP")  return QBrush(QColor("#2E7D32"));
            if (pkt.protocol == "RTCP") return QBrush(QColor("#E64A19"));
            if (pkt.protocol == "SDP")  return QBrush(QColor("#7B1FA2"));
        }
        return QVariant();
    }

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
            case 0: return (qulonglong)pkt.frameNumber;
            case 1: return QString::number(pkt.timestamp, 'f', 3);
            case 2: return pkt.srcIp;
            case 3: return pkt.dstIp;
            case 4: return pkt.protocol;
            case 5: return (qulonglong)pkt.length;
            case 6: {
                QString prefix = infoPrefixForStatus(pkt);

                // 1. 浼樺厛鏄剧ず璇︽儏瑙ｆ瀽缂撳瓨
                const auto infoIt = m_smartInfoCache.constFind(pkt.frameNumber);
                if (infoIt != m_smartInfoCache.constEnd()) {
                    return prefix + infoIt.value();
                }
                
    // 2. 濡傛灉娌℃湁璇︽儏 Cache锛屾牴鎹崗璁拰闀垮害杩涜鈥滀汉璇濃€濊嚜鎺ㄥ
                QString proto = pkt.protocol.toUpper();
                uint64_t len = pkt.length;

                if (proto == "RTSP") return prefix + "RTSP Signaling";
                if (proto == "SDP")  return prefix + "SDP Description";
                if (proto == "RTCP") return prefix + "RTCP Quality Report";
                
                if (proto == "RTP" || proto == "UDP") {
                    if (len > 1000) return prefix + QString("[Stream] Video Payload (%1B)").arg(len);
                    if (len > 200)  return prefix + QString("[Stream] Media/Audio (%1B)").arg(len);
                    if (len < 100)  return prefix + "[Stream] Control/Keepalive";
                    return prefix + "Media Transport";
                }

                if (proto == "TCP") {
                    if (len <= 60) return prefix + "TCP Control [ACK]";
                    if (len > 500) return prefix + "TCP Signaling/Data";
                    return prefix + "TCP Transport";
                }
                
                return prefix + proto + " Activity";
            }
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
    {
        std::lock_guard<std::mutex> lock(m_pendingMutex);
        m_pendingPackets.push_back(packet);
    }
}

void ExpertTableModel::onBufferCleared()
{
    {
        std::lock_guard<std::mutex> lock(m_pendingMutex);
        m_pendingPackets.clear();
    }
    m_lastOffset = 0;
    m_lastVisibleCount = 0;
    m_liveWindowCache.clear();
    m_liveWindowOffset = 0;
    beginResetModel();
    endResetModel();
}

void ExpertTableModel::forceRefresh()
{
    if (!m_frozen) {
        if (m_isFiltering) {
            setFilter(m_filterSrc, m_filterDst, m_filterProto);
        } else {
            rebuildLiveWindowCache();
        }
    }
    beginResetModel();
    endResetModel();
}

void ExpertTableModel::updateRow(uint64_t frameNumber)
{
    if (!m_manager || frameNumber == 0) {
        return;
    }

    const int rows = rowCount();
    if (rows <= 0) {
        return;
    }

    for (int row = 0; row < rows; ++row) {
        const PacketSummary pkt = getPacket(row);
        if (pkt.frameNumber == frameNumber) {
            emit dataChanged(index(row, 0), index(row, columnCount() - 1));
            return;
        }
    }
}

void ExpertTableModel::setSmartInfo(uint64_t frameNumber, const QString& summary)
{
    if (frameNumber == 0) {
        return;
    }
    m_smartInfoCache.insert(frameNumber, summary);
}

void ExpertTableModel::clearSmartInfoCache()
{
    m_smartInfoCache.clear();
}

void ExpertTableModel::setFrozen(bool frozen)
{
    if (frozen && !m_frozen) {
        // 1. 鐗╃悊闀滃儚鍏嬮殕褰撳墠鍙鐨勬墍鏈夋暟鎹?
        m_frozenDataCache.clear();
        m_frozenFilteredIndices.clear();
        
        // 鑾峰彇褰撳墠瑙嗗彛鐨勫揩鐓ц鏁板拰鍋忕Щ
        m_frozenRowCount = rowCount();
        m_frozenOffset = visibleOffset();

        if (m_isFiltering) {
            // 绛涢€夋ā寮忎笅锛宺ow() 瀵瑰簲 m_filteredIndices 鐨勪笅鏍?
            for (int i = 0; i < m_filteredIndices.size(); ++i) {
                m_frozenDataCache.append(m_manager->getAt(m_filteredIndices[i]));
            }
        } else {
            // 闈炵瓫閫夋ā寮忎笅锛宺ow() 瀵瑰簲 [m_frozenOffset, m_frozenOffset + m_frozenRowCount)
            for (int i = 0; i < m_frozenRowCount; ++i) {
                m_frozenDataCache.append(m_manager->getAt(m_frozenOffset + i));
            }
        }
        
        // 2. [鍏抽敭] 鏂紑淇″彿杩炴帴锛屽交搴曞仠姝㈠悗鍙版暟鎹祦鍏?Model
        if (m_manager) {
            disconnect(m_manager, &PacketIndexManager::packetAdded, this, &ExpertTableModel::onPacketAdded);
        }
        
        m_frozen = true;
        // 寮哄埗鍒锋柊涓€娆★紝璁?View 鐪嬪埌鍒氬浐鍖栫殑鏁版嵁
        forceRefresh();
    } else if (!frozen && m_frozen) {
        m_frozen = false;
        
        // 1. 鎭㈠淇″彿杩炴帴
        if (m_manager) {
            connect(m_manager, &PacketIndexManager::packetAdded, this, &ExpertTableModel::onPacketAdded, Qt::QueuedConnection);
        }
        
        m_frozenRowCount = -1;
        m_frozenOffset = -1;
        m_frozenDataCache.clear();
        m_frozenFilteredIndices.clear();
        if (m_isFiltering) {
            setFilter(m_filterSrc, m_filterDst, m_filterProto);
        } else {
            rebuildLiveWindowCache();
        }
        forceRefresh();
    }
}

void ExpertTableModel::setFilter(const QString& src, const QString& dst, const QString& proto)
{
    QElapsedTimer timer;
    timer.start();
    const QString newSrc = src.trimmed();
    const QString newDst = dst.trimmed();
    const QString newProto = proto.trimmed();
    const bool newIsFiltering = (!newSrc.isEmpty() || !newDst.isEmpty() || !newProto.isEmpty() || m_hideKeepAlive);
    const bool filterChanged = (m_filterSrc != newSrc)
        || (m_filterDst != newDst)
        || (m_filterProto != newProto)
        || (m_isFiltering != newIsFiltering);

    m_filterSrc = newSrc;
    m_filterDst = newDst;
    m_filterProto = newProto;
    m_isFiltering = newIsFiltering;
    m_filteredIndices.clear();

    if (m_isFiltering && m_manager) {
        const int total = static_cast<int>(m_manager->count());
        m_filteredIndices.reserve(total);
        for (int i = 0; i < total; ++i) {
            const PacketSummary pkt = m_manager->getAt(i);
            if (packetMatchesFilter(pkt, m_filterSrc, m_filterDst, m_filterProto, m_hideKeepAlive)) {
                m_filteredIndices.append(i);
            }
        }
    }

    qDebug() << "[ExpertModel] Filter Result: isFiltering=" << m_isFiltering
             << "matchedCount=" << m_filteredIndices.size()
             << "changed=" << filterChanged
             << "scanMs=" << timer.elapsed();

    if (filterChanged) {
        if (!m_isFiltering) {
            rebuildLiveWindowCache();
        }
        beginResetModel();
        endResetModel();
    }
}

void ExpertTableModel::rebuildLiveWindowCache()
{
    m_liveWindowCache.clear();
    m_liveWindowOffset = 0;
    if (!m_manager || m_isFiltering) {
        return;
    }

    const int total = static_cast<int>(m_manager->count());
    if (total <= 0) {
        return;
    }

    m_liveWindowOffset = qMax(0, total - MAX_VISIBLE_ROWS);
    const int visible = qMin(total, MAX_VISIBLE_ROWS);
    m_liveWindowCache.reserve(visible);
    for (int i = 0; i < visible; ++i) {
        m_liveWindowCache.append(m_manager->getAt(m_liveWindowOffset + i));
    }
}

void ExpertTableModel::processBatchUpdates()
{
    QElapsedTimer timer;
    timer.start();
    const int beforeRowCount = rowCount();
    const int beforeOffset = visibleOffset();
    std::vector<PacketSummary> pendingPackets;
    size_t pendingBefore = 0;
    {
        std::lock_guard<std::mutex> lock(m_pendingMutex);
        pendingBefore = m_pendingPackets.size();
        if (m_pendingPackets.empty()) {
            return;
        }
        pendingPackets.swap(m_pendingPackets);
    }

    if (m_frozen) {
        return;
    }

    bool visibleChanged = false;
    int newRowsStart = -1;
    int newRowsEnd = -1;
    int afterRowCount = beforeRowCount;
    int afterOffset = beforeOffset;

    if (m_isFiltering && m_manager) {
        const int totalCount = static_cast<int>(m_manager->count());
        const int startIdx = qMax(0, totalCount - static_cast<int>(pendingPackets.size()));
        QVector<int> matchedIndices;

        for (int i = 0; i < static_cast<int>(pendingPackets.size()); ++i) {
            const int actualIdx = startIdx + i;
            if (actualIdx >= totalCount) {
                continue;
            }
            if (packetMatchesFilter(pendingPackets[static_cast<size_t>(i)], m_filterSrc, m_filterDst, m_filterProto, m_hideKeepAlive)) {
                matchedIndices.append(actualIdx);
            }
        }

        if (!matchedIndices.isEmpty()) {
            const int insertStart = m_filteredIndices.size();
            const int insertEnd = insertStart + matchedIndices.size() - 1;
            beginInsertRows(QModelIndex(), insertStart, insertEnd);
            for (const int index : matchedIndices) {
                m_filteredIndices.append(index);
            }
            endInsertRows();
            visibleChanged = true;
            newRowsStart = insertStart;
            newRowsEnd = insertEnd;
            afterRowCount = m_filteredIndices.size();
        }
    } else {
        if (m_manager && !pendingPackets.empty()) {
            const int oldCacheSize = m_liveWindowCache.size();
            const int totalCount = static_cast<int>(m_manager->count());
            const int newOffset = qMax(0, totalCount - MAX_VISIBLE_ROWS);

            if (newOffset != m_liveWindowOffset) {
                QVector<PacketSummary> rebuiltCache;
                const int visible = qMin(totalCount, MAX_VISIBLE_ROWS);
                rebuiltCache.reserve(visible);
                for (int i = 0; i < visible; ++i) {
                    rebuiltCache.append(m_manager->getAt(newOffset + i));
                }

                beginResetModel();
                m_liveWindowOffset = newOffset;
                m_liveWindowCache = std::move(rebuiltCache);
                endResetModel();

                visibleChanged = true;
                newRowsStart = m_liveWindowCache.isEmpty() ? -1 : 0;
                newRowsEnd = m_liveWindowCache.size() - 1;
                afterRowCount = m_liveWindowCache.size();
                afterOffset = m_liveWindowOffset;
            } else {
                const int newPacketsToAdd = qMin(static_cast<int>(pendingPackets.size()),
                                                  MAX_VISIBLE_ROWS - oldCacheSize);
                if (newPacketsToAdd > 0) {
                    newRowsStart = oldCacheSize;
                    newRowsEnd = oldCacheSize + newPacketsToAdd - 1;
                    beginInsertRows(QModelIndex(), newRowsStart, newRowsEnd);
                    for (int i = 0; i < newPacketsToAdd; ++i) {
                        m_liveWindowCache.append(pendingPackets[static_cast<size_t>(i)]);
                    }
                    endInsertRows();
                    visibleChanged = true;
                    afterRowCount = m_liveWindowCache.size();
                    afterOffset = m_liveWindowOffset;
                }
            }
        }
    }

    if (visibleChanged && afterRowCount == beforeRowCount && afterRowCount > 0) {
        if (newRowsStart >= 0 && newRowsEnd >= 0) {
            emit dataChanged(index(newRowsStart, 0), index(newRowsEnd, columnCount() - 1));
        } else {
            emit dataChanged(index(0, 0), index(afterRowCount - 1, columnCount() - 1));
        }
    }

    m_lastOffset = afterOffset;
    m_lastVisibleCount = afterRowCount;

    static quint64 s_batchMetricCount = 0;
    ++s_batchMetricCount;
    if (shouldLogHotPath(s_batchMetricCount)) {
        qDebug() << "[ExpertModel][BatchMetrics]"
                 << "batch=" << static_cast<qulonglong>(pendingPackets.size())
                 << "pendingBefore=" << static_cast<qulonglong>(pendingBefore)
                 << "pendingAfter=0"
                 << "visibleChanged=" << visibleChanged
                 << "structureChanged=" << (afterRowCount != beforeRowCount)
                 << "offsetDelta=" << (afterOffset - beforeOffset)
                 << "newRowsRange=[" << newRowsStart << "," << newRowsEnd << "]"
                 << "elapsedMs=" << timer.elapsed();
    }

    emit packetsUpdated();
}

void ExpertTableModel::setHideKeepAlive(bool hide)
{
    if (m_hideKeepAlive != hide) {
        m_hideKeepAlive = hide;
        // 閲嶆柊搴旂敤杩囨护鍣?
        setFilter(m_filterSrc, m_filterDst, m_filterProto);
    }
}

PacketSummary ExpertTableModel::getPacket(int row) const
{
    if (!m_manager || row < 0 || row >= rowCount()) return PacketSummary();

    if (m_isFiltering) {
        if (row >= m_filteredIndices.size()) return PacketSummary();
        const int actualRow = m_filteredIndices[row];
        if (actualRow >= static_cast<int>(m_manager->count())) return PacketSummary();
        return m_manager->getAt(actualRow);
    }
    if (row >= m_liveWindowCache.size()) return PacketSummary();
    return m_liveWindowCache.at(row);
}

QString ExpertTableModel::getRowText(int row) const
{
    PacketSummary pkt = getPacket(row);
    if (pkt.frameNumber == 0 && pkt.protocol.isEmpty()) return "";

    return QString("%1\t%2\t%3\t%4\t%5\t%6\t%7")
        .arg(pkt.frameNumber)
        .arg(QString::number(pkt.timestamp, 'f', 6))
        .arg(pkt.srcIp)
        .arg(pkt.dstIp)
        .arg(pkt.protocol)
        .arg(pkt.length)
        .arg(pkt.info);
}

} // namespace nccs
