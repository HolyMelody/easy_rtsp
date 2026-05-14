#pragma once

#include <QObject>
#include <QMutex>
#include <QTimer>
#include <QVector>

#include "TSharkProcess.h"

namespace nccs {

class TSharkBatchDispatcher : public QObject {
    Q_OBJECT

public:
    explicit TSharkBatchDispatcher(QObject* parent = nullptr);

    void start(int intervalMs);
    void stop();
    void setInterval(int intervalMs);
    void setMaxPendingPackets(int count);
    void setStopped(bool stopped);
    void clear();
    void enqueue(const TSharkPacket& packet);

signals:
    void packetsReady(const QVector<nccs::TSharkPacket>& packets);

private slots:
    void flush();

private:
    QVector<TSharkPacket> m_pendingPackets;
    QMutex m_pendingMutex;
    QTimer m_flushTimer;
    quint64 m_dropCount = 0;
    int m_maxPendingPackets = 20000;
    bool m_stopped = false;
};

} // namespace nccs
