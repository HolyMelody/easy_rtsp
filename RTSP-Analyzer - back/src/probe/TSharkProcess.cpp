#include "TSharkProcess.h"
#include "TSharkBatchDispatcher.h"
#include "TSharkCommandBuilder.h"
#include "TSharkInterfaceResolver.h"
#include "TSharkJsonParser.h"
#include "TSharkParserWorker.h"
#include "TSharkProcessRunner.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>
#include <QStandardPaths>
#include <QVariant>

namespace nccs {

TSharkProcess::TSharkProcess(QObject* parent)
    : QObject(parent)
    , m_tsharkPath("tshark")
    , m_process(new QProcess(this))
    , m_batchDispatcher(new TSharkBatchDispatcher(this))
    , m_worker(new TSharkParserWorker())
    , m_workerThread(new QThread(this))
    , m_interfaceResolver(new TSharkInterfaceResolver())
{
    if (QStandardPaths::findExecutable(m_tsharkPath).isEmpty()) {
        const QString wiresharkTshark = QStringLiteral("C:/Program Files/Wireshark/tshark.exe");
        const QString wiresharkTsharkX86 = QStringLiteral("C:/Program Files (x86)/Wireshark/tshark.exe");
        if (QFileInfo::exists(wiresharkTshark)) {
            m_tsharkPath = wiresharkTshark;
        } else if (QFileInfo::exists(wiresharkTsharkX86)) {
            m_tsharkPath = wiresharkTsharkX86;
        }
    }

    m_interfaceResolver->setTSharkPath(m_tsharkPath);

    m_worker->moveToThread(m_workerThread);

    connect(m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &TSharkProcess::dataReceivedForWorker, m_worker, &TSharkParserWorker::processData);
    connect(this, &TSharkProcess::resetWorker, m_worker, &TSharkParserWorker::reset);

    connect(m_worker, &TSharkParserWorker::packetParsed, this, [this](const TSharkPacket& pkt) {
        const bool batchEnabled = qApp->property("expert.batch.enabled").isValid()
            ? qApp->property("expert.batch.enabled").toBool()
            : true;

        if (batchEnabled) {
            m_batchDispatcher->enqueue(pkt);
        } else {
            emit packetReceived(pkt);
        }
    });
    connect(m_batchDispatcher, &TSharkBatchDispatcher::packetsReady,
            this, &TSharkProcess::packetsReceivedBatch);

    m_workerThread->start();

    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &TSharkProcess::onProcessFinished);
    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &TSharkProcess::onReadyReadStandardOutput);
    connect(m_process, &QProcess::readyReadStandardError,
            this, &TSharkProcess::onReadyReadStandardError);

    const int interval = qApp->property("expert.batch.interval_ms").toInt();
    const bool batchEnabled = qApp->property("expert.batch.enabled").isValid()
        ? qApp->property("expert.batch.enabled").toBool()
        : true;
    if (batchEnabled) {
        m_batchDispatcher->start(interval);
    }
}

void TSharkProcess::setBatchInterval(int ms)
{
    m_batchDispatcher->setInterval(ms);
}

void TSharkProcess::setTSharkPath(const QString& path)
{
    m_tsharkPath = path;
    m_interfaceResolver->setTSharkPath(path);
}

bool TSharkProcess::analyzePcap(const QString& filePath, const QString& filter)
{
    if (!QFileInfo::exists(filePath)) {
        emit errorOccurred("Pcap file does not exist: " + filePath);
        return false;
    }

    stopCapture();
    m_isLiveCapture = false;
    m_outputBuffer.clear();

    const QStringList arguments = TSharkCommandBuilder::offlineAnalysisArgs(filePath, filter);
    qDebug() << "[TShark] Starting offline analysis:" << arguments.join(" ");

    QString error;
    if (!TSharkProcessRunner::start(m_process, m_tsharkPath, arguments, &error)) {
        emit errorOccurred(error);
        return false;
    }
    return true;
}

void TSharkProcess::setBufferSize(int mb)
{
    m_tsharkBufferSize = mb;
}

void TSharkProcess::setRingBufferSize(int count)
{
    m_maxPendingPackets = count;
    m_batchDispatcher->setMaxPendingPackets(count);
}

void TSharkProcess::cacheInterfaceList()
{
    m_interfaceResolver->cacheInterfaceList();
}

QString TSharkProcess::detectInterfaceForHost(const QString& hostIp)
{
    return m_interfaceResolver->detectInterfaceForHost(hostIp);
}

