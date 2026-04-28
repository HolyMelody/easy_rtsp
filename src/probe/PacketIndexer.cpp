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

    // 终极修复：每次启动时强制清除旧数据文件，防止跨会话数据污染导致 JSON 粘包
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

    // 获取当前 pdata 偏移量
    quint64 offset = m_pdataFile.size();
    quint32 length = detailJson.size();

    // 写入 pdata
    if (m_pdataFile.write(detailJson) != length) {
        qCritical() << "Failed to write detail to pdata";
        return false;
    }
    m_pdataFile.flush();

    // 构造索引项
    PacketIndexItem item;
    item.frame_id = frame_id;
    item.offset = offset;
    item.length = length;

    // 写入 idx
    if (m_idxFile.write(reinterpret_cast<const char*>(&item), sizeof(PacketIndexItem)) != sizeof(PacketIndexItem)) {
        qCritical() << "Failed to write index to idx";
        return false;
    }
    m_idxFile.flush();

    // 更新内存映射
    m_indexMap.insert(frame_id, item);

    return true;
}

QByteArray PacketIndexer::getPacketDetail(quint64 frame_id) {
    QMutexLocker locker(&m_mutex);
    
    if (!m_indexMap.contains(frame_id)) {
        return QByteArray();
    }

    PacketIndexItem item = m_indexMap.value(frame_id);
    
    if (!m_pdataFile.seek(item.offset)) {
        qCritical() << "Failed to seek to offset" << item.offset << "for frame" << frame_id;
        return QByteArray();
    }

    return m_pdataFile.read(item.length);
}

bool PacketIndexer::loadIndex() {
    QMutexLocker locker(&m_mutex);
    
    m_indexMap.clear();
    
    if (!m_idxFile.isOpen()) return false;

    // 重置读取位置
    m_idxFile.seek(0);
    
    qint64 fileSize = m_idxFile.size();
    int itemCount = fileSize / sizeof(PacketIndexItem);
    
    for (int i = 0; i < itemCount; ++i) {
        PacketIndexItem item;
        if (m_idxFile.read(reinterpret_cast<char*>(&item), sizeof(PacketIndexItem)) == sizeof(PacketIndexItem)) {
            m_indexMap.insert(item.frame_id, item);
        }
    }

    qDebug() << "Loaded" << m_indexMap.size() << "packet indices from" << m_idxPath;
    
    // 恢复追加位置
    m_idxFile.seek(fileSize);
    
    return true;
}
