#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QClipboard>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QListWidgetItem>
#include <QMenu>
#include <QRegularExpression>
#include <QTextStream>
#include <QTreeWidgetItem>
#include <QUrl>

#include "ModernMessageDialog.h"
#include "analysis/ReportExporter.h"
#include "analysis/ReportExporterMd.h"
#include "infrastructure/EnvironmentChecker.h"

namespace nccs {

namespace {

QString getFirstJsonString(const QJsonValue& value)
{
    if (value.isArray()) {
        const QJsonArray array = value.toArray();
        return array.isEmpty() ? QString() : getFirstJsonString(array.first());
    }
    return value.toVariant().toString();
}

QString formatHexDump(const QString& raw)
{
    QString hex = raw;
    hex.remove(QRegularExpression("[^0-9A-Fa-f]"));
    if (hex.isEmpty()) {
        return {};
    }

    QStringList bytes;
    for (int i = 0; i < hex.size(); i += 2) {
        bytes << hex.mid(i, 2).toUpper();
    }

    QStringList lines;
    for (int i = 0; i < bytes.size(); i += 16) {
        lines << bytes.mid(i, 16).join(' ');
    }
    return lines.join('\n');
}

QString stringifyJsonValue(const QJsonValue& value)
{
    switch (value.type()) {
    case QJsonValue::Null:
        return "null";
    case QJsonValue::Bool:
        return value.toBool() ? "true" : "false";
    case QJsonValue::Double:
        return QString::number(value.toDouble());
    case QJsonValue::String:
        return value.toString();
    case QJsonValue::Array:
        return QString("[%1 items]").arg(value.toArray().size());
    case QJsonValue::Object:
        return QString("{%1 keys}").arg(value.toObject().size());
    case QJsonValue::Undefined:
    default:
        return "<undefined>";
    }
}

QString prettifyFieldName(const QString& rawKey)
{
    static const QMap<QString, QString> dictionary = {
        {"method", "Request Method"},
        {"status_code", "Status Code"},
        {"seq", "RTP Sequence"},
        {"timestamp", "RTP Timestamp"},
        {"ssrc", "SSRC Identifier"},
        {"payload", "Payload Type"},
        {"marker", "Marker Bit"},
        {"subprotocol", "RTCP Type"},
        {"src", "Source IP"},
        {"dst", "Destination IP"},
        {"addr", "MAC Address"},
        {"src_resolved", "Source MAC"},
        {"dst_resolved", "Destination MAC"},
        {"time_relative", "Relative Time"},
        {"len", "Frame Length (Bytes)"},
        {"srcport", "Source Port"},
        {"dstport", "Destination Port"},
        {"flags_str", "TCP Flags"}
    };

    const QStringList parts = rawKey.split(QRegularExpression("[\\._]"), Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return rawKey;
    }

    const QString onePart = parts.constLast();
    if (dictionary.contains(onePart)) {
        return dictionary.value(onePart);
    }

    if (parts.size() >= 2) {
        const QString twoParts = parts.at(parts.size() - 2) + "_" + parts.constLast();
        if (dictionary.contains(twoParts)) {
            return dictionary.value(twoParts);
        }
    }

    return rawKey;
}

QString extractSummaryFromLayers(const QJsonObject& layers)
{
    if (layers.contains("rtsp")) {
        const QJsonObject rtsp = layers.value("rtsp").toObject();
        const QString method = getFirstJsonString(rtsp.value("rtsp_rtsp_method"));
        const QString status = getFirstJsonString(rtsp.value("rtsp_rtsp_status_code"));
        if (!method.isEmpty()) {
            return method;
        }
        if (!status.isEmpty()) {
            return "Reply: " + status;
        }
    }
    if (layers.contains("sdp")) {
        return "SDP Description";
    }
    if (layers.contains("rtp")) {
        const QJsonObject rtp = layers.value("rtp").toObject();
        const QString seq = getFirstJsonString(rtp.value("rtp_rtp_seq"));
        if (!seq.isEmpty()) {
            return "RTP Seq=" + seq;
        }
        return "RTP Payload";
    }
    if (layers.contains("rtcp")) {
        return "RTCP Report";
    }
    if (layers.contains("tcp")) {
        const QJsonObject tcp = layers.value("tcp").toObject();
        const QString flags = getFirstJsonString(tcp.value("tcp_tcp_flags_str"));
        if (flags.contains("RST", Qt::CaseInsensitive)) {
            return "TCP [RST]";
        }
        if (flags.contains("FIN", Qt::CaseInsensitive)) {
            return "TCP [FIN]";
        }
        return "TCP Data";
    }
    if (layers.contains("udp")) {
        return "UDP Payload";
    }
    if (layers.contains("data")) {
        return "Data Payload";
    }
    return "Packet Detail";
}

QString repairMangledJson(QString input)
{
    if (!input.startsWith('{') && !input.startsWith('[')) {
        const int firstBrace = qMax(input.indexOf('{'), input.indexOf('['));
        if (firstBrace > 0) {
            input = input.mid(firstBrace);
        }
    }

    int braceDepth = input.count('{') - input.count('}');
    int bracketDepth = input.count('[') - input.count(']');
    while (bracketDepth-- > 0) {
        input += ']';
    }
    while (braceDepth-- > 0) {
        input += '}';
    }
    return input;
}

QJsonObject extractLayersObject(const QJsonValue& value)
{
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        if (object.contains("_source") && object.value("_source").isObject()) {
            const QJsonObject source = object.value("_source").toObject();
            if (source.contains("layers") && source.value("layers").isObject()) {
                return source.value("layers").toObject();
            }
        }
        if (object.contains("layers") && object.value("layers").isObject()) {
            return object.value("layers").toObject();
        }

        const QStringList likelyProtocolKeys = {
            "frame", "eth", "ip", "ipv6", "tcp", "udp", "rtsp", "rtp", "rtcp", "sdp", "data"
        };
        for (const QString& key : likelyProtocolKeys) {
            if (object.contains(key)) {
                return object;
            }
        }

        for (auto it = object.begin(); it != object.end(); ++it) {
            const QJsonObject nested = extractLayersObject(it.value());
            if (!nested.isEmpty()) {
                return nested;
            }
        }
    } else if (value.isArray()) {
        const QJsonArray array = value.toArray();
        for (const QJsonValue& entry : array) {
            const QJsonObject nested = extractLayersObject(entry);
            if (!nested.isEmpty()) {
                return nested;
            }
        }
    }