bool TSharkProcess::startLiveCapture(const QString& interfaceName, const QString& filter, const QString& savePath)
{
    if (interfaceName.trimmed().isEmpty()) {
        emit errorOccurred("No capture interface selected for live capture.");
        return false;
    }

    m_batchDispatcher->clear();
    emit resetWorker();

    m_userStopped = false;
    m_batchDispatcher->setStopped(false);

    if (m_process->state() != QProcess::NotRunning) {
        if (!m_process->waitForFinished(1000)) {
            m_process->kill();
            m_process->waitForFinished(500);
        }
    }

    m_isLiveCapture = true;
    m_lastPcapPath = savePath;
    m_outputBuffer.clear();
    m_liveLineBuffer.clear();

    const QStringList arguments = TSharkCommandBuilder::liveCaptureArgs(interfaceName, filter, m_tsharkBufferSize);
    if (arguments.isEmpty()) {
        emit errorOccurred("Live capture arguments could not be built because the interface name is empty.");
        return false;
    }
    qDebug() << "[TShark] Starting live capture:" << arguments.join(" ");

    QString error;
    if (!TSharkProcessRunner::start(m_process, m_tsharkPath, arguments, &error)) {
        emit errorOccurred(error);
        return false;
    }
    return true;
}

QString TSharkProcess::getPacketDetail(int frameNumber)
{
    if (m_lastPcapPath.isEmpty() || !QFileInfo::exists(m_lastPcapPath)) {
        return "{}";
    }

    QProcess proc;
    const QStringList args = TSharkCommandBuilder::packetDetailArgs(m_lastPcapPath, frameNumber);
    if (!TSharkProcessRunner::start(&proc, m_tsharkPath, args, nullptr) || !proc.waitForFinished(5000)) {
        return "{\"error\": \"TShark timeout or failed to start\"}";
    }

    return QString::fromUtf8(proc.readAllStandardOutput());
}

TSharkProcess::~TSharkProcess()
{
    stopCapture();
    m_batchDispatcher->stop();
    delete m_interfaceResolver;

    m_workerThread->quit();
    m_workerThread->wait(3000);
}

QStringList TSharkProcess::getInterfaceList() const
{
    return m_interfaceResolver->getInterfaceList();
}

void TSharkProcess::stopCapture()
{
    if (m_process->state() != QProcess::NotRunning) {
        m_userStopped = true;
        m_batchDispatcher->setStopped(true);
        TSharkProcessRunner::stop(m_process);
    }
}

bool TSharkProcess::isRunning() const
{
    return m_process->state() != QProcess::NotRunning;
}

void TSharkProcess::onReadyReadStandardOutput()
{
    if (m_isLiveCapture) {
        const QByteArray newData = m_process->readAllStandardOutput();
        if (!newData.isEmpty()) {
            qDebug() << "[TShark] Raw data received, size:" << newData.size() << "snippet:" << newData.left(100);
        }
        emit dataReceivedForWorker(newData);
    } else {
        m_outputBuffer.append(m_process->readAllStandardOutput());
    }
}

void TSharkProcess::onReadyReadStandardError()
{
    const QByteArray err = m_process->readAllStandardError();
    if (!err.isEmpty()) {
        qDebug() << "[TShark Error/Warning]" << err;
    }
}

void TSharkProcess::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_isLiveCapture) {
        if (m_userStopped) {
            qDebug() << "[TShark] Live capture stopped by user, exit code:" << exitCode;
            return;
        }

        if (exitStatus == QProcess::CrashExit) {
            emit errorOccurred("TShark live capture crashed");
            return;
        }

        if (exitCode != 0) {
            QString error = m_process->readAllStandardError();
            if (error.trimmed().isEmpty()) {
                error = "TShark live capture exited with code " + QString::number(exitCode);
            } else {
                error = "TShark live capture exited with code " + QString::number(exitCode) + ": " + error;
            }
            emit errorOccurred(error);
            return;
        }

        qDebug() << "[TShark] Live capture finished";
        return;
    }

    if (exitStatus == QProcess::CrashExit) {
        emit errorOccurred("TShark process crashed");
        return;
    }

    if (exitCode != 0) {
        const QString error = m_process->readAllStandardError();
        emit errorOccurred("TShark exited with code " + QString::number(exitCode) + ": " + error);
        return;
    }

    const QVector<TSharkPacket> packets = TSharkJsonParser::parsePackets(m_outputBuffer);
    emit analysisFinished(packets);
}

} // namespace nccs
