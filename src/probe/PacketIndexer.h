#ifndef PACKET_INDEXER_H
#define PACKET_INDEXER_H

#include <QString>
#include <QFile>
#include <QHash>
#include <QDataStream>
#include <QMutex>

#pragma pack(push, 1)
struct PacketIndexItem {
    quint64 frame_id;
    quint64 offset;
    quint32 length;
};
#pragma pack(pop)

class PacketIndexer {
public:
    PacketIndexer();
    ~PacketIndexer();

    bool open(const QString& baseFilePath);
    void close();

    // 追加写入详情数据，并更新索引
    bool appendPacket(quint64 frame_id, const QByteArray& detailJson);

    // 获取详情数据
    QByteArray getPacketDetail(quint64 frame_id);

    // 加载已有索引（服务启动或恢复时）
    bool loadIndex();

private:
    QString m_idxPath;
    QString m_pdataPath;
    QFile m_idxFile;
    QFile m_pdataFile;
    
    QHash<quint64, PacketIndexItem> m_indexMap;
    QMutex m_mutex;
};

#endif // PACKET_INDEXER_H