    return {};
}

void appendProtocolTree(QTreeWidgetItem* parent, const QString& name, const QJsonValue& value)
{
    auto* item = new QTreeWidgetItem(parent);
    item->setText(0, name.isEmpty() ? QString("<root>") : prettifyFieldName(name));

    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        item->setText(1, QString("{%1 keys}").arg(object.size()));
        item->setForeground(0, QColor("#005a9e"));
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (it.key() == "frame_raw" || it.key() == "data_data_data") {
                continue;
            }
            appendProtocolTree(item, it.key(), it.value());
        }
        return;
    }

    if (value.isArray()) {
        const QJsonArray array = value.toArray();
        item->setText(1, QString("[%1 items]").arg(array.size()));
        for (qsizetype i = 0; i < array.size(); ++i) {
            appendProtocolTree(item, QString("[%1]").arg(i), array.at(i));
        }
        return;
    }

    const QString text = stringifyJsonValue(value);
    item->setText(1, text);
    item->setToolTip(0, text);
    item->setToolTip(1, text);
}

QString findHexCandidate(const QJsonValue& value, const QString& currentKey = {})
{
    if (value.isString()) {
        const QString text = value.toString().trimmed();
        const bool keySuggestsRaw = currentKey.contains("raw", Qt::CaseInsensitive) ||
                                    currentKey.contains("data", Qt::CaseInsensitive) ||
                                    currentKey.contains("payload", Qt::CaseInsensitive) ||
                                    currentKey.contains("hex", Qt::CaseInsensitive);
        QString sanitized = text;
        sanitized.remove(QRegularExpression("[^0-9A-Fa-f]"));
        const bool looksHex = QRegularExpression("^[0-9A-Fa-f:\\s]+$").match(text).hasMatch() &&
                              sanitized.size() >= 16;
        if (keySuggestsRaw && looksHex) {
            return value.toString();
        }
        return {};
    }

    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        const QStringList preferredKeys = {"frame_raw", "data_data_data", "data", "payload", "raw"};
        for (const auto& key : preferredKeys) {
            if (object.contains(key)) {
                const QString hit = findHexCandidate(object.value(key), key);
                if (!hit.isEmpty()) {
                    return hit;
                }
            }
        }
        for (auto it = object.begin(); it != object.end(); ++it) {
            const QString hit = findHexCandidate(it.value(), it.key());
            if (!hit.isEmpty()) {
                return hit;
            }
        }
    }

    if (value.isArray()) {
        const QJsonArray array = value.toArray();
        for (const auto& entry : array) {
            const QString hit = findHexCandidate(entry, currentKey);
            if (!hit.isEmpty()) {
                return hit;
            }
        }
    }

    return {};
}

