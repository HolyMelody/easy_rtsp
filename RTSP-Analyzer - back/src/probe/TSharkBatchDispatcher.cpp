#include "TSharkBatchDispatcher.h"

#include <QDebug>

namespace nccs {

TSharkBatchDispatcher::TSharkBatchDispatcher(QObject* parent)
    : QObject(parent)
{
    m_flushTimer.setTimerType(Qt::CoarseTimer);
    connect(&m_flushTimer, &QTimer::timeout, this, &TSharkBatchDispatcher::flush);
}

void TSharkBatchDispatcher::start(int intervalMs)
{
    setInterval(intervalMs);
    m_stopped = false;
    if (!m_flushTimer.isActive()) {
        m_flushTimer.start();
    }
}

void TSharkBatchDispatcher::stop()
{
    m_flushTimer.stop();
    setStopped(true);
}

void TSharkBatchDispatcher::setInterval(int intervalMs)
{
    if (intervalMs <= 0) {
        intervalMs = 50;
    }
    m_flushTimer.setInterval(intervalMs);
}

void TSharkBatchDispatcher::setMaxPendingPackets(int count)
{
    if (count > 0) {
        m_maxPendingPackets = count;
    }
}

void TSharkBatchDispatcher::setStopped(bool stopped)
{
    QMutexLocker locker(&m_pendingMutex);
    m_stopped = stopped;
    if (m_stopped) {
        m_pendingPackets.clear();
    }
}

void TSharkBatchDispatcher::clear()
{
    QMutexLocker locker(&m_pendingMutex);
    m_pendingPackets.clear();
}

void TSharkBatchDispatcher::enqueue(const TSharkPacket& packet)
{
    QMutexLocker locker(&m_pendingMutex);
    if (m_stopped) {
        return;
    }
    m_pendingPackets.append(packet);
    if (m_pendingPackets.size() > m_maxPendingPackets) {
        m_pendingPackets.removeFirst();
        ++m_dropCount;
    }
}

void TSharkBatchDispatcher::flush()
{
    QVector<TSharkPacket> batch;
    {
        QMutexLocker locker(&m_pendingMutex);
        if (m_stopped) {
            m_pendingPackets.clear();
            return;
        }
        batch.swap(m_pendingPackets);
    }

    if (!batch.isEmpty()) {
        emit packetsReady(batch);
    }

    static int logCounter = 0;
    if (++logCounter % 10 == 0) {
        qDebug() << "[PERF][P1] flush batchSize=" << batch.size()
                 << "drop=" << m_dropCount;
    }
}

} // namespace nccs
