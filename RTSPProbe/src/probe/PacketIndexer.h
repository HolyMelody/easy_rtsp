#ifndef PACKET_INDEXER_H
#define PACKET_INDEXER_H

#include <QString>
#include <QFile>
#include <QHash>
#include <QQueue>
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

    // 杩藉姞鍐欏叆璇︽儏鏁版嵁锛屽苟鏇存柊绱㈠紩
    bool appendPacket(quint64 frame_id, const QByteArray& detailJson);

    // 鑾峰彇璇︽儏鏁版嵁
    QByteArray getPacketDetail(quint64 frame_id);

    // 鍔犺浇宸叉湁绱㈠紩锛堟湇鍔″惎鍔ㄦ垨鎭㈠鏃讹級
    bool loadIndex();

private:
    static constexpr int MAX_INDEX_CACHE = 20000;

    QString m_idxPath;
    QString m_pdataPath;
    QFile m_idxFile;
    QFile m_pdataFile;
    
    QHash<quint64, PacketIndexItem> m_indexMap;
    QQueue<quint64> m_indexOrder;
    QMutex m_mutex;
};

#endif // PACKET_INDEXER_H