QJsonDocument parsePacketDetailJson(const QString& rawJson, bool* repaired, QString* sanitized)
{
    QString cleanJson = rawJson;
    cleanJson.remove(QChar('\0'));
    cleanJson = cleanJson.trimmed();

    if (sanitized) {
        *sanitized = cleanJson;
    }

    if (cleanJson.isEmpty()) {
        return {};
    }

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(cleanJson.toUtf8(), &parseError);
    if (parseError.error == QJsonParseError::NoError) {
        return doc;
    }

    if (cleanJson.startsWith('"') && cleanJson.endsWith('"')) {
        QString unescaped = cleanJson.mid(1, cleanJson.size() - 2);
        unescaped.replace("\\\"", "\"");
        unescaped.replace("\\\\", "\\");
        cleanJson = unescaped.trimmed();
        doc = QJsonDocument::fromJson(cleanJson.toUtf8(), &parseError);
        if (parseError.error == QJsonParseError::NoError) {
            if (repaired) {
                *repaired = true;
            }
            if (sanitized) {
                *sanitized = cleanJson;
            }
            return doc;
        }
    }

    cleanJson = repairMangledJson(cleanJson);
    doc = QJsonDocument::fromJson(cleanJson.toUtf8(), &parseError);
    if (parseError.error == QJsonParseError::NoError) {
        if (repaired) {
            *repaired = true;
        }
        if (sanitized) {
            *sanitized = cleanJson;
        }
        return doc;
    }

    const int firstBrace = cleanJson.indexOf('{');
    const int lastBrace = cleanJson.lastIndexOf('}');
    if (firstBrace >= 0 && lastBrace > firstBrace) {
        const QString sliced = cleanJson.mid(firstBrace, lastBrace - firstBrace + 1);
        doc = QJsonDocument::fromJson(sliced.toUtf8(), &parseError);
        if (parseError.error == QJsonParseError::NoError) {
            if (repaired) {
                *repaired = true;
            }
            if (sanitized) {
                *sanitized = sliced;
            }
            return doc;
        }
    }

    return {};
}
} // namespace

void RTSPAnalysisPage::onPlayClicked()
{
    if (!m_urlInput || !m_analyzer || !m_videoWidget) {
        ModernMessageDialog::showError(this, "Initialization Error", "The analysis page is not fully initialized.");
        return;
    }

    const QString url = m_urlInput->text().trimmed();
    if (url.isEmpty()) {
        ModernMessageDialog::showWarning(this, "Invalid URL", "Please enter a valid RTSP URL.");
        return;
    }

    if (m_probeLinkageToggle && !m_probeLinkageToggle->isChecked()) {
        m_probeLinkageToggle->setChecked(true);
    }
    m_shouldBeConnected = !m_probeLinkageToggle || m_probeLinkageToggle->isChecked();

    const QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : QString("AUTO");
    proceedWithPlay(url, iface);
}

