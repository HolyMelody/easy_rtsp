#include "ExpertTableModel.h"
#include <QColor>
#include <QBrush>
#include <QThread>

#include <QMap>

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
    // [鏆村姏閿佹] 鍐荤粨鏃跺己鍒惰繑鍥炲揩鐓у亸绉伙紝缁濆闈欐
    if (m_frozen) {
        return (m_frozenOffset >= 0) ? m_frozenOffset : 0;
    }
    
    if (m_isFiltering) return 0; // 绛涢€夋ā寮忎笉浣跨敤婊戝姩鍋忕Щ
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
                QString prefix = "";
                if (pkt.status == 1) {
                    prefix = "[L] ";
                } else if (pkt.status == 2) {
                    prefix = "[D] ";
                } else if (pkt.status == 3) {
                    prefix = "[Duplicate] ";
                }

                // 澧炲姞涓㈠寘闂撮殧缁熻 (Sprint 4 鍙鍖栧己鍖?
                if (pkt.protocol == "RTP" && pkt.rtpSeq > 0) {
                    static QMap<QString, uint16_t> s_lastSeqs;
                    // 閫氳繃绠€鍗曠殑闈欐€佺紦瀛樺姣斾笂涓€涓寘鐨勫簭鍙?
                    // 浠呯敤浜庤瑙夊睍绀猴紝鐪熸鐨勯€昏緫鍦ㄥ悗绔?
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

                // 1. 浼樺厛鏄剧ず璇︽儏瑙ｆ瀽缂撳瓨
                if (m_smartInfoCache.contains(pkt.frameNumber)) {
                    return prefix + m_smartInfoCache[pkt.frameNumber];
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
        
        // 濡傛灉姝ｅ湪绛涢€夛紝瀹炴椂灏嗙鍚堟潯浠剁殑鍖呯储寮曞姞鍏?m_filteredIndices
        if (m_isFiltering && m_manager) {
            bool match = true;
            if (!m_filterSrc.isEmpty() && !packet.srcIp.contains(m_filterSrc, Qt::CaseInsensitive)) match = false;
            if (match && !m_filterDst.isEmpty() && !packet.dstIp.contains(m_filterDst, Qt::CaseInsensitive)) match = false;
            if (match && !m_filterProto.isEmpty() && !packet.protocol.contains(m_filterProto, Qt::CaseInsensitive)) match = false;
            
            if (match) {
                // 绱㈠紩鏄綋鍓?manager 鐨勬€绘暟锛堝噺1锛屽洜涓?manager 宸茬粡鍔犺繘鍘讳簡锛?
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
            // 鍏ㄩ噺绛涢€夛紝纭繚鍘嗗彶鍏抽敭淇′护锛堝 OPTIONS/DESCRIBE锛変笉琚紡鎺?
            for (int i = 0; i < total; ++i) {
                PacketSummary pkt = m_manager->getAt(i);
                
                // KeepAlive 杩囨护閫昏緫 (Noise Reduction)
                if (m_hideKeepAlive && pkt.isKeepAlive) {
                    continue;
                }

                bool match = true;
                
                // 涓ユ牸鏂瑰悜鍖归厤閫昏緫 (婧愬湴鍧€鍖归厤)
                if (!m_filterSrc.isEmpty()) {
                    if (pkt.srcIp != m_filterSrc && !pkt.srcIp.contains(m_filterSrc)) {
                        match = false;
                    }
                }
                // 涓ユ牸鏂瑰悜鍖归厤閫昏緫 (鐩殑鍦板潃鍖归厤)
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

    // 鏍稿績淇锛氬鏋滃凡鍐荤粨锛屼弗绂佸彂灏勪换浣曚俊鍙凤紝褰诲簳闅旂 View
    if (m_frozen) {
        m_pendingPackets.clear();
        return;
    }

    // 鍏抽敭淇锛氬嵆渚挎鍦ㄧ瓫閫夛紝涔熻鍙戝皠淇″彿锛屼互渚?UI 鏇存柊鎶ユ枃鎬绘暟鍜岄ゼ鍥?
    if (m_isFiltering) {
        size_t totalCount = m_manager->count();
        size_t newCount = m_pendingPackets.size();
        int startIdx = static_cast<int>(totalCount - newCount);
        
        for (int i = 0; i < static_cast<int>(newCount); ++i) {
            int actualIdx = startIdx + i;
            PacketSummary pkt = m_manager->getAt(actualIdx);
            
            // KeepAlive 杩囨护閫昏緫
            if (m_hideKeepAlive && pkt.isKeepAlive) {
                continue;
            }

            bool match = true;
            // 涓ユ牸鏂瑰悜鍖归厤閫昏緫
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
        
        // 娉ㄦ剰锛氫笉杩斿洖锛岀户缁墽琛屼笅闈㈢殑淇″彿鍙戝皠
    }

    // 浣跨敤 layoutAboutToBeChanged/layoutChanged 寮哄埗 View 閲嶆柊鍔犺浇鍙鍖哄煙
    emit layoutAboutToBeChanged();
    m_pendingPackets.clear(); 
    emit layoutChanged();
    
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
