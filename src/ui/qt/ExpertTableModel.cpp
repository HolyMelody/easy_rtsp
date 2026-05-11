#include "ExpertTableModel.h"
#include <QColor>
#include <QBrush>
#include <QThread>

#include <QMap>

namespace nccs {
extern QMap<uint64_t, QString> s_smartInfoCache;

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
    // [暴力锁死] 冻结时强制返回快照偏移，绝对静止
    if (m_frozen) {
        return (m_frozenOffset >= 0) ? m_frozenOffset : 0;
    }
    
    if (m_isFiltering) return 0; // 筛选模式不使用滑动偏移
    if (!m_manager) return 0;
    size_t total = m_manager->count();
    if (total <= MAX_VISIBLE_ROWS) return 0;
    return static_cast<int>(total - MAX_VISIBLE_ROWS);
}

int ExpertTableModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) return 0;
    
    // [暴力锁死] 冻结时强制返回快照行数，无论是否在筛选
    if (m_frozen) {
        return (m_frozenRowCount >= 0) ? m_frozenRowCount : 0;
    }
    
    if (!m_manager) return 0;
    if (m_isFiltering) return m_filteredIndices.size();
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

    int rowCountInView = rowCount();
    if (index.row() >= rowCountInView) return QVariant();

    PacketSummary pkt;
    // [终极锁死] 如果已冻结，直接从物理缓存中取数，完全无视底层 manager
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
        } else {
            actualRow = visibleOffset() + index.row();
        }
        
        if (actualRow >= static_cast<int>(m_manager->count())) return QVariant();
        pkt = m_manager->getAt(actualRow);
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
        // 协议背景染色，提高可读性
        if (pkt.protocol == "RTSP") return QBrush(QColor("#E1F5FE")); // 浅蓝
        if (pkt.protocol == "SDP")  return QBrush(QColor("#F3E5F5")); // 浅紫
        if (pkt.protocol == "RTCP") return QBrush(QColor("#FFF3E0")); // 浅橙
        return QVariant();
    }
    
    if (role == Qt::ForegroundRole) {
        if (pkt.status == 1) return QBrush(QColor(Qt::red)); // 丢包红色
        if (pkt.status == 2) return QBrush(QColor(Qt::darkYellow)); // 乱序深黄
        
        if (index.column() == 4) { // Protocol coloring (文字颜色)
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
                QString prefix = "";
                if (pkt.status == 1) {
                    prefix = "[L] ";
                } else if (pkt.status == 2) {
                    prefix = "[D] ";
                } else if (pkt.status == 3) {
                    prefix = "[Duplicate] ";
                }

                // 增加丢包间隔统计 (Sprint 4 可视化强化)
                if (pkt.protocol == "RTP" && pkt.rtpSeq > 0) {
                    static QMap<QString, uint16_t> s_lastSeqs;
                    // 通过简单的静态缓存对比上一个包的序号
                    // 仅用于视觉展示，真正的逻辑在后端
                    QString key = pkt.srcIp + ":" + pkt.dstIp;
                    uint16_t last = s_lastSeqs.value(key, 0);
                    if (last > 0) {
                        int diff = (int16_t)(pkt.rtpSeq - last);
                        if (diff > 1 && diff < 1000) {
                            prefix += QString("[Loss:%1] ").arg(diff - 1);
                        }
                    }
                    s_lastSeqs[key] = pkt.rtpSeq;
                }

                // 1. 优先显示详情解析缓存
                if (s_smartInfoCache.contains(pkt.frameNumber)) {
                    return prefix + s_smartInfoCache[pkt.frameNumber];
                }
                
    // 2. 如果没有详情 Cache，根据协议和长度进行“人话”自推导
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
        
        // 如果正在筛选，实时将符合条件的包索引加入 m_filteredIndices
        if (m_isFiltering && m_manager) {
            bool match = true;
            if (!m_filterSrc.isEmpty() && !packet.srcIp.contains(m_filterSrc, Qt::CaseInsensitive)) match = false;
            if (match && !m_filterDst.isEmpty() && !packet.dstIp.contains(m_filterDst, Qt::CaseInsensitive)) match = false;
            if (match && !m_filterProto.isEmpty() && !packet.protocol.contains(m_filterProto, Qt::CaseInsensitive)) match = false;
            
            if (match) {
                // 索引是当前 manager 的总数（减1，因为 manager 已经加进去了）
                m_filteredIndices.append(static_cast<int>(m_manager->count()) - 1);
            }
        }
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
    beginResetModel();
    endResetModel();
}

void ExpertTableModel::forceRefresh()
{
    emit layoutAboutToBeChanged();
    emit layoutChanged();
}

void ExpertTableModel::updateRow(uint64_t frameNumber)
{
    emit layoutAboutToBeChanged();
    emit layoutChanged();
}

void ExpertTableModel::setFrozen(bool frozen)
{
    if (frozen && !m_frozen) {
        // 1. 物理镜像克隆当前可见的所有数据
        m_frozenDataCache.clear();
        m_frozenFilteredIndices.clear();
        
        // 获取当前视口的快照行数和偏移
        m_frozenRowCount = rowCount();
        m_frozenOffset = visibleOffset();

        if (m_isFiltering) {
            // 筛选模式下，row() 对应 m_filteredIndices 的下标
            for (int i = 0; i < m_filteredIndices.size(); ++i) {
                m_frozenDataCache.append(m_manager->getAt(m_filteredIndices[i]));
            }
        } else {
            // 非筛选模式下，row() 对应 [m_frozenOffset, m_frozenOffset + m_frozenRowCount)
            for (int i = 0; i < m_frozenRowCount; ++i) {
                m_frozenDataCache.append(m_manager->getAt(m_frozenOffset + i));
            }
        }
        
        // 2. [关键] 断开信号连接，彻底停止后台数据流入 Model
        if (m_manager) {
            disconnect(m_manager, &PacketIndexManager::packetAdded, this, &ExpertTableModel::onPacketAdded);
        }
        
        m_frozen = true;
        // 强制刷新一次，让 View 看到刚固化的数据
        forceRefresh();
    } else if (!frozen && m_frozen) {
        m_frozen = false;
        
        // 1. 恢复信号连接
        if (m_manager) {
            connect(m_manager, &PacketIndexManager::packetAdded, this, &ExpertTableModel::onPacketAdded, Qt::QueuedConnection);
        }
        
        m_frozenRowCount = -1;
        m_frozenOffset = -1;
        m_frozenDataCache.clear();
        m_frozenFilteredIndices.clear();
        forceRefresh();
    }
}

void ExpertTableModel::setFilter(const QString& src, const QString& dst, const QString& proto)
{
    m_filterSrc = src.trimmed();
    m_filterDst = dst.trimmed();
    m_filterProto = proto.trimmed();
    
    m_isFiltering = (!m_filterSrc.isEmpty() || !m_filterDst.isEmpty() || !m_filterProto.isEmpty());
    
    if (m_isFiltering) {
        m_filteredIndices.clear();
        if (m_manager) {
            int total = static_cast<int>(m_manager->count());
            // 全量筛选，确保历史关键信令（如 OPTIONS/DESCRIBE）不被漏掉
            for (int i = 0; i < total; ++i) {
                PacketSummary pkt = m_manager->getAt(i);
                
                // KeepAlive 过滤逻辑 (Noise Reduction)
                if (m_hideKeepAlive && pkt.isKeepAlive) {
                    continue;
                }

                bool match = true;
                
                // 严格方向匹配逻辑 (源地址匹配)
                if (!m_filterSrc.isEmpty()) {
                    if (pkt.srcIp != m_filterSrc && !pkt.srcIp.contains(m_filterSrc)) {
                        match = false;
                    }
                }
                // 严格方向匹配逻辑 (目的地址匹配)
                if (match && !m_filterDst.isEmpty()) {
                    if (pkt.dstIp != m_filterDst && !pkt.dstIp.contains(m_filterDst)) {
                        match = false;
                    }
                }
                if (match && !m_filterProto.isEmpty() && !pkt.protocol.contains(m_filterProto, Qt::CaseInsensitive)) {
                    match = false;
                }
                
                if (match) {
                    m_filteredIndices.append(i);
                }
            }
        }
    } else if (m_hideKeepAlive) {
        // [New] Noise Reduction when NOT filtering
        m_filteredIndices.clear();
        m_isFiltering = true; // Use filtered mode to hide keep-alives even without address filter
        if (m_manager) {
            int total = static_cast<int>(m_manager->count());
            for (int i = 0; i < total; ++i) {
                PacketSummary pkt = m_manager->getAt(i);
                if (!pkt.isKeepAlive) {
                    m_filteredIndices.append(i);
                }
            }
        }
    }
    
    qDebug() << "[ExpertModel] Filter Result: isFiltering=" << m_isFiltering 
             << "matchedCount=" << m_filteredIndices.size();
    
    beginResetModel();
    endResetModel();
}

void ExpertTableModel::processBatchUpdates()
{
    std::lock_guard<std::mutex> lock(m_pendingMutex);
    if (m_pendingPackets.empty()) return;

    // 核心修复：如果已冻结，严禁发射任何信号，彻底隔离 View
    if (m_frozen) {
        m_pendingPackets.clear();
        return;
    }

    // 关键修复：即便正在筛选，也要发射信号，以便 UI 更新报文总数和饼图
    if (m_isFiltering) {
        size_t totalCount = m_manager->count();
        size_t newCount = m_pendingPackets.size();
        int startIdx = static_cast<int>(totalCount - newCount);
        
        for (int i = 0; i < static_cast<int>(newCount); ++i) {
            int actualIdx = startIdx + i;
            PacketSummary pkt = m_manager->getAt(actualIdx);
            
            // KeepAlive 过滤逻辑
            if (m_hideKeepAlive && pkt.isKeepAlive) {
                continue;
            }

            bool match = true;
            // 严格方向匹配逻辑
            if (!m_filterSrc.isEmpty()) {
                if (pkt.srcIp != m_filterSrc && !pkt.srcIp.contains(m_filterSrc)) {
                    match = false;
                }
            }
            if (match && !m_filterDst.isEmpty()) {
                if (pkt.dstIp != m_filterDst && !pkt.dstIp.contains(m_filterDst)) {
                    match = false;
                }
            }
            if (match && !m_filterProto.isEmpty() && !pkt.protocol.contains(m_filterProto, Qt::CaseInsensitive)) match = false;
            
            if (match) {
                m_filteredIndices.append(actualIdx);
            }
        }
        
        // 注意：不返回，继续执行下面的信号发射
    }

    // 使用 layoutAboutToBeChanged/layoutChanged 强制 View 重新加载可见区域
    emit layoutAboutToBeChanged();
    m_pendingPackets.clear(); 
    emit layoutChanged();
    
    emit packetsUpdated();
}

void ExpertTableModel::setHideKeepAlive(bool hide)
{
    if (m_hideKeepAlive != hide) {
        m_hideKeepAlive = hide;
        // 重新应用过滤器
        setFilter(m_filterSrc, m_filterDst, m_filterProto);
    }
}

PacketSummary ExpertTableModel::getPacket(int row) const
{
    if (!m_manager || row < 0 || row >= rowCount()) return PacketSummary();

    int actualRow;
    if (m_isFiltering) {
        if (row >= m_filteredIndices.size()) return PacketSummary();
        actualRow = m_filteredIndices[row];
    } else {
        actualRow = visibleOffset() + row;
    }

    if (actualRow >= static_cast<int>(m_manager->count())) return PacketSummary();
    return m_manager->getAt(actualRow);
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