void RTSPAnalysisPage::proceedWithPlay(const QString& url, const QString& selectedIface)
{
    if (!m_analyzer || !m_videoWidget) {
        return;
    }

    if (m_signalingTable) {
        m_signalingTable->setRowCount(0);
    }
    if (m_sdpTranslationText) {
        m_sdpTranslationText->clear();
    }
    if (m_protocolTree) {
        m_protocolTree->clear();
    }
    if (m_hexView) {
        m_hexView->clear();
    }
    if (m_protocolPieWidget) {
        m_protocolPieWidget->clear();
    }

    m_signalingShadowLog.clear();
    m_anomalySnapshots.clear();
    m_tsharkDetailCache.clear();
    m_uiFrameToBackendFrame.clear();
    m_lastSdpInfo = SDPInfo();
    m_qosSamples.clear();
    m_gopHistory.clear();
    m_naluPendingQueue.clear();
    m_historicalDeductionKeys.clear();
    m_historicalDeductionDetails.clear();

    if (m_packetManager) {
        m_packetManager->clear();
        m_packetManager->resetSequence(0);
        m_packetManager->setForceOverwriteSequence(false);
    }
    if (m_expertModel) {
        m_expertModel->setFilter(QString(), QString(), QString());
        m_expertModel->forceRefresh();
    }

    if (m_statusLabel) {
        m_statusLabel->setText(QString("Connecting to %1").arg(url));
    }

    reconnectProbeSignals();
    m_analyzer->startAnalysis(url);
    m_videoWidget->play(url);
    m_isAnalyzing = true;

    if (m_playButton) {
        m_playButton->setEnabled(true);
    }

    const auto envStatus = EnvironmentChecker::checkAll();
    const bool canUseLocalCapture = envStatus.isAdmin && envStatus.tsharkAvailable && envStatus.npcapAvailable;
    if (canUseLocalCapture && m_probeLogView) {
        m_probeLogView->append("[INFO] Local capture prerequisites are ready.");
    }

    connect(m_analyzer, &RTSPAnalyzerThread::rtpPortDiscovered, this, [this, url](int port) {
        if (port <= 0 || !m_tshark || m_tshark->isRunning()) {
            return;
        }
        const QString host = QUrl(url).host();
        const QString iface = m_tshark->detectInterfaceForHost(host);
        if (!iface.isEmpty()) {
            m_tshark->startLiveCapture(iface, QString(), QString(), port);
        }
    }, Qt::SingleShotConnection);

    if (m_probeClient && m_probeClient->isConnected() && m_probeLinkageToggle && m_probeLinkageToggle->isChecked()) {
        QString iface = selectedIface;
        if (iface == "AUTO") {
            iface.clear();
        }
        if (iface.isEmpty() && m_tshark) {
            const QString host = QUrl(url).host();
            m_tshark->cacheInterfaceList();
            iface = m_tshark->detectInterfaceForHost(host);
        }
        m_probeClient->sendSubscribeDiagnosis();
        m_probeClient->sendStartCapture(url, iface);
    }
}

void RTSPAnalysisPage::onPauseClicked()
{
    if (!m_isAnalyzing) {
        return;
    }

    if (m_analyzer) {
        m_analyzer->stopAnalysis();
    }
    if (m_videoWidget) {
        m_videoWidget->stop();
    }
    if (m_tshark && m_tshark->isRunning()) {
        m_tshark->stopCapture();
    }
    if (m_probeClient && m_probeClient->isConnected()) {
        m_probeClient->sendStopCapture();
    }
    if (m_statusLabel) {
        m_statusLabel->setText("Stopped");
    }
    m_isAnalyzing = false;
}

