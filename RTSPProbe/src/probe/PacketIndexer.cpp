#include "PacketIndexer.h"
#include <QDebug>

PacketIndexer::PacketIndexer() {
}

PacketIndexer::~PacketIndexer() {
    close();
}

bool PacketIndexer::open(const QString& baseFilePath) {
    m_idxPath = baseFilePath + ".idx";
    m_pdataPath = baseFilePath + ".pdata";

    // 缁堟瀬淇锛氭瘡娆″惎鍔ㄦ椂寮哄埗娓呴櫎鏃ф暟鎹枃浠讹紝闃叉璺ㄤ細璇濇暟鎹薄鏌撳鑷?JSON 绮樺寘
    QFile::remove(m_idxPath);
    QFile::remove(m_pdataPath);

    m_idxFile.setFileName(m_idxPath);
    m_pdataFile.setFileName(m_pdataPath);

    if (!m_idxFile.open(QIODevice::ReadWrite | QIODevice::Append)) {
        qCritical() << "Failed to open index file:" << m_idxPath;
        return false;
    }

    if (!m_pdataFile.open(QIODevice::ReadWrite | QIODevice::Append)) {
        qCritical() << "Failed to open data file:" << m_pdataPath;
        m_idxFile.close();
        return false;
    }

    return loadIndex();
}

void PacketIndexer::close() {
    QMutexLocker locker(&m_mutex);
    if (m_idxFile.isOpen()) m_idxFile.close();
    if (m_pdataFile.isOpen()) m_pdataFile.close();
    m_indexMap.clear();
}

bool PacketIndexer::appendPacket(quint64 frame_id, const QByteArray& detailJson) {
    QMutexLocker locker(&m_mutex);
    
    if (!m_idxFile.isOpen() || !m_pdataFile.isOpen()) return false;

    // Current pdata offset.
    quint64 offset = m_pdataFile.size();
    quint32 length = detailJson.size();

    // 鍐欏叆 pdata
    if (m_pdataFile.write(detailJson) != length) {
        qCritical() << "Failed to write detail to pdata";
        return false;
    }

    // 鏋勯€犵储寮曢」
    PacketIndexItem item;
    item.frame_id = frame_id;
    item.offset = offset;
    item.length = length;

    // 鍐欏叆 idx
    if (m_idxFile.write(reinterpret_cast<const char*>(&item), sizeof(PacketIndexItem)) != sizeof(PacketIndexItem)) {
        qCritical() << "Failed to write index to idx";
        return false;
    }

    // 鏇存柊鍐呭瓨鏄犲皠
    m_indexMap.insert(frame_id, item);
    m_indexOrder.enqueue(frame_id);
    while (m_indexOrder.size() > MAX_INDEX_CACHE) {
        const quint64 oldest = m_indexOrder.dequeue();
        if (oldest != frame_id) {
            m_indexMap.remove(oldest);
        }
    }

    return true;
}

QByteArray PacketIndexer::getPacketDetail(quint64 frame_id) {
    QMutexLocker locker(&m_mutex);
    
    PacketIndexItem item{};
    bool foundInMemory = m_indexMap.contains(frame_id);
    if (foundInMemory) {
        item = m_indexMap.value(frame_id);
    } else if (m_idxFile.isOpen()) {
        // Fallback: scan index file on demand so memory can stay bounded even
        // during very long captures.
        m_idxFile.flush();
        if (!m_idxFile.seek(0)) {
            return QByteArray();
        }
        while (!m_idxFile.atEnd()) {
            if (m_idxFile.read(reinterpret_cast<char*>(&item), sizeof(PacketIndexItem)) != sizeof(PacketIndexItem)) {
                break;
            }
            if (item.frame_id == frame_id) {
                foundInMemory = true;
                break;
            }
        }
        if (!foundInMemory) {
            return QByteArray();
        }
    } else {
        return QByteArray();
    }
    
    if (!m_pdataFile.seek(item.offset)) {
        qCritical() << "Failed to seek to offset" << item.offset << "for frame" << frame_id;
        return QByteArray();
    }

    return m_pdataFile.read(item.length);
}

bool PacketIndexer::loadIndex() {
    QMutexLocker locker(&m_mutex);
    
    m_indexMap.clear();
    m_indexOrder.clear();
    
    if (!m_idxFile.isOpen()) return false;

    // 閲嶇疆璇诲彇浣嶇疆
    m_idxFile.seek(0);
    
    qint64 fileSize = m_idxFile.size();
    int itemCount = fileSize / sizeof(PacketIndexItem);
    
    for (int i = 0; i < itemCount; ++i) {
        PacketIndexItem item;
        if (m_idxFile.read(reinterpret_cast<char*>(&item), sizeof(PacketIndexItem)) == sizeof(PacketIndexItem)) {
            m_indexMap.insert(item.frame_id, item);
            m_indexOrder.enqueue(item.frame_id);
            while (m_indexOrder.size() > MAX_INDEX_CACHE) {
                const quint64 oldest = m_indexOrder.dequeue();
                if (oldest != item.frame_id) {
                    m_indexMap.remove(oldest);
                }
            }
        }
    }

    qDebug() << "Loaded" << m_indexMap.size() << "packet indices from" << m_idxPath;
    
    // 鎭㈠杩藉姞浣嶇疆
    m_idxFile.seek(fileSize);
    
    return true;
}