void RTSPAnalysisPage::onExportJson()
{
    if (!m_analyzer || !m_urlInput) {
        return;
    }

    const QString filePath = QFileDialog::getSaveFileName(
        this,
        "Export JSON Report",
        QString("rtsp_analysis_%1.json").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "JSON Files (*.json)");

    if (filePath.isEmpty()) {
        return;
    }

    QMap<QString, double> protocolDistribution;
    if (m_packetManager) {
        const int total = static_cast<int>(m_packetManager->count());
        const int startIndex = qMax(0, total - 1000);
        for (int i = startIndex; i < total; ++i) {
            const auto packet = m_packetManager->getAt(i);
            protocolDistribution[packet.protocol] = protocolDistribution.value(packet.protocol, 0.0) + 1.0;
        }
    }

    const QVector<SignalingRecord> signalingRecords = m_analyzer->getSignalingRecords();
    const QVector<Anomaly> anomalies = m_analyzer->getAnomalies();
    const SDPInfo sdpInfo = m_lastSdpInfo.mediaStreams.isEmpty() ? m_analyzer->getSDPInfo() : m_lastSdpInfo;
    const ComplianceScore compliance = m_complianceScorer
        ? m_complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies)
        : ComplianceScore();
    const TransportHealthScore transport = m_transportScorer
        ? m_transportScorer->calculateScore(m_qosSamples)
        : TransportHealthScore();
    const CodecScore codec = m_codecScorer
        ? m_codecScorer->calculateScore(m_gopHistory, m_analyzer->getGopMetrics(), sdpInfo)
        : CodecScore();

    QString error;
    if (exportReportToJsonFile(filePath,
                               m_urlInput->text().trimmed(),
                               signalingRecords,
                               sdpInfo,
                               m_qosSamples,
                               anomalies,
                               compliance,
                               transport,
                               m_analyzer->getNaluRecords(),
                               protocolDistribution,
                               codec,
                               &error)) {
        ModernMessageDialog::showInfo(this, "Export Complete", QString("JSON report saved to:\n%1").arg(filePath));
    } else {
        ModernMessageDialog::showError(this, "Export Failed", error);
    }
}

void RTSPAnalysisPage::onExportMarkdown()
{
    if (m_analysisTabs && m_analysisTabs->currentWidget() == m_scoreDashboardWidget) {
        exportDashboardMarkdown();
        return;
    }

    if (!m_analyzer || !m_urlInput) {
        return;
    }

    const QString filePath = QFileDialog::getSaveFileName(
        this,
        "Export Markdown Report",
        QString("rtsp_analysis_%1.md").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "Markdown Files (*.md)");

    if (filePath.isEmpty()) {
        return;
    }

    QVector<PacketSummary> expertPackets;
    if (m_packetManager) {
        const size_t count = m_packetManager->count();
        expertPackets.reserve(static_cast<int>(count));
        for (size_t i = 0; i < count; ++i) {
            expertPackets.append(m_packetManager->getAt(i));
        }
    }

    QMap<QString, double> protocolDistribution;
    for (const auto& packet : expertPackets) {
        protocolDistribution[packet.protocol] = protocolDistribution.value(packet.protocol, 0.0) + 1.0;
    }

    const QVector<SignalingRecord> signalingRecords = m_analyzer->getSignalingRecords();
    const QVector<Anomaly> anomalies = m_analyzer->getAnomalies();
    const SDPInfo sdpInfo = m_lastSdpInfo.mediaStreams.isEmpty() ? m_analyzer->getSDPInfo() : m_lastSdpInfo;
    const ComplianceScore compliance = m_complianceScorer
        ? m_complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies)
        : ComplianceScore();
    const TransportHealthScore transport = m_transportScorer
        ? m_transportScorer->calculateScore(m_qosSamples)
        : TransportHealthScore();
    const CodecScore codec = m_codecScorer
        ? m_codecScorer->calculateScore(m_gopHistory, m_analyzer->getGopMetrics(), sdpInfo)
        : CodecScore();

    QString error;
    if (exportReportToMarkdownFile(filePath,
                                   m_urlInput->text().trimmed(),
                                   signalingRecords,
                                   sdpInfo,
                                   m_qosSamples,
                                   anomalies,
                                   compliance,
                                   transport,
                                   m_analyzer->getNaluRecords(),
                                   protocolDistribution,
                                   codec,
                                   expertPackets,
                                   m_signalingShadowLog,
                                   m_anomalySnapshots,
                                   &error)) {
        ModernMessageDialog::showInfo(this, "Export Complete", QString("Markdown report saved to:\n%1").arg(filePath));
    } else {
        ModernMessageDialog::showError(this, "Export Failed", error);
    }
}

void RTSPAnalysisPage::updateEnvironmentStatus()
{
    const auto status = EnvironmentChecker::checkAll();
    const auto setLabel = [](QLabel* label, bool ok, const QString& okText, const QString& badText) {
        if (!label) {
            return;
        }
        label->setText(ok ? okText : badText);
        label->setStyleSheet(ok ? "color:#107C10;font-weight:600;" : "color:#D13438;font-weight:600;");
    };

    setLabel(m_tsharkStatusLabel, status.tsharkAvailable, "Available", "Missing");
    setLabel(m_npcapStatusLabel, status.npcapAvailable, "Available", "Missing");

    if (m_probeSummaryLabel) {
        m_probeSummaryLabel->setText(status.isAdmin
            ? "Admin privileges detected"
            : "Admin privileges are required for local capture");
    }
}

void RTSPAnalysisPage::reconnectProbeSignals()
{
    if (!m_probeClient) {
        return;
    }

    disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, this, nullptr);
    connect(m_probeClient, &ProbeClient::packetSummaryReceived, this, [this](PacketSummary packet) {
        m_lastBackendDataTime = QDateTime::currentMSecsSinceEpoch();
        m_useBackendTruth = true;
        const uint64_t backendFrameId = packet.frameNumber;
        if (m_packetManager) {
            m_packetManager->addPacket(packet);
            m_uiFrameToBackendFrame[packet.frameNumber] = backendFrameId;
        }
    });

    disconnect(m_probeClient, &ProbeClient::packetDetailReceived, this, nullptr);
    connect(m_probeClient, &ProbeClient::packetDetailReceived, this, [this](uint64_t frameNumber, const QString& json) {
        bool repaired = false;
        QString sanitized;
        const QJsonDocument doc = parsePacketDetailJson(json, &repaired, &sanitized);
        if (doc.isObject()) {
            m_tsharkDetailCache[frameNumber] = doc.object();
        } else if (doc.isArray()) {
            const QJsonArray array = doc.array();
            if (!array.isEmpty() && array.first().isObject()) {
                m_tsharkDetailCache[frameNumber] = array.first().toObject();
            } else {
                QJsonObject wrapper;
                wrapper.insert("packet_detail", array);
                m_tsharkDetailCache[frameNumber] = wrapper;
            }
        }
        if (m_probeLogView) {
            m_probeLogView->append(QString("[DETAIL] Received packet detail for frame %1 (%2 bytes)%3")
                .arg(frameNumber)
                .arg(json.toUtf8().size())
                .arg(repaired ? " [repaired]" : ""));
        }
        if (m_lastRequestedDetailFrame == frameNumber) {
            renderDetailTree(frameNumber, json);
        }
    });
}

void RTSPAnalysisPage::onProbeSummaryReceived(const ProbeSummary& summary)
{
    m_lastBackendDataTime = QDateTime::currentMSecsSinceEpoch();
    m_useBackendTruth = true;

    if (m_ppsValLabel) {
        m_ppsValLabel->setText(QString::number(summary.pps, 'f', 1));
    }
    if (m_bitrateValLabel) {
        m_bitrateValLabel->setText(QString::number(summary.bitrateKbps, 'f', 1));
    }
    if (m_lossValLabel) {
        m_lossValLabel->setText(QString::number(summary.packetLossRate, 'f', 2));
    }
    if (m_jitterValLabel) {
        m_jitterValLabel->setText(QString::number(summary.jitterMs, 'f', 1));
    }
    if (m_probeSummaryLabel) {
        m_probeSummaryLabel->setText(QString("PPS %1 | Bitrate %2 kbps | Loss %3% | Jitter %4 ms")
            .arg(QString::number(summary.pps, 'f', 1))
            .arg(QString::number(summary.bitrateKbps, 'f', 1))
            .arg(QString::number(summary.packetLossRate, 'f', 2))
            .arg(QString::number(summary.jitterMs, 'f', 1)));
    }
}

void RTSPAnalysisPage::onAutoReconnectTick()
{
    if (m_probeClient && !m_probeClient->isConnected()) {
        m_probeClient->connectToProbe("127.0.0.1", 9999);
    }
}

void RTSPAnalysisPage::setDeductions(const QMap<QString, QString>& activeDeductions)
{
    if (!m_deductionList) {
        return;
    }

    for (auto it = activeDeductions.begin(); it != activeDeductions.end(); ++it) {
        m_historicalDeductionKeys.insert(it.key());
        m_historicalDeductionDetails[it.key()] = it.value();
    }

    m_deductionList->clear();
    if (m_historicalDeductionKeys.isEmpty()) {
        m_deductionList->addItem("No active deductions.");
        return;
    }

    QStringList allKeys = m_historicalDeductionKeys.values();
    allKeys.sort();
    for (const QString& key : allKeys) {
        const bool active = activeDeductions.contains(key);
        QString text = QString("%1: %2").arg(key, m_historicalDeductionDetails.value(key));
        if (!active) {
            text += " (history)";
        }
        auto* item = new QListWidgetItem(text, m_deductionList);
        item->setForeground(active ? QColor("#D13438") : QColor("#8E8E93"));
        if (active) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
    }
}

void RTSPAnalysisPage::setupDeductionContextMenu()
{
    if (!m_deductionList) {
        return;
    }
    QMenu menu(this);
    QAction* copyAllAction = menu.addAction("Copy All Recommendations");
    QAction* exportAction = menu.addAction("Export Assessment Report");
    connect(copyAllAction, &QAction::triggered, this, &RTSPAnalysisPage::copyDeductionsToClipboard);
    connect(exportAction, &QAction::triggered, this, &RTSPAnalysisPage::exportDashboardMarkdown);
    menu.exec(QCursor::pos());
}

void RTSPAnalysisPage::copyDeductionsToClipboard()
{
    if (m_historicalDeductionKeys.isEmpty()) {
        QGuiApplication::clipboard()->setText("No deductions recorded.");
        return;
    }

    QStringList allKeys = m_historicalDeductionKeys.values();
    allKeys.sort();

    QString text = "RTSP Assessment Recommendations\n";
    for (const QString& key : allKeys) {
        text += QString("- %1: %2\n").arg(key, m_historicalDeductionDetails.value(key));
    }
    QGuiApplication::clipboard()->setText(text);
    ModernMessageDialog::showInfo(this, "Copied", "Recommendations copied to the clipboard.");
}

void RTSPAnalysisPage::exportDashboardMarkdown()
{
    const QString filePath = QFileDialog::getSaveFileName(
        this,
        "Export Assessment Report",
        QString("rtsp_assessment_%1.md").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "Markdown Files (*.md)");

    if (filePath.isEmpty()) {
        return;
    }

    QString markdown;
    markdown += "# RTSP Assessment Report\n\n";
    markdown += QString("- Generated: %1\n").arg(QDateTime::currentDateTime().toString(Qt::ISODate));
    markdown += QString("- Target URL: %1\n").arg(m_urlInput ? m_urlInput->text() : QString("unknown"));
    markdown += QString("- Overall score: %1 (%2)\n\n")
        .arg(m_overallScoreLabel ? m_overallScoreLabel->text() : QString("n/a"),
             m_scoreCategoryLabel ? m_scoreCategoryLabel->text() : QString("n/a"));

    if (m_historicalDeductionKeys.isEmpty()) {
        markdown += "No deductions were recorded.\n";
    } else {
        markdown += "## Recommendations\n";
        QStringList allKeys = m_historicalDeductionKeys.values();
        allKeys.sort();
        for (const QString& key : allKeys) {
            markdown += QString("- **%1**: %2\n").arg(key, m_historicalDeductionDetails.value(key));
        }
        markdown += "\n";
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        ModernMessageDialog::showError(this, "Export Failed", file.errorString());
        return;
    }
    QTextStream out(&file);
    out << markdown;
    file.close();
    ModernMessageDialog::showInfo(this, "Export Complete", QString("Assessment report saved to:\n%1").arg(filePath));
}

void RTSPAnalysisPage::renderDetailTree(uint64_t frameId, const QString& json)
{
    if (!m_protocolTree || !m_hexView) {
        return;
    }

    m_protocolTree->clear();
    m_protocolTree->setColumnCount(2);
    m_protocolTree->setHeaderLabels({"Layer / Field", "Value"});
    m_hexView->clear();

    bool repaired = false;
    QString sanitized;
    const QJsonDocument doc = parsePacketDetailJson(json, &repaired, &sanitized);
    if (doc.isNull() || (!doc.isObject() && !doc.isArray())) {
        auto* root = new QTreeWidgetItem(m_protocolTree);
        root->setText(0, QString("Frame %1 Details").arg(frameId));
        root->setText(1, "Invalid JSON payload");
        root->setToolTip(1, "The probe returned malformed or non-JSON detail data.");
        m_hexView->setPlainText(sanitized.isEmpty() ? json : sanitized);
        if (m_probeLogView) {
            m_probeLogView->append(QString("[DETAIL] Failed to parse packet detail for frame %1")
                .arg(frameId)
            );
        }
        return;
    }

    const QJsonValue rootValue = doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array());
    const QJsonObject layers = extractLayersObject(rootValue);

    if (!layers.isEmpty()) {
        m_protocolTree->setHeaderLabel(
            QString("Protocol Analysis (Frame %1): %2%3")
                .arg(frameId)
                .arg(extractSummaryFromLayers(layers))
                .arg(repaired ? " [repaired]" : ""));

        for (auto it = layers.begin(); it != layers.end(); ++it) {
            if (it.key() == "frame_raw" || it.key() == "data_data_data") {
                continue;
            }
            appendProtocolTree(m_protocolTree->invisibleRootItem(), it.key(), it.value());
        }
    } else {
        auto* root = new QTreeWidgetItem(m_protocolTree);
        root->setText(0, QString("Frame %1 Details").arg(frameId));
        root->setText(1, doc.isObject() ? "object" : "array");

        if (doc.isObject()) {
            const QJsonObject object = doc.object();
            for (auto it = object.begin(); it != object.end(); ++it) {
                appendProtocolTree(root, it.key(), it.value());
            }
        } else {
            const QJsonArray array = doc.array();
            for (qsizetype i = 0; i < array.size(); ++i) {
                appendProtocolTree(root, QString("[%1]").arg(i), array.at(i));
            }
        }
    }

    const QJsonValue hexSearchRoot = !layers.isEmpty()
        ? QJsonValue(layers)
        : rootValue;
    const QString hexCandidate = findHexCandidate(hexSearchRoot);
    if (!hexCandidate.isEmpty()) {
        const QString formatted = formatHexDump(hexCandidate);
        m_hexView->setPlainText(formatted.isEmpty() ? hexCandidate : formatted);
    } else {
        m_hexView->setPlainText("No hexadecimal payload field was found in the probe detail response.");
    }

    m_protocolTree->expandToDepth(1);
    m_protocolTree->resizeColumnToContents(0);
}

void RTSPAnalysisPage::generateDemoData()
{
}

} // namespace nccs
