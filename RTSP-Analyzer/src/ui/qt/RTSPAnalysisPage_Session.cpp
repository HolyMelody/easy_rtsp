#include "RTSPAnalysisPage.h"

#include <QUrl>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalBlocker>
#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QScrollBar>
#include <QTextStream>
#include <QTreeWidgetItem>
#include <QTimer>

#include <climits>
#include <functional>
#include <memory>

#include "analysis/ScoresUpdater.h"
#include "infrastructure/EnvironmentChecker.h"
#include "infrastructure/settings/AiProviderSettingsStore.h"
#include "ui/qt/AiAnalysisOrchestrator.h"
#include "ui/qt/PacketDetailPresenter.h"

namespace nccs {

namespace {

QString naluTypeLabel(const NALUInfo& info)
{
    if (!info.typeName.isEmpty()) {
        return info.typeName;
    }
    switch (info.type) {
    case NALUType::SPS: return "SPS";
    case NALUType::PPS: return "PPS";
    case NALUType::VPS: return "VPS";
    case NALUType::IDR: return "IDR";
    case NALUType::Slice: return "Slice";
    case NALUType::P_Slice: return "P_Slice";
    case NALUType::B_Slice: return "B_Slice";
    case NALUType::SEI: return "SEI";
    case NALUType::Other: return "Other";
    case NALUType::Unknown:
    default:
        return "Unknown";
    }
}

QString packetHealthLabel(PacketSummary::Health health)
{
    switch (health) {
    case PacketSummary::HEALTHY: return "healthy";
    case PacketSummary::DAMAGED: return "damaged";
    case PacketSummary::CRITICAL: return "critical";
    default: return "unknown";
    }
}

QString truthSourceLabel(PacketSummary::TruthSource source)
{
    switch (source) {
    case PacketSummary::TSHARK: return "tshark";
    case PacketSummary::PROBE: return "probe";
    case PacketSummary::NONE:
    default:
        return "none";
    }
}

QString rtspStateFromRecord(const SignalingRecord& record)
{
    const QString method = record.method.trimmed().toUpper();
    if (method == "GET_PARAMETER") return "keepalive";
    if (record.statusCode >= 400) return "error";
    if (method == "OPTIONS") return "waiting_for_describe_response";
    if (method == "DESCRIBE" && record.statusCode >= 200 && record.statusCode < 300) return "waiting_for_setup_response";
    if (method == "SETUP" && record.statusCode >= 200 && record.statusCode < 300) return "waiting_for_play_response";
    if (method == "PLAY" && record.statusCode >= 200 && record.statusCode < 300) return "waiting_for_first_rtp";
    return "active";
}

QString confidenceLevelLabel(ConfidenceLevel level)
{
    switch (level) {
    case ConfidenceLevel::LevelA: return "level_a";
    case ConfidenceLevel::LevelB: return "level_b";
    case ConfidenceLevel::LevelC: return "level_c";
    default:
        return "unknown";
    }
}

QString deductionOwnershipLabel(const QString& key, const QString& detail)
{
    const QString composite = (key + " " + detail).toLower();
    if (composite.contains("transport") || composite.contains("packet") || composite.contains("jitter") || composite.contains("rtt")) {
        return "network_side";
    }
    if (composite.contains("gop") || composite.contains("nalu") || composite.contains("idr") || composite.contains("sps") ||
        composite.contains("pps") || composite.contains("vps") || composite.contains("codec")) {
        return "device_side";
    }
    if (composite.contains("rtsp") || composite.contains("sdp") || composite.contains("cseq") || composite.contains("session") ||
        composite.contains("options") || composite.contains("describe") || composite.contains("setup") ||
        composite.contains("play") || composite.contains("teardown")) {
        return "protocol_side";
    }
    return "mixed_or_unknown";
}

QString parameterSetModeLabel(ParameterSetMode mode)
{
    switch (mode) {
    case ParameterSetMode::InBand: return "in_band";
    case ParameterSetMode::OutOfBand: return "out_of_band";
    case ParameterSetMode::Hybrid: return "hybrid";
    case ParameterSetMode::Unknown:
    default:
        return "unknown";
    }
}

int boundedInt(const QJsonObject& object, const QString& key, int defaultValue, int minValue, int maxValue)
{
    const QJsonValue value = object.value(key);
    if (!value.isDouble()) {
        return defaultValue;
    }
    return qBound(minValue, value.toInt(defaultValue), maxValue);
}

bool boundedBool(const QJsonObject& object, const QString& key, bool defaultValue)
{
    const QJsonValue value = object.value(key);
    return value.isBool() ? value.toBool(defaultValue) : defaultValue;
}

QString boundedString(const QJsonObject& object, const QString& key, const QString& defaultValue = QString())
{
    const QJsonValue value = object.value(key);
    return value.isString() ? value.toString().trimmed() : defaultValue;
}

QJsonArray limitedArray(const QJsonArray& input, int limit)
{
    QJsonArray out;
    const int safeLimit = qMax(0, limit);
    for (int i = 0; i < input.size() && i < safeLimit; ++i) {
        out.append(input.at(i));
    }
    return out;
}

QJsonObject parseJsonObjectLoose(const QString& text, bool* ok = nullptr)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &error);
    const bool success = error.error == QJsonParseError::NoError && doc.isObject();
    if (ok) {
        *ok = success;
    }
    return success ? doc.object() : QJsonObject();
}

QJsonObject extractJsonObjectFromText(const QString& text, bool* ok = nullptr)
{
    const QString trimmed = text.trimmed();
    bool parsed = false;
    QJsonObject obj = parseJsonObjectLoose(trimmed, &parsed);
    if (parsed) {
        if (ok) {
            *ok = true;
        }
        return obj;
    }

    const int firstBrace = trimmed.indexOf('{');
    const int lastBrace = trimmed.lastIndexOf('}');
    if (firstBrace >= 0 && lastBrace > firstBrace) {
        obj = parseJsonObjectLoose(trimmed.mid(firstBrace, lastBrace - firstBrace + 1), &parsed);
        if (parsed) {
            if (ok) {
                *ok = true;
            }
            return obj;
        }
    }

    if (ok) {
        *ok = false;
    }
    return QJsonObject();
}

QString jsonArrayToCompactText(const QJsonArray& array)
{
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QJsonObject deductionToJson(const QString& key, const QString& detail, const ComplianceScore& compliance)
{
    const int separator = key.indexOf(": ");
    const QString category = separator > 0 ? key.left(separator) : key;
    const QString reason = separator > 0 ? key.mid(separator + 2) : key;
    QJsonObject obj;
    obj["key"] = key;
    obj["category"] = category;
    obj["reason"] = reason;
    obj["detail"] = detail;
    obj["confidence"] = confidenceLevelLabel(compliance.confidenceLevels.value(key, ConfidenceLevel::LevelC));
    obj["ownership"] = deductionOwnershipLabel(category, reason);
    obj["source_path"] = QString("assessment.compliance.deductionDetails.%1").arg(key);
    obj["source_hint"] = "ComplianceScorer::addDeduction";
    return obj;
}

QJsonObject qosSampleToJson(const RTPStats& stats)
{
    const double rtpLossRate = stats.totalPackets > 0
        ? stats.lostPackets * 100.0 / double(stats.totalPackets)
        : 0.0;
    const double appLossRate = stats.appTotalFramesExpected > 0
        ? stats.appLostFrames * 100.0 / double(stats.appTotalFramesExpected)
        : 0.0;

    QJsonObject obj;
    obj["total_packets"] = QString::number(stats.totalPackets);
    obj["lost_packets"] = QString::number(stats.lostPackets);
    obj["rtp_loss_rate_pct"] = rtpLossRate;
    obj["app_lost_frames"] = QString::number(stats.appLostFrames);
    obj["app_expected_frames"] = QString::number(stats.appTotalFramesExpected);
    obj["app_loss_rate_pct"] = appLossRate;
    obj["jitter_ms"] = stats.jitterMs;
    obj["bitrate_kbps"] = stats.bitrateKbps;
    obj["rtt_ms"] = stats.rttMs;
    obj["demuxed_packets"] = QString::number(stats.demuxedPackets);
    obj["decoded_frames"] = QString::number(stats.decodedFrames);
    obj["demux_lost_packets"] = QString::number(stats.demuxLostPackets);
    obj["corrupt_packets"] = QString::number(stats.corruptPackets);
    obj["last_rtp_timestamp"] = QString::number(stats.lastRTPTimestamp);
    obj["last_video_pts"] = QString::number(stats.lastVideoPTS);
    obj["last_audio_pts"] = QString::number(stats.lastAudioPTS);
    obj["av_sync_offset_ms"] = stats.avSyncOffsetMs;
    return obj;
}

void collectTreeLines(QTreeWidgetItem* item, int depth, QStringList& lines, int maxLines)
{
    if (!item || lines.size() >= maxLines) {
        return;
    }
    lines << QString(depth * 2, ' ') + item->text(0);
    for (int i = 0; i < item->childCount() && lines.size() < maxLines; ++i) {
        collectTreeLines(item->child(i), depth + 1, lines, maxLines);
    }
}

QVariantMap chatMessage(const QString& role, const QString& content, const QVariantMap& metadata = QVariantMap())
{
    QVariantMap message;
    message["role"] = role;
    message["content"] = content;
    message["timestamp"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    if (!metadata.isEmpty()) {
        message["metadata"] = metadata;
    }
    return message;
}

QString chatRoleLabel(const QString& role)
{
    if (role == "user") {
        return "You";
    }
    if (role == "assistant") {
        return "AI";
    }
    return "System";
}

QVariantMap diagnosisCardMetadata(const QJsonObject& context, const QString& statusText)
{
    QVariantMap metadata;
    metadata["card_type"] = "diagnosis_result";
    metadata["confidence_label"] = "Evidence-bound";
    metadata["confidence_note"] =
        "AI output is an explanation layer. Deterministic scores and captured evidence remain authoritative.";
    metadata["status"] = statusText;

    QVariantList sources;
    const QJsonArray evidenceSummary = context.value("evidence_summary").toArray();
    for (const QJsonValue& value : evidenceSummary) {
        const QJsonObject item = value.toObject();
        QVariantMap source;
        source["title"] = item.value("title").toString();
        source["source_type"] = item.value("source_type").toString();
        source["source_id"] = item.value("source_id").toString();
        source["confidence"] = item.value("confidence").toString();
        source["count"] = item.value("count").toInt();
        source["unit"] = item.value("unit").toString();
        sources.append(source);
    }
    metadata["sources"] = sources;
    return metadata;
}

QString diagnosisCardHtml(const QVariantMap& metadata)
{
    if (metadata.value("card_type").toString() != "diagnosis_result") {
        return QString();
    }

    QString html;
    html += "<div style='margin-top:10px;border-top:1px solid #E5E7EB;padding-top:8px;'>";
    html += "<div style='font-size:12px;font-weight:700;color:#374151;margin-bottom:4px;'>Confidence</div>";
    html += QString(
        "<div style='background:#EEF6FF;border:1px solid #BFDBFE;border-radius:6px;padding:7px 8px;color:#1F2937;'>"
        "<b>%1</b><br><span style='color:#4B5563;'>%2</span></div>")
        .arg(metadata.value("confidence_label").toString().toHtmlEscaped(),
             metadata.value("confidence_note").toString().toHtmlEscaped());

    const QString status = metadata.value("status").toString();
    if (!status.isEmpty()) {
        html += QString("<div style='font-size:12px;color:#6B7280;margin-top:6px;'>%1</div>")
            .arg(status.toHtmlEscaped());
    }

    const QVariantList sources = metadata.value("sources").toList();
    html += "<div style='font-size:12px;font-weight:700;color:#374151;margin:9px 0 4px 0;'>Sources</div>";
    if (sources.isEmpty()) {
        html += "<div style='color:#6B7280;'>No bounded evidence source was attached.</div>";
    } else {
        html += "<div style='display:block;'>";
        const int maxSources = qMin(6, sources.size());
        for (int i = 0; i < maxSources; ++i) {
            const QVariantMap source = sources.at(i).toMap();
            html += QString(
                "<div style='border:1px solid #E5E7EB;border-radius:6px;padding:6px 8px;margin:4px 0;background:#FFFFFF;'>"
                "<div style='font-weight:600;color:#111827;'>%1</div>"
                "<div style='font-size:11px;color:#6B7280;'>%2 璺?%3 璺?%4 %5 璺?confidence %6</div>"
                "</div>")
                .arg(source.value("title").toString().toHtmlEscaped(),
                     source.value("source_type").toString().toHtmlEscaped(),
                     source.value("source_id").toString().toHtmlEscaped(),
                     source.value("count").toString().toHtmlEscaped(),
                     source.value("unit").toString().toHtmlEscaped(),
                     source.value("confidence").toString().toHtmlEscaped());
        }
        if (sources.size() > maxSources) {
            html += QString("<div style='font-size:11px;color:#6B7280;'>+%1 more bounded sources in AI Context.</div>")
                .arg(sources.size() - maxSources);
        }
        html += "</div>";
    }
    html += "</div>";
    return html;
}

QString chatBubbleHtml(const QVariantMap& message)
{
    const QString role = message.value("role").toString();
    const QString content = message.value("content").toString().toHtmlEscaped().replace("\n", "<br>");
    const QString metadataHtml = diagnosisCardHtml(message.value("metadata").toMap());
    const QString timestamp = message.value("timestamp").toString().toHtmlEscaped();
    const QString align = role == "user" ? "right" : "left";
    const QString bubbleBg = role == "user" ? "#E8F2FF" : (role == "assistant" ? "#F9FAFB" : "#FFF7ED");
    const QString border = role == "user" ? "#BBD7FF" : (role == "assistant" ? "#E5E7EB" : "#FED7AA");
    const QString labelColor = role == "user" ? "#0F6CBD" : (role == "assistant" ? "#374151" : "#9A3412");
    const QString width = role == "system" ? "92%" : "76%";

    return QString(
        "<div style='margin:10px 0;text-align:%1;'>"
        "<div style='display:inline-block;max-width:%2;text-align:left;'>"
        "<div style='font-size:11px;color:%3;font-weight:600;margin:0 6px 4px 6px;'>%4 <span style='color:#9CA3AF;font-weight:400;'>%5</span></div>"
        "<div style='background:%6;border:1px solid %7;border-radius:10px;padding:10px 12px;line-height:1.45;color:#111827;'>%8%9</div>"
        "</div>"
        "</div>")
        .arg(align, width, labelColor, chatRoleLabel(role).toHtmlEscaped(), timestamp, bubbleBg, border, content, metadataHtml);
}

} // namespace

void RTSPAnalysisPage::proceedWithPlay(const QString& url, const QString& selectedIface)
{
    if (!m_analyzer || !m_videoWidget) {
        return;
    }

    m_activeSessionUrl = url.trimmed();
    m_sessionStartTimeMs = QDateTime::currentMSecsSinceEpoch();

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
    m_useBackendTruth = false;
    m_lastBackendDataTime = 0;
    m_lastRealPacketTimestamp = 0.0;
    if (m_packetDetailPresenter) {
        m_packetDetailPresenter->clear();
    }
    m_lastSdpInfo = SDPInfo();
    m_qosSamples.clear();
    m_gopHistory.clear();
    m_gopSummaryItems.clear();
    m_gopSummaryHistorySize = 0;
    m_gopSummaryRequiresFullRebuild = false;
    m_localGopIndex = 0;
    m_naluPendingQueue.clear();
    m_historicalDeductionKeys.clear();
    m_historicalDeductionDetails.clear();

    if (m_packetManager) {
        m_packetManager->clear();
        m_packetManager->resetSequence(0);
        m_packetManager->setForceOverwriteSequence(false);
    }
    if (m_freezeBtn && m_freezeBtn->isChecked()) {
        m_freezeBtn->setChecked(false);
    }
    if (m_autoScrollBtn) {
        m_autoScrollBtn->setChecked(true);
    }
    if (m_filterSource) {
        m_filterSource->clear();
    }
    if (m_filterDest) {
        m_filterDest->clear();
    }
    if (m_filterProtocol) {
        m_filterProtocol->clear();
    }
    if (m_expertModel) {
        m_expertModel->setFrozen(false);
        m_expertModel->setFilter(QString(), QString(), QString());
        m_expertModel->forceRefresh();
    }

    if (m_statusLabel) {
        m_statusLabel->setText("Connecting...");
        m_statusLabel->setToolTip(url);
    }
    if (m_sessionRuntimeLabel) {
        m_sessionRuntimeLabel->setText("00:00");
        m_sessionRuntimeLabel->setToolTip(QString("Running: %1\nStarted: %2")
            .arg(redactRtspUrl(m_activeSessionUrl),
                 QDateTime::fromMSecsSinceEpoch(m_sessionStartTimeMs).toString(Qt::ISODate)));
    }
    appendAiContextEvent("session_started", "session",
                         QString("Started RTSP session: %1").arg(redactRtspUrl(m_activeSessionUrl)),
                         "info");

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
        if (iface.isEmpty() && m_probeLogView) {
            m_probeLogView->append("[INFO] Probe capture interface: AUTO. Backend resolver will choose the NIC.");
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
    if (m_sessionRuntimeLabel && m_sessionStartTimeMs > 0) {
        const qint64 elapsedMs = qMax<qint64>(0, QDateTime::currentMSecsSinceEpoch() - m_sessionStartTimeMs);
        const qint64 totalSeconds = elapsedMs / 1000;
        const qint64 hours = totalSeconds / 3600;
        const qint64 minutes = (totalSeconds % 3600) / 60;
        const qint64 seconds = totalSeconds % 60;
        const QString text = hours > 0
            ? QString("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'))
            : QString("%1:%2").arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'));
        m_sessionRuntimeLabel->setText(text);
        m_sessionRuntimeLabel->setToolTip(QString("Stopped: %1\nDuration: %2\nRTSP: %3")
            .arg(QDateTime::currentDateTime().toString(Qt::ISODate),
                 text,
                 redactRtspUrl(m_activeSessionUrl)));
    }
    m_isAnalyzing = false;
    appendAiContextEvent("session_stopped", "session",
                         QString("Stopped RTSP session: %1").arg(redactRtspUrl(m_activeSessionUrl)),
                         "info");
}

void RTSPAnalysisPage::loadPersistentSettings()
{
    loadRtspHistory();
    loadAiProviderConfigs();
    if (m_aiContextPreview) {
        refreshAiContextPreview(true);
    }
}

void RTSPAnalysisPage::loadRtspHistory()
{
    QSettings settings("NCCS", "RTSPAnalyzer");
    m_rtspHistory = settings.value("rtsp/recent_history").toStringList();
    while (m_rtspHistory.size() > 5) {
        m_rtspHistory.removeLast();
    }
    rebuildRtspHistoryUi();
}

void RTSPAnalysisPage::saveRtspHistory()
{
    QSettings settings("NCCS", "RTSPAnalyzer");
    settings.setValue("rtsp/recent_history", m_rtspHistory);
}

void RTSPAnalysisPage::addRtspHistoryEntry(const QString& url)
{
    const QString trimmed = url.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    m_rtspHistory.removeAll(trimmed);
    m_rtspHistory.prepend(trimmed);
    while (m_rtspHistory.size() > 5) {
        m_rtspHistory.removeLast();
    }
    saveRtspHistory();
    rebuildRtspHistoryUi();
}

void RTSPAnalysisPage::rebuildRtspHistoryUi()
{
    if (!m_rtspHistoryCombo) {
        return;
    }
    QSignalBlocker blocker(m_rtspHistoryCombo);
    m_rtspHistoryCombo->clear();
    m_rtspHistoryCombo->addItem("Recent RTSP");
    for (const QString& one : m_rtspHistory) {
        m_rtspHistoryCombo->addItem(one);
    }
}

void RTSPAnalysisPage::onRtspHistorySelected(int index)
{
    if (!m_urlInput || index <= 0 || index - 1 >= m_rtspHistory.size()) {
        return;
    }
    m_urlInput->setText(m_rtspHistory.at(index - 1));
}

void RTSPAnalysisPage::onRtspHistoryClearRequested()
{
    m_rtspHistory.clear();
    saveRtspHistory();
    rebuildRtspHistoryUi();
}

void RTSPAnalysisPage::loadAiProviderConfigs()
{
    m_aiState.providerConfigs = AiProviderSettingsStore::load();
    rebuildAiProviderSelector();
}

void RTSPAnalysisPage::saveAiProviderConfigs()
{
    AiProviderSettingsStore::save(m_aiState.providerConfigs);
}

void RTSPAnalysisPage::loadAiChatHistory()
{
    QSettings settings("NCCS", "RTSPAnalyzer");
    const QByteArray raw = settings.value("ai/chat_history_json").toByteArray();
    m_aiState.chatMessages.clear();
    if (raw.isEmpty()) {
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isArray()) {
        return;
    }
    for (const QJsonValue& value : doc.array()) {
        const QJsonObject obj = value.toObject();
        const QString role = obj.value("role").toString();
        const QString content = obj.value("content").toString();
        if (role.isEmpty() || content.isEmpty()) {
            continue;
        }
        QVariantMap message;
        message["role"] = role;
        message["content"] = content;
        message["timestamp"] = obj.value("timestamp").toString();
        const QJsonObject metadata = obj.value("metadata").toObject();
        if (!metadata.isEmpty()) {
            message["metadata"] = metadata.toVariantMap();
        }
        m_aiState.chatMessages.push_back(message);
    }
}

void RTSPAnalysisPage::saveAiChatHistory() const
{
    QJsonArray messages;
    for (const QVariant& value : m_aiState.chatMessages) {
        const QVariantMap message = value.toMap();
        QJsonObject obj;
        obj["role"] = message.value("role").toString();
        obj["content"] = message.value("content").toString();
        obj["timestamp"] = message.value("timestamp").toString();
        const QVariantMap metadata = message.value("metadata").toMap();
        if (!metadata.isEmpty()) {
            obj["metadata"] = QJsonObject::fromVariantMap(metadata);
        }
        messages.append(obj);
    }

    QSettings settings("NCCS", "RTSPAnalyzer");
    settings.setValue("ai/chat_history_json", QJsonDocument(messages).toJson(QJsonDocument::Compact));
}

void RTSPAnalysisPage::appendAiChatMessage(const QString& role,
                                           const QString& content,
                                           bool persist,
                                           const QVariantMap& metadata)
{
    if (content.trimmed().isEmpty()) {
        return;
    }
    m_aiState.chatMessages.push_back(chatMessage(role, content, metadata));
    renderAiChatHistory();
    if (persist) {
        saveAiChatHistory();
    }
}

void RTSPAnalysisPage::renderAiChatHistory()
{
    if (!m_aiResultView) {
        return;
    }

    QString html;
    html += "<html><body style='font-family:Segoe UI,Arial,sans-serif;background:#FFFFFF;margin:0;'>";
    if (m_aiState.chatMessages.isEmpty()) {
        html += "<div style='color:#6B7280;padding:18px;'>No chat history yet.</div>";
    } else {
        for (const QVariant& value : m_aiState.chatMessages) {
            html += chatBubbleHtml(value.toMap());
        }
    }
    html += "</body></html>";
    m_aiResultView->setHtml(html);
    if (auto* bar = m_aiResultView->verticalScrollBar()) {
        bar->setValue(bar->maximum());
    }
}

void RTSPAnalysisPage::rebuildAiProviderSelector()
{
    if (!m_aiProviderCombo) {
        return;
    }
    QSignalBlocker blocker(m_aiProviderCombo);
    m_aiProviderCombo->clear();
    for (const QVariant& v : m_aiState.providerConfigs) {
        const QVariantMap cfg = v.toMap();
        m_aiProviderCombo->addItem(cfg.value("provider").toString());
    }
    if (m_aiProviderCombo->count() > 0) {
        m_aiProviderCombo->setCurrentIndex(0);
        onAiProviderSelectionChanged(0);
    } else {
        m_aiState.activeProviderIndex = -1;
        if (m_aiBaseUrlInput) m_aiBaseUrlInput->clear();
        if (m_aiModelCombo) m_aiModelCombo->clear();
        if (m_aiApiKeyInput) m_aiApiKeyInput->clear();
        if (m_aiTimeoutInput) m_aiTimeoutInput->setText("15000");
        if (m_aiTemperatureInput) m_aiTemperatureInput->setText("0.2");
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("AI service not configured");
        }
    }
}

void RTSPAnalysisPage::onAiProviderSelectionChanged(int index)
{
    m_aiState.activeProviderIndex = index;
    if (index < 0 || index >= m_aiState.providerConfigs.size()) {
        return;
    }
    const QVariantMap cfg = m_aiState.providerConfigs.at(index).toMap();
    if (m_aiBaseUrlInput) m_aiBaseUrlInput->setText(cfg.value("base_url").toString());
    if (m_aiModelCombo) {
        QSignalBlocker blocker(m_aiModelCombo);
        m_aiModelCombo->clear();
        const QStringList models = cfg.value("models").toStringList();
        m_aiModelCombo->addItems(models);
        const QString model = cfg.value("model").toString();
        if (!model.isEmpty() && m_aiModelCombo->findText(model) < 0) {
            m_aiModelCombo->insertItem(0, model);
        }
        m_aiModelCombo->setCurrentText(model);
    }
    if (m_aiApiKeyInput) m_aiApiKeyInput->setText(cfg.value("api_key").toString());
    if (m_aiTimeoutInput) m_aiTimeoutInput->setText(QString::number(cfg.value("timeout_ms").toInt()));
    if (m_aiTemperatureInput) m_aiTemperatureInput->setText(cfg.value("temperature").toString());
    if (m_aiStatusLabel) m_aiStatusLabel->setText("AI provider loaded. Online call is feature-flagged off.");
}

void RTSPAnalysisPage::onAiSaveConfig()
{
    if (!m_aiProviderCombo) {
        return;
    }
    const QString provider = m_aiProviderCombo->currentText().trimmed();
    if (provider.isEmpty()) {
        return;
    }
    QVariantMap cfg;
    cfg["provider"] = provider;
    cfg["base_url"] = m_aiBaseUrlInput ? m_aiBaseUrlInput->text().trimmed() : QString();
    cfg["model"] = m_aiModelCombo ? m_aiModelCombo->currentText().trimmed() : QString();
    QStringList models;
    if (m_aiModelCombo) {
        for (int i = 0; i < m_aiModelCombo->count(); ++i) {
            const QString item = m_aiModelCombo->itemText(i).trimmed();
            if (!item.isEmpty() && !models.contains(item)) {
                models << item;
            }
        }
    }
    cfg["models"] = models;
    cfg["api_key"] = m_aiApiKeyInput ? m_aiApiKeyInput->text() : QString();
    cfg["timeout_ms"] = m_aiTimeoutInput ? m_aiTimeoutInput->text().toInt() : 15000;
    cfg["temperature"] = m_aiTemperatureInput ? m_aiTemperatureInput->text().trimmed() : QString();

    int existing = -1;
    for (int i = 0; i < m_aiState.providerConfigs.size(); ++i) {
        if (m_aiState.providerConfigs.at(i).toMap().value("provider").toString() == provider) {
            existing = i;
            break;
        }
    }
    if (existing >= 0) {
        m_aiState.providerConfigs[existing] = cfg;
    } else {
        m_aiState.providerConfigs.push_back(cfg);
    }
    saveAiProviderConfigs();
    rebuildAiProviderSelector();
}

void RTSPAnalysisPage::onAiDeleteConfig()
{
    if (m_aiState.activeProviderIndex < 0 || m_aiState.activeProviderIndex >= m_aiState.providerConfigs.size()) {
        return;
    }
    m_aiState.providerConfigs.removeAt(m_aiState.activeProviderIndex);
    saveAiProviderConfigs();
    rebuildAiProviderSelector();
}

void RTSPAnalysisPage::onAiRefreshModels()
{
    const QString baseUrlText = m_aiBaseUrlInput ? m_aiBaseUrlInput->text().trimmed() : QString();
    const QString apiKey = m_aiApiKeyInput ? m_aiApiKeyInput->text().trimmed() : QString();
    const int timeoutMs = m_aiTimeoutInput ? qMax(1000, m_aiTimeoutInput->text().toInt()) : 15000;

    QUrl baseUrl(baseUrlText);
    if (!baseUrl.isValid() || baseUrl.scheme().isEmpty() || baseUrl.host().isEmpty()) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("Model refresh failed: invalid Base URL");
        }
        return;
    }

    QString path = baseUrl.path();
    if (path.endsWith('/')) {
        path.chop(1);
    }
    if (!path.endsWith("/v1")) {
        path += "/v1";
    }
    baseUrl.setPath(path + "/models");
    baseUrl.setQuery(QString());
    baseUrl.setFragment(QString());

    QNetworkRequest request(baseUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader, "RTSPAnalyzer-AI-Models/1.0");
    if (!apiKey.isEmpty()) {
        request.setRawHeader("Authorization", QString("Bearer %1").arg(apiKey).toUtf8());
    }

    if (m_aiRefreshModelsBtn) {
        m_aiRefreshModelsBtn->setEnabled(false);
        m_aiRefreshModelsBtn->setText("Loading...");
    }
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("Refreshing model list...");
    }

    auto* manager = new QNetworkAccessManager(this);
    auto* elapsed = new QElapsedTimer();
    elapsed->start();
    QNetworkReply* reply = manager->get(request);

    auto* timeout = new QTimer(reply);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, reply, [reply]() {
        reply->abort();
    });
    timeout->start(timeoutMs);

    connect(reply, &QNetworkReply::finished, this, [=]() {
        const qint64 ms = elapsed->elapsed();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString reason = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
        const QString errorText = reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
        const QByteArray payload = reply->readAll();

        QStringList models;
        if (reply->error() == QNetworkReply::NoError && httpStatus >= 200 && httpStatus < 300) {
            const QJsonDocument doc = QJsonDocument::fromJson(payload);
            const QJsonArray data = doc.object().value("data").toArray();
            for (const QJsonValue& value : data) {
                const QString id = value.toObject().value("id").toString().trimmed();
                if (!id.isEmpty() && !models.contains(id)) {
                    models << id;
                }
            }
            models.sort(Qt::CaseInsensitive);
        }

        if (!models.isEmpty() && m_aiModelCombo) {
            const QString current = m_aiModelCombo->currentText().trimmed();
            QSignalBlocker blocker(m_aiModelCombo);
            m_aiModelCombo->clear();
            m_aiModelCombo->addItems(models);
            if (!current.isEmpty()) {
                if (m_aiModelCombo->findText(current) < 0) {
                    m_aiModelCombo->insertItem(0, current);
                }
                m_aiModelCombo->setCurrentText(current);
            } else {
                m_aiModelCombo->setCurrentIndex(0);
            }
            if (m_aiStatusLabel) {
                m_aiStatusLabel->setText(QString("Models refreshed: %1 available in %2 ms").arg(models.size()).arg(ms));
            }
        } else {
            const QString summary = httpStatus > 0
                ? QString("Model refresh failed: HTTP %1 %2 in %3 ms").arg(httpStatus).arg(reason).arg(ms)
                : QString("Model refresh failed: %1 in %2 ms").arg(errorText).arg(ms);
            if (m_aiStatusLabel) {
                m_aiStatusLabel->setText(summary);
            }
            appendAiChatMessage("system",
                                QString("%1\nEndpoint: %2").arg(summary, reply->url().toString(QUrl::RemoveUserInfo)),
                                false);
        }

        if (m_aiRefreshModelsBtn) {
            m_aiRefreshModelsBtn->setEnabled(true);
            m_aiRefreshModelsBtn->setText("Refresh");
        }
        delete elapsed;
        reply->deleteLater();
        manager->deleteLater();
    });
}

void RTSPAnalysisPage::onAiTestConnection()
{
    const QString baseUrlText = m_aiBaseUrlInput ? m_aiBaseUrlInput->text().trimmed() : QString();
    const QString apiKey = m_aiApiKeyInput ? m_aiApiKeyInput->text() : QString();
    const QString model = m_aiModelCombo ? m_aiModelCombo->currentText().trimmed() : QString();
    const int timeoutMs = m_aiTimeoutInput ? qMax(1000, m_aiTimeoutInput->text().toInt()) : 15000;

    QUrl baseUrl(baseUrlText);
    if (!baseUrl.isValid() || baseUrl.scheme().isEmpty() || baseUrl.host().isEmpty()) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("AI connection test failed: invalid Base URL");
        }
        appendAiChatMessage("system", "Connection test failed: Base URL must include scheme and host, for example https://api.example.com/v1", false);
        return;
    }

    auto normalizeV1Base = [](QUrl url) {
        QString path = url.path();
        if (path.endsWith('/')) {
            path.chop(1);
        }
        if (!path.endsWith("/v1")) {
            path += "/v1";
        }
        url.setPath(path);
        url.setQuery(QString());
        url.setFragment(QString());
        return url;
    };

    auto appendEndpoint = [](QUrl url, const QString& endpoint) {
        QString path = url.path();
        if (path.endsWith('/')) {
            path.chop(1);
        }
        url.setPath(path + endpoint);
        return url;
    };

    const QUrl v1BaseUrl = normalizeV1Base(baseUrl);
    const QUrl modelsUrl = appendEndpoint(v1BaseUrl, "/models");
    const QUrl chatUrl = appendEndpoint(v1BaseUrl, "/chat/completions");

    if (model.isEmpty()) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("AI connection test failed: model is required for chat fallback");
        }
        appendAiChatMessage("system", "Connection test needs a model name. Some providers do not expose /v1/models, so the fallback ping uses /v1/chat/completions.", false);
        return;
    }

    auto* manager = new QNetworkAccessManager(this);
    auto makeRequest = [apiKey](const QUrl& url) {
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, "RTSPAnalyzer-AI-Connection-Test/1.0");
        if (!apiKey.trimmed().isEmpty()) {
            request.setRawHeader("Authorization", QString("Bearer %1").arg(apiKey.trimmed()).toUtf8());
        }
        return request;
    };

    auto finishTest = [this, manager](const QString& summary, const QString& detail) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText(summary);
        }
        appendAiChatMessage("system", detail, false);
        if (m_aiTestConnectionBtn) {
            m_aiTestConnectionBtn->setEnabled(true);
            m_aiTestConnectionBtn->setText("Test Connection");
        }
        manager->deleteLater();
    };

    auto startTimeout = [timeoutMs](QNetworkReply* reply) {
        auto* timeout = new QTimer(reply);
        timeout->setSingleShot(true);
        QObject::connect(timeout, &QTimer::timeout, reply, [reply]() {
            reply->abort();
        });
        timeout->start(timeoutMs);
    };

    auto runChatPing = [=](const QString& modelsStatus) {
        QNetworkRequest request = makeRequest(chatUrl);
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

        QJsonObject message;
        message["role"] = "user";
        message["content"] = "ping";
        QJsonObject body;
        body["model"] = model;
        body["messages"] = QJsonArray{message};
        body["max_tokens"] = 1;
        body["temperature"] = 0;

        auto* elapsed = new QElapsedTimer();
        elapsed->start();
        QNetworkReply* reply = manager->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
        startTimeout(reply);
        connect(reply, &QNetworkReply::finished, this, [=]() {
            const qint64 ms = elapsed->elapsed();
            const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QString reason = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
            const QString errorText = reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
            const bool ok = reply->error() == QNetworkReply::NoError && httpStatus >= 200 && httpStatus < 300;

            const QString summary = ok
                ? QString("AI connection OK: chat ping HTTP %1 in %2 ms").arg(httpStatus).arg(ms)
                : (httpStatus > 0
                    ? QString("AI connection failed: chat ping HTTP %1 %2 in %3 ms").arg(httpStatus).arg(reason).arg(ms)
                    : QString("AI connection failed: %1 in %2 ms").arg(errorText).arg(ms));

            QString detail = summary;
            if (!modelsStatus.isEmpty()) {
                detail += QString("\nModels endpoint: %1").arg(modelsStatus);
            }
            detail += QString("\nEndpoint: %1").arg(reply->url().toString(QUrl::RemoveUserInfo));
            detail += QString("\nModel: %1").arg(model);
            if (!errorText.isEmpty()) {
                detail += QString("\nNetwork error: %1").arg(errorText);
            }
            if (!ok && modelsStatus.startsWith("OK")) {
                detail += "\nModels endpoint OK, but chat completions failed. This API key or selected model is not authorized for /v1/chat/completions.";
                if (httpStatus == 401) {
                    detail += "\nHTTP 401 means the provider rejected the token for chat, even though model listing is allowed.";
                }
            }
            finishTest(summary, detail);
            delete elapsed;
            reply->deleteLater();
        });
    };

    if (m_aiTestConnectionBtn) {
        m_aiTestConnectionBtn->setEnabled(false);
        m_aiTestConnectionBtn->setText("Testing...");
    }
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("Testing AI provider connection...");
    }

    auto* elapsed = new QElapsedTimer();
    elapsed->start();

    QNetworkReply* reply = manager->get(makeRequest(modelsUrl));
    startTimeout(reply);

    connect(reply, &QNetworkReply::finished, this, [=]() {
        const qint64 ms = elapsed ? elapsed->elapsed() : -1;
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString reason = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
        const QString errorText = reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();

        if (reply->error() == QNetworkReply::NoError && httpStatus >= 200 && httpStatus < 300) {
            const QString modelsStatus = QString("OK HTTP %1 in %2 ms").arg(httpStatus).arg(ms);
            reply->deleteLater();
            delete elapsed;
            runChatPing(modelsStatus);
            return;
        } else {
            QString modelsStatus = httpStatus > 0
                ? QString("failed HTTP %1 %2 in %3 ms").arg(httpStatus).arg(reason).arg(ms)
                : QString("failed %1 in %2 ms").arg(errorText).arg(ms);
            if (!errorText.isEmpty()) {
                modelsStatus += QString(" (%1)").arg(errorText);
            }
            reply->deleteLater();
            delete elapsed;
            runChatPing(modelsStatus);
            return;
        }
    });
}

void RTSPAnalysisPage::onAiRunAnalysis()
{
    const QString baseUrlText = m_aiBaseUrlInput ? m_aiBaseUrlInput->text().trimmed() : QString();
    const QString apiKey = m_aiApiKeyInput ? m_aiApiKeyInput->text().trimmed() : QString();
    const QString model = m_aiModelCombo ? m_aiModelCombo->currentText().trimmed() : QString();
    const QString question = m_aiQuestionInput ? m_aiQuestionInput->toPlainText().trimmed() : QString();
    const int configuredTimeoutMs = m_aiTimeoutInput ? m_aiTimeoutInput->text().toInt() : 15000;
    const int timeoutMs = qMax(60000, configuredTimeoutMs);
    const double temperature = m_aiTemperatureInput ? m_aiTemperatureInput->text().toDouble() : 0.2;
    const QString displayQuestion = question.isEmpty()
        ? QString("Analyze the current RTSP diagnostic context.")
        : question;

    appendAiChatMessage("user", displayQuestion);
    appendAiContextEvent("ai_request_sent", "ai",
                         QString("AI analysis requested with model %1").arg(model),
                         "info");
    if (m_aiQuestionInput) {
        m_aiQuestionInput->clear();
    }

    QUrl baseUrl(baseUrlText);
    if (!baseUrl.isValid() || baseUrl.scheme().isEmpty() || baseUrl.host().isEmpty()) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("AI analysis failed: invalid Base URL");
        }
        appendAiChatMessage("assistant", "Base URL must include scheme and host, for example https://api.example.com/v1");
        return;
    }
    if (apiKey.isEmpty() || model.isEmpty()) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("AI analysis failed: API key and model are required");
        }
        appendAiChatMessage("assistant", "Please fill API Key and Model before running AI Analysis.");
        return;
    }

    QString path = baseUrl.path();
    if (path.endsWith('/')) {
        path.chop(1);
    }
    if (!path.endsWith("/v1")) {
        path += "/v1";
    }
    baseUrl.setPath(path + "/chat/completions");
    baseUrl.setQuery(QString());
    baseUrl.setFragment(QString());

    const QJsonDocument contextDoc(buildAiContextSnapshot(false));
    if (m_aiContextPreview) {
        m_aiContextPreview->setPlainText(buildAiContextPreviewText(contextDoc.object()));
        m_aiState.contextDirty = false;
    }

    const QJsonObject toolCatalog = buildAiToolCatalog(false);
    const QString systemPrompt = buildAiAnalysisSystemPrompt();
    const QString toolSelectionPrompt = AiAnalysisOrchestrator::buildToolSelectionPrompt(displayQuestion, contextDoc.object());
    const QString analysisQuestion = displayQuestion + "\n\n" + toolSelectionPrompt;

    QNetworkRequest request(baseUrl);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "RTSPAnalyzer-AI-Analysis/1.0");
    request.setRawHeader("Authorization", QString("Bearer %1").arg(apiKey).toUtf8());

    if (m_aiRunBtn) {
        m_aiRunBtn->setEnabled(false);
        m_aiRunBtn->setText("Sending...");
    }
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("Running AI analysis...");
    }
    appendAiChatMessage("assistant", "AI is thinking...", false);
    const int thinkingMessageIndex = m_aiState.chatMessages.size() - 1;

    auto* manager = new QNetworkAccessManager(this);
    auto* elapsed = new QElapsedTimer();
    elapsed->start();
    auto timedOut = std::make_shared<bool>(false);
    auto roundCounter = std::make_shared<int>(0);

    auto runRound = std::make_shared<std::function<void(QStringList)>>();
    *runRound = [=](QStringList priorToolNotes) mutable {
        const QString userContent = buildAiAnalysisUserContent(analysisQuestion, contextDoc, toolCatalog, priorToolNotes);
        const QJsonObject body = buildAiAnalysisMessageBody(model, temperature, systemPrompt, userContent);
        QNetworkReply* reply = manager->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));

        auto* timeout = new QTimer(reply);
        timeout->setSingleShot(true);
        connect(timeout, &QTimer::timeout, reply, [reply, timedOut]() {
            *timedOut = true;
            reply->abort();
        });
        timeout->start(timeoutMs);

        connect(reply, &QNetworkReply::finished, this, [=]() mutable {
            const qint64 ms = elapsed->elapsed();
            const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QString reason = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
            const QString errorText = reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
            const QByteArray payload = reply->readAll();

            QString resultText;
            QString summary;
            bool shouldContinue = false;
            QStringList nextToolNotes;

            if (reply->error() == QNetworkReply::NoError && httpStatus >= 200 && httpStatus < 300) {
                QJsonArray payloadToolCalls;
                bool payloadFinalFlag = true;
                QString payloadReason;
                const bool payloadRequestsTools = extractAiToolRequestFromPayload(payload, &payloadToolCalls, &payloadFinalFlag, &payloadReason);
                resultText = AiAnalysisOrchestrator::extractCompletionText(payload);

                QJsonArray toolCalls;
                bool finalFlag = true;
                QString toolReason;
                bool parsedOk = AiAnalysisOrchestrator::parseToolRequest(resultText, &toolCalls, &finalFlag, &toolReason);
                if ((!parsedOk || toolCalls.isEmpty()) && payloadRequestsTools) {
                    toolCalls = payloadToolCalls;
                    finalFlag = payloadFinalFlag;
                    toolReason = payloadReason;
                    parsedOk = true;
                    resultText.clear();
                }
                const bool wantsTools = parsedOk && !toolCalls.isEmpty() && !finalFlag;

                if (wantsTools && *roundCounter < 2) {
                    ++(*roundCounter);
                    for (const QJsonValue& callValue : toolCalls) {
                        const QJsonObject callObj = callValue.toObject();
                        const QString toolName = callObj.value("tool_name").toString().trimmed();
                        const QJsonObject args = callObj.value("arguments").toObject();
                        QString toolError;
                        const QJsonObject toolResult = executeLocalAiToolCall(toolName, args, false, &toolError);
                        const QJsonObject note = AiAnalysisOrchestrator::normalizeToolEnvelope(
                            toolName,
                            args,
                            toolResult,
                            toolError,
                            boundedString(args, "reason"),
                            false);
                        nextToolNotes.append(QString::fromUtf8(QJsonDocument(note).toJson(QJsonDocument::Compact)));
                    }
                    shouldContinue = true;
                    appendAiContextEvent("ai_tool_call", "ai",
                                         QString("AI requested local tools: %1").arg(toolCalls.size()),
                                         "info");
                    if (m_aiStatusLabel) {
                        m_aiStatusLabel->setText(QString("AI requested local tools (%1)").arg(toolCalls.size()));
                    }
                } else {
                    summary = QString("AI analysis complete: HTTP %1 in %2 ms").arg(httpStatus).arg(ms);
                    appendAiContextEvent("ai_response_received", "ai", summary, "info");
                    if (m_aiStatusLabel) {
                        m_aiStatusLabel->setText(summary);
                    }
                    if (thinkingMessageIndex >= 0 && thinkingMessageIndex < m_aiState.chatMessages.size()) {
                        m_aiState.chatMessages.removeAt(thinkingMessageIndex);
                    }
                    if (!resultText.trimmed().isEmpty()) {
                        appendAiChatMessage("assistant", resultText, true, diagnosisCardMetadata(contextDoc.object(), summary));
                    } else if (payloadRequestsTools && !toolCalls.isEmpty()) {
                        appendAiChatMessage("assistant",
                                            QString("Tool request received for %1 call(s), but no final answer was returned. Local tool results were executed; please rerun analysis or inspect the tool outputs in the context preview.").arg(toolCalls.size()),
                                            true,
                                            diagnosisCardMetadata(contextDoc.object(), summary));
                    } else {
                        appendAiChatMessage("assistant",
                                            "AI analysis complete: the provider returned no final answer text. The response was parsed successfully, but it contained only internal reasoning or an empty assistant message.",
                                            true,
                                            diagnosisCardMetadata(contextDoc.object(), summary));
                    }
                }
            } else {
                if (*timedOut) {
                    summary = QString("AI analysis timed out after %1 ms").arg(timeoutMs);
                } else {
                    summary = httpStatus > 0
                        ? QString("AI analysis failed: HTTP %1 %2 in %3 ms").arg(httpStatus).arg(reason).arg(ms)
                        : QString("AI analysis failed: %1 in %2 ms").arg(errorText).arg(ms);
                }
                resultText = summary;
                resultText += QString("\nEndpoint: %1").arg(reply->url().toString(QUrl::RemoveUserInfo));
                if (*timedOut) {
                    resultText += "\nHint: the provider accepted the request path before, but this analysis response exceeded the local timeout. Try again or increase Timeout above 60000 ms for slower models.";
                }
                if (!errorText.isEmpty()) {
                    resultText += QString("\nNetwork error: %1").arg(errorText);
                }
                if (!payload.isEmpty()) {
                    resultText += QString("\nResponse: %1").arg(QString::fromUtf8(payload).left(4000));
                }
                appendAiContextEvent("ai_request_failed", "ai", summary, "error");
                if (m_aiStatusLabel) {
                    m_aiStatusLabel->setText(summary);
                }
                if (thinkingMessageIndex >= 0 && thinkingMessageIndex < m_aiState.chatMessages.size()) {
                    m_aiState.chatMessages.removeAt(thinkingMessageIndex);
                }
                appendAiChatMessage("assistant", resultText, true, diagnosisCardMetadata(contextDoc.object(), summary));
            }

            if (shouldContinue) {
                reply->deleteLater();
                (*runRound)(nextToolNotes);
                return;
            }

            if (m_aiRunBtn) {
                m_aiRunBtn->setEnabled(true);
                m_aiRunBtn->setText("Send");
            }

            delete elapsed;
            reply->deleteLater();
            manager->deleteLater();
        });
    };

    (*runRound)(QStringList());
}

QString RTSPAnalysisPage::buildAiAnalysisSystemPrompt() const
{
    return AiAnalysisOrchestrator::buildSystemPrompt();
}

QString RTSPAnalysisPage::buildAiAnalysisUserContent(const QString& question,
                                                    const QJsonDocument& contextDoc,
                                                    const QJsonObject& toolCatalog,
                                                    const QStringList& priorToolNotes) const
{
    return AiAnalysisOrchestrator::buildUserContent(question, contextDoc, toolCatalog, priorToolNotes);
}

QJsonObject RTSPAnalysisPage::buildAiAnalysisMessageBody(const QString& model,
                                                         double temperature,
                                                         const QString& systemPrompt,
                                                         const QString& userContent) const
{
    return AiAnalysisOrchestrator::buildMessageBody(model, temperature, systemPrompt, userContent);
}

QString RTSPAnalysisPage::extractAiCompletionText(const QByteArray& payload) const
{
    return AiAnalysisOrchestrator::extractCompletionText(payload);
}

bool RTSPAnalysisPage::extractAiToolRequestFromPayload(const QByteArray& payload,
                                                       QJsonArray* toolCalls,
                                                       bool* finalFlag,
                                                       QString* reason) const
{
    return AiAnalysisOrchestrator::extractToolRequestFromPayload(payload, toolCalls, finalFlag, reason);
}

bool RTSPAnalysisPage::parseAiToolRequest(const QString& assistantText,
                                          QJsonArray* toolCalls,
                                          bool* finalFlag,
                                          QString* reason) const
{
    return AiAnalysisOrchestrator::parseToolRequest(assistantText, toolCalls, finalFlag, reason);
}

QString RTSPAnalysisPage::redactRtspUrl(const QString& url) const
{
    QUrl parsed(url);
    if (!parsed.isValid()) {
        return url;
    }
    if (!parsed.userName().isEmpty()) {
        parsed.setUserName("***");
    }
    if (!parsed.password().isEmpty()) {
        parsed.setPassword("***");
    }
    return parsed.toString();
}

QString RTSPAnalysisPage::describeRtspState(const QString& rawStatus) const
{
    QString state = rawStatus.trimmed().toLower();
    if (state.isEmpty()) return "waiting";
    if (state == "waiting_for_describe_response") return "waiting for DESCRIBE response";
    if (state == "waiting_for_setup_response") return "waiting for SETUP response";
    if (state == "waiting_for_play_response") return "waiting for PLAY response";
    if (state == "waiting_for_first_rtp") return "waiting for first RTP";
    if (state == "keepalive") return "keepalive";
    if (state == "active") return "active";
    if (state == "error") return "error";
    return state.replace('_', ' ');
}

QString RTSPAnalysisPage::summarizeSdpInfo(const SDPInfo& sdpInfo) const
{
    QStringList parts;
    if (!sdpInfo.sessionName.isEmpty()) {
        parts << sdpInfo.sessionName;
    }
    const int maxStreams = qMin(3, sdpInfo.mediaStreams.size());
    for (int i = 0; i < maxStreams; ++i) {
        const auto& media = sdpInfo.mediaStreams.at(i);
        QString stream = media.mediaType.isEmpty() ? QString("media%1").arg(i + 1) : media.mediaType;
        if (!media.codec.isEmpty()) stream += QString(" %1").arg(media.codec);
        if (media.payloadType > 0) stream += QString(" pt=%1").arg(media.payloadType);
        if (!media.profileLevelId.isEmpty()) stream += QString(" profile-level=%1").arg(media.profileLevelId);
        parts << stream;
    }
    if (sdpInfo.mediaStreams.size() > maxStreams) {
        parts << QString("+%1 more streams").arg(sdpInfo.mediaStreams.size() - maxStreams);
    }
    if (sdpInfo.hasWarnings) {
        parts << QString("warnings=%1").arg(sdpInfo.warnings.size());
    }
    return parts.isEmpty() ? QString("no SDP yet") : parts.join(" | ");
}

QString RTSPAnalysisPage::summarizeLiveFingerprint() const
{
    return m_lastLiveFingerprintSummary.isEmpty() ? QString("waiting for live SPS fingerprint") : m_lastLiveFingerprintSummary;
}

bool RTSPAnalysisPage::isKeepAliveRecord(const SignalingRecord& record)
{
    const QString method = record.method.trimmed().toUpper();
    return method == "GET_PARAMETER" || (method == "OPTIONS" && record.statusCode == 0 && record.rawBody.isEmpty());
}

QJsonObject RTSPAnalysisPage::buildAiToolCatalog(bool includeSensitive) const
{
    return AiAnalysisOrchestrator::buildToolCatalog(includeSensitive);
}

QJsonObject RTSPAnalysisPage::executeLocalAiToolCall(const QString& toolName,
                                                     const QJsonObject& arguments,
                                                     bool includeSensitive,
                                                     QString* error) const
{
    auto fail = [error](const QString& message) {
        if (error) {
            *error = message;
        }
        return QJsonObject();
    };

    const QString reason = boundedString(arguments, "reason");
    if (reason.isEmpty()) {
        return fail("tool call rejected: reason is required");
    }

    const bool requestSensitive = boundedBool(arguments, "include_sensitive", false) && includeSensitive;

    if (toolName == "deep_analysis_protocol_tree") {
        const int maxLines = boundedInt(arguments, "max_lines", 80, 1, 200);
        QStringList lines;
        if (m_protocolTree && m_protocolTree->topLevelItemCount() > 0) {
            for (int i = 0; i < m_protocolTree->topLevelItemCount() && lines.size() < maxLines; ++i) {
                collectTreeLines(m_protocolTree->topLevelItem(i), 0, lines, maxLines);
            }
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["source_id"] = "deep_analysis.protocol_tree";
        result["bounded"] = true;
        result["max_lines"] = maxLines;
        result["discovered_protocols"] = QJsonArray::fromStringList(QStringList(m_discoveredProtocols.begin(), m_discoveredProtocols.end()));
        result["protocol_tree_excerpt"] = lines.join("\n");
        result["sensitive_fields"] = requestSensitive ? "included" : "redacted";
        return result;
    }

    if (toolName == "signaling_window") {
        const int limit = boundedInt(arguments, "limit", 40, 1, 200);
        const int startOffset = boundedInt(arguments, "start_offset", -40, -2000, 0);
        const QString methodFilter = boundedString(arguments, "method").toUpper();
        const int statusMin = boundedInt(arguments, "status_min", 0, 0, 999);
        const int statusMax = boundedInt(arguments, "status_max", 999, 0, 999);
        const QVector<SignalingRecord> records = m_analyzer ? m_analyzer->getSignalingRecords() : QVector<SignalingRecord>();
        const int start = qBound(0, records.size() + startOffset, records.size());
        const int end = qMin(records.size(), start + limit);
        QJsonArray rows;
        for (int i = start; i < end; ++i) {
            const auto& rec = records.at(i);
            if (!methodFilter.isEmpty() && rec.method.trimmed().toUpper() != methodFilter) {
                continue;
            }
            if (rec.statusCode < statusMin || rec.statusCode > statusMax) {
                continue;
            }
            QJsonObject row;
            row["timestamp_ms"] = rec.timestampMs;
            row["direction"] = rec.direction;
            row["method"] = rec.method;
            row["status_code"] = rec.statusCode;
            row["status_text"] = rec.statusText;
            row["latency_ms"] = rec.latencyMs;
            row["state"] = rtspStateFromRecord(rec);
            row["is_keepalive"] = isKeepAliveRecord(rec);
            if (requestSensitive) {
                QJsonObject headers;
                for (auto it = rec.headers.constBegin(); it != rec.headers.constEnd(); ++it) {
                    headers[it.key()] = it.value();
                }
                row["headers"] = headers;
                row["raw_body_excerpt"] = QString::fromUtf8(rec.rawBody.left(1000));
            }
            rows.append(row);
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["window_start"] = start;
        result["window_end"] = end;
        result["record_count"] = records.size();
        result["rows"] = rows;
        return result;
    }

    if (toolName == "packet_window") {
        const int limit = boundedInt(arguments, "limit", 30, 1, 120);
        const int startOffset = boundedInt(arguments, "start_offset", -30, -5000, 0);
        const QString protocolFilter = boundedString(arguments, "protocol").toUpper();
        const bool healthOnly = boundedBool(arguments, "health_only", false);
        const size_t totalPackets = m_packetManager ? m_packetManager->count() : 0;
        const size_t start = totalPackets > static_cast<size_t>(qAbs(startOffset))
            ? totalPackets - static_cast<size_t>(qAbs(startOffset))
            : 0;
        const size_t begin = qMin(start, totalPackets);
        const size_t end = qMin(totalPackets, begin + static_cast<size_t>(limit));
        QJsonArray rows;
        for (size_t i = begin; i < end; ++i) {
            const PacketSummary packet = m_packetManager->getAt(i);
            const QString protocol = packet.protocol.isEmpty() ? "Unknown" : packet.protocol;
            if (!protocolFilter.isEmpty() && protocol.toUpper() != protocolFilter) {
                continue;
            }
            if (healthOnly && packet.healthStatus == PacketSummary::HEALTHY && !packet.hasSeqGap) {
                continue;
            }
            QJsonObject row;
            row["frame_number"] = QString::number(packet.frameNumber);
            row["timestamp_sec"] = packet.timestamp;
            row["protocol"] = protocol;
            row["length"] = static_cast<int>(packet.length);
            row["rtp_seq"] = packet.rtpSeq;
            row["video_frame_no"] = QString::number(packet.videoFrameNo);
            row["nalu_type"] = packet.naluType;
            row["keyframe"] = packet.isKeyframe;
            row["fu_start"] = packet.fuStart;
            row["fu_end"] = packet.fuEnd;
            row["complete"] = packet.isComplete;
            row["health"] = packetHealthLabel(packet.healthStatus);
            row["truth_source"] = truthSourceLabel(packet.truthSource);
            row["has_seq_gap"] = packet.hasSeqGap;
            row["loss_count"] = packet.lossCount;
            row["info"] = packet.info.left(500);
            if (requestSensitive) {
                row["src"] = packet.srcIp;
                row["dst"] = packet.dstIp;
            }
            rows.append(row);
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["window_start"] = static_cast<int>(begin);
        result["window_end"] = static_cast<int>(end);
        result["packet_count"] = static_cast<int>(totalPackets);
        result["rows"] = rows;
        return result;
    }

    if (toolName == "gop_nalu_window") {
        const int limit = boundedInt(arguments, "limit", 40, 1, 120);
        const int startOffset = boundedInt(arguments, "start_offset", -40, -5000, 0);
        const bool includePayload = boundedBool(arguments, "include_payload_excerpt", false) && includeSensitive;
        const int start = qBound(0, m_gopHistory.size() + startOffset, m_gopHistory.size());
        const int end = qMin(m_gopHistory.size(), start + limit);
        QJsonArray rows;
        for (int i = start; i < end; ++i) {
            const auto& info = m_gopHistory.at(i);
            QJsonObject row;
            row["pts_ms"] = QString::number(info.timestampMs);
            row["type"] = naluTypeLabel(info);
            row["size_bytes"] = info.size;
            row["video_frame_no"] = QString::number(info.videoFrameNo);
            row["keyframe"] = info.isKeyFrame;
            row["compliance_valid"] = info.complianceValid;
            row["change_type"] = info.changeType;
            row["matched_sdp_id"] = info.matchedSdpId;
            row["fingerprint"] = info.getFingerprint();
            if (!info.complianceValid) {
                row["compliance_error"] = info.complianceError.left(300);
            }
            if (includePayload) {
                row["payload_excerpt_hex"] = QString(info.payload.left(48).toHex());
            }
            rows.append(row);
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["window_start"] = start;
        result["window_end"] = end;
        result["nalu_count"] = m_gopHistory.size();
        result["rows"] = rows;
        return result;
    }

    if (toolName == "assessment_details") {
        const int maxDeductions = boundedInt(arguments, "max_deductions", 24, 1, 64);
        const int maxMatrixRows = boundedInt(arguments, "max_matrix_rows", 12, 1, 32);
        ScoresContext scoresCtx;
        scoresCtx.analyzer = m_analyzer;
        scoresCtx.complianceScorer = m_complianceScorer;
        scoresCtx.transportScorer = m_transportScorer;
        scoresCtx.codecScorer = m_codecScorer;
        scoresCtx.qosSamples = const_cast<QVector<RTPStats>*>(&m_qosSamples);
        scoresCtx.gopHistory = const_cast<QVector<NALUInfo>*>(&m_gopHistory);
        scoresCtx.lastSdpInfo = const_cast<SDPInfo*>(&m_lastSdpInfo);
        const AssessmentSnapshot snapshot = buildAssessmentSnapshot(scoresCtx);
        QJsonArray deductions;
        int deductionCount = 0;
        for (auto it = snapshot.compliance.deductionDetails.begin();
             it != snapshot.compliance.deductionDetails.end() && deductionCount < maxDeductions; ++it, ++deductionCount) {
            deductions.append(deductionToJson(it.key(), it.value(), snapshot.compliance));
        }
        QJsonArray matrixRows;
        for (const auto& row : snapshot.matrixRows.mid(0, maxMatrixRows)) {
            QJsonObject rowObj;
            rowObj["failed"] = row.failed;
            rowObj["dimension"] = row.dimension;
            rowObj["checkpoint"] = row.checkpoint;
            rowObj["standard"] = row.standard;
            rowObj["evidence"] = row.evidence;
            rowObj["score"] = row.score;
            matrixRows.append(rowObj);
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["overall_score"] = snapshot.overallScore;
        result["category"] = snapshot.category;
        result["category_color"] = snapshot.categoryColor;
        result["deductions"] = deductions;
        result["matrix_rows"] = matrixRows;
        return result;
    }

    if (toolName == "sdp_semantic_diff") {
        const int maxLines = boundedInt(arguments, "max_lines", 80, 1, 160);
        QJsonArray mediaStreams;
        for (const auto& media : m_lastSdpInfo.mediaStreams) {
            QJsonObject mediaObj;
            mediaObj["media_type"] = media.mediaType;
            mediaObj["transport"] = media.transport;
            mediaObj["payload_type"] = media.payloadType;
            mediaObj["codec"] = media.codec;
            mediaObj["clock_rate"] = media.clockRate;
            mediaObj["profile_level_id"] = media.profileLevelId;
            mediaObj["control_url"] = media.controlUrl;
            mediaObj["has_sprop_parameter_sets"] = !media.spropParameterSets.isEmpty();
            QJsonObject attrs;
            int attrCount = 0;
            for (auto it = media.attributes.constBegin(); it != media.attributes.constEnd() && attrCount < 16; ++it, ++attrCount) {
                attrs[it.key()] = it.value().left(600);
            }
            mediaObj["attributes"] = attrs;
            mediaStreams.append(mediaObj);
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["version"] = m_lastSdpInfo.version;
        result["session_name"] = m_lastSdpInfo.sessionName;
        result["connection_addr"] = m_lastSdpInfo.connectionAddr;
        result["warnings"] = QJsonArray::fromStringList(m_lastSdpInfo.warnings.mid(0, maxLines));
        result["media_streams"] = mediaStreams;
        result["raw_sdp_excerpt"] = m_lastSdpInfo.rawLines.join("\n").left(4000);
        return result;
    }

    if (toolName == "event_timeline") {
        const int maxEvents = boundedInt(arguments, "max_events", 20, 1, 100);
        QJsonArray recentEvents;
        QJsonArray recentWarnings;
        QJsonObject eventCounts;
        const int eventStart = qMax(0, m_aiState.contextEvents.size() - maxEvents);
        for (int i = 0; i < m_aiState.contextEvents.size(); ++i) {
            const QVariantMap event = m_aiState.contextEvents.at(i).toMap();
            const QString type = event.value("event_type").toString();
            eventCounts[type] = eventCounts.value(type).toInt() + 1;
            if (i >= eventStart) {
                recentEvents.append(QJsonObject::fromVariantMap(event));
            }
            const QString severity = event.value("severity").toString();
            if ((severity == "warning" || severity == "error") && recentWarnings.size() < 10) {
                recentWarnings.prepend(QJsonObject::fromVariantMap(event));
            }
        }
        QJsonObject result;
        result["tool_name"] = toolName;
        result["reason"] = reason.left(300);
        result["bounded"] = true;
        result["total_events"] = m_aiState.contextEvents.size();
        result["recent_events"] = recentEvents;
        result["recent_warnings"] = recentWarnings;
        result["event_counts"] = eventCounts;
        return result;
    }

    return fail(QString("unknown local AI tool: %1").arg(toolName));
}

QJsonObject RTSPAnalysisPage::buildAiContextSnapshot(bool includeSensitive) const
{
    constexpr int kMaxRecentQosSamples = 8;
    constexpr int kQosWindow = 20;
    constexpr int kMaxRecentNalus = 40;
    constexpr int kMaxRecentPackets = 30;
    constexpr int kPacketScanWindow = 200;
    constexpr int kMaxPacketIssues = 12;
    constexpr int kMaxProtocolTreeLines = 80;

    QJsonObject root;
    root["schema_version"] = "ai_context.v2";
    root["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    root["limitations"] = QJsonArray{
        "audio metadata only; no audio decode/playback pipeline",
        "online model invocation disabled by default",
        "bounded summary only; raw packet payloads, full captures, and full video frames are not included",
        "packet and NALU evidence is capped to recent windows to protect UI responsiveness and model context size"
    };

    QJsonObject summary;
    const QString url = m_urlInput ? m_urlInput->text().trimmed() : QString();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 elapsedMs = (m_sessionStartTimeMs > 0 && m_isAnalyzing)
        ? qMax<qint64>(0, nowMs - m_sessionStartTimeMs)
        : 0;
    summary["target_url"] = includeSensitive ? url : redactRtspUrl(url);
    summary["active_url"] = includeSensitive ? m_activeSessionUrl : redactRtspUrl(m_activeSessionUrl);
    summary["is_running"] = m_isAnalyzing;
    summary["started_at"] = m_sessionStartTimeMs > 0
        ? QDateTime::fromMSecsSinceEpoch(m_sessionStartTimeMs).toString(Qt::ISODate)
        : QString();
    summary["elapsed_ms"] = QString::number(elapsedMs);
    summary["elapsed_seconds"] = elapsedMs / 1000.0;
    summary["status"] = m_statusLabel ? m_statusLabel->text() : "unknown";
    summary["qos_sample_count"] = m_qosSamples.size();
    summary["gop_sample_count"] = m_gopHistory.size();
    summary["packet_window_count"] = m_packetManager ? static_cast<int>(qMin<size_t>(m_packetManager->count(), kPacketScanWindow)) : 0;

    ScoresContext scoresCtx;
    scoresCtx.analyzer = m_analyzer;
    scoresCtx.complianceScorer = m_complianceScorer;
    scoresCtx.transportScorer = m_transportScorer;
    scoresCtx.codecScorer = m_codecScorer;
    scoresCtx.qosSamples = const_cast<QVector<RTPStats>*>(&m_qosSamples);
    scoresCtx.gopHistory = const_cast<QVector<NALUInfo>*>(&m_gopHistory);
    scoresCtx.lastSdpInfo = const_cast<SDPInfo*>(&m_lastSdpInfo);
    const AssessmentSnapshot assessmentSnapshot = buildAssessmentSnapshot(scoresCtx);

    QJsonObject signalingSummary;
    const QVector<SignalingRecord> signalingRecords = m_analyzer ? m_analyzer->getSignalingRecords() : QVector<SignalingRecord>();
    int keepaliveCount = 0;
    int errorCount = 0;
    int responseCount = 0;
    QString latestState = m_isAnalyzing ? "waiting" : "idle";
    QString latestMethod;
    int latestStatusCode = 0;
    qint64 latestLatencyMs = 0;
    const int start = qMax(0, signalingRecords.size() - 120);
    for (int i = start; i < signalingRecords.size(); ++i) {
        const auto& rec = signalingRecords.at(i);
        if (isKeepAliveRecord(rec)) ++keepaliveCount;
        if (rec.statusCode >= 400) ++errorCount;
        if (rec.statusCode > 0) ++responseCount;
        latestState = rtspStateFromRecord(rec);
        latestMethod = rec.method;
        latestStatusCode = rec.statusCode;
        latestLatencyMs = rec.latencyMs;
    }
    signalingSummary["record_count"] = signalingRecords.size();
    signalingSummary["keepalive_count"] = keepaliveCount;
    signalingSummary["error_count"] = errorCount;
    signalingSummary["response_count"] = responseCount;
    signalingSummary["latest_state"] = latestState;
    signalingSummary["latest_state_label"] = describeRtspState(latestState);
    signalingSummary["latest_method"] = latestMethod;
    signalingSummary["latest_status_code"] = latestStatusCode;
    signalingSummary["latest_latency_ms"] = latestLatencyMs;
    root["signaling_summary"] = signalingSummary;
    summary["rtsp_state"] = signalingSummary.value("latest_state_label").toString("waiting");
    summary["rtsp_state_raw"] = signalingSummary.value("latest_state").toString("waiting");
    root["session_summary"] = summary;

    QJsonObject scoreSummary;
    scoreSummary["overall"] = m_overallScoreLabel ? m_overallScoreLabel->text() : QString();
    scoreSummary["category"] = m_scoreCategoryLabel ? m_scoreCategoryLabel->text() : QString();
    scoreSummary["compliance"] = m_complianceScoreLabel ? m_complianceScoreLabel->text() : QString();
    scoreSummary["transport"] = m_transportScoreLabel ? m_transportScoreLabel->text() : QString();
    scoreSummary["transport_confidence"] = m_transportConfidenceLabel ? m_transportConfidenceLabel->text() : QString();
    scoreSummary["codec"] = m_codecScoreLabel ? m_codecScoreLabel->text() : QString();
    root["score_summary"] = scoreSummary;

    QJsonObject assessmentSummary;
    assessmentSummary["overall_score"] = assessmentSnapshot.overallScore;
    assessmentSummary["category"] = assessmentSnapshot.category;
    assessmentSummary["category_color"] = assessmentSnapshot.categoryColor;
    assessmentSummary["compliance_score"] = assessmentSnapshot.compliance.overallScore;
    assessmentSummary["transport_score"] = assessmentSnapshot.transport.overallScore;
    assessmentSummary["codec_score"] = assessmentSnapshot.codec.overallScore;
    assessmentSummary["compliance_confidence"] = assessmentSnapshot.compliance.confidenceLevels.isEmpty()
        ? QString("level_c")
        : QString("mixed");
    assessmentSummary["transport_confidence"] = confidenceLevelLabel(assessmentSnapshot.transport.confidence);
    assessmentSummary["codec_has_sdp_parameters"] = assessmentSnapshot.codec.hasSdpParameters;
    assessmentSummary["codec_transmission_mode"] = parameterSetModeLabel(assessmentSnapshot.codec.transmissionMode);

    QJsonArray activeDeductions;
    for (auto it = assessmentSnapshot.compliance.deductionDetails.begin(); it != assessmentSnapshot.compliance.deductionDetails.end(); ++it) {
        activeDeductions.append(deductionToJson(it.key(), it.value(), assessmentSnapshot.compliance));
    }
    assessmentSummary["active_deductions"] = activeDeductions;

    QJsonArray matrixRows;
    for (const auto& row : assessmentSnapshot.matrixRows) {
        QJsonObject rowObj;
        rowObj["failed"] = row.failed;
        rowObj["dimension"] = row.dimension;
        rowObj["checkpoint"] = row.checkpoint;
        rowObj["standard"] = row.standard;
        rowObj["evidence"] = row.evidence;
        rowObj["score"] = row.score;
        matrixRows.append(rowObj);
    }
    assessmentSummary["matrix_rows"] = matrixRows;
    root["assessment_summary"] = assessmentSummary;

    QJsonObject qosSummary;
    QJsonArray qosSamples;
    if (!m_qosSamples.isEmpty()) {
        const int recentStart = qMax(0, m_qosSamples.size() - kMaxRecentQosSamples);
        for (int i = recentStart; i < m_qosSamples.size(); ++i) {
            qosSamples.append(qosSampleToJson(m_qosSamples.at(i)));
        }

        const int windowStart = qMax(0, m_qosSamples.size() - kQosWindow);
        double sumLoss = 0.0;
        double sumJitter = 0.0;
        double sumBitrate = 0.0;
        double maxLoss = 0.0;
        double maxJitter = 0.0;
        double minBitrate = -1.0;
        int count = 0;
        for (int i = windowStart; i < m_qosSamples.size(); ++i) {
            const auto& stats = m_qosSamples.at(i);
            const double loss = stats.totalPackets > 0 ? stats.lostPackets * 100.0 / double(stats.totalPackets) : 0.0;
            sumLoss += loss;
            sumJitter += stats.jitterMs;
            sumBitrate += stats.bitrateKbps;
            maxLoss = qMax(maxLoss, loss);
            maxJitter = qMax(maxJitter, stats.jitterMs);
            minBitrate = minBitrate < 0.0 ? stats.bitrateKbps : qMin(minBitrate, stats.bitrateKbps);
            ++count;
        }
        if (count > 0) {
            qosSummary["window_size"] = count;
            qosSummary["avg_loss_rate_pct"] = sumLoss / count;
            qosSummary["max_loss_rate_pct"] = maxLoss;
            qosSummary["avg_jitter_ms"] = sumJitter / count;
            qosSummary["max_jitter_ms"] = maxJitter;
            qosSummary["avg_bitrate_kbps"] = sumBitrate / count;
            qosSummary["min_bitrate_kbps"] = minBitrate;
        }
        qosSummary["latest"] = qosSampleToJson(m_qosSamples.last());
    }
    qosSummary["recent_samples"] = qosSamples;
    root["qos_network_summary"] = qosSummary;

    QJsonObject sdpSummary;
    sdpSummary["version"] = m_lastSdpInfo.version;
    sdpSummary["session_name"] = m_lastSdpInfo.sessionName;
    sdpSummary["connection_addr"] = m_lastSdpInfo.connectionAddr;
    sdpSummary["has_warnings"] = m_lastSdpInfo.hasWarnings;
    sdpSummary["warnings"] = QJsonArray::fromStringList(m_lastSdpInfo.warnings.mid(0, 12));
    sdpSummary["summary"] = summarizeSdpInfo(m_lastSdpInfo);
    QJsonArray mediaStreams;
    for (const auto& media : m_lastSdpInfo.mediaStreams) {
        QJsonObject mediaObj;
        mediaObj["media_type"] = media.mediaType;
        mediaObj["transport"] = media.transport;
        mediaObj["payload_type"] = media.payloadType;
        mediaObj["codec"] = media.codec;
        mediaObj["clock_rate"] = media.clockRate;
        mediaObj["profile_level_id"] = media.profileLevelId;
        mediaObj["control_url"] = media.controlUrl;
        mediaObj["has_sprop_parameter_sets"] = !media.spropParameterSets.isEmpty();
        QJsonObject attrs;
        int attrCount = 0;
        for (auto it = media.attributes.constBegin(); it != media.attributes.constEnd() && attrCount < 16; ++it, ++attrCount) {
            attrs[it.key()] = it.value().left(600);
        }
        mediaObj["attributes"] = attrs;
        mediaStreams.append(mediaObj);
    }
    sdpSummary["media_streams"] = mediaStreams;
    sdpSummary["raw_sdp_excerpt"] = m_lastSdpInfo.rawLines.join("\n").left(4000);
    root["sdp_summary"] = sdpSummary;
    root["live_fingerprint_summary"] = summarizeLiveFingerprint();
    root["sps_summary"] = summarizeLiveFingerprint();
    root["fingerprint_summary"] = summarizeLiveFingerprint();
    root["sdp_fingerprint_summary"] = summarizeSdpInfo(m_lastSdpInfo);

    int idrCount = 0;
    int pCount = 0;
    int bCount = 0;
    int spsCount = 0;
    int ppsCount = 0;
    int vpsCount = 0;
    int seiCount = 0;
    int invalidCount = 0;
    qint64 lastIdr = 0;
    qint64 maxIdrGap = 0;
    qint64 sumIdrGap = 0;
    int idrGapCount = 0;
    QJsonArray recentNalus;
    const int naluStart = qMax(0, m_gopHistory.size() - kMaxRecentNalus);
    for (int i = 0; i < m_gopHistory.size(); ++i) {
        const auto& info = m_gopHistory.at(i);
        switch (info.type) {
        case NALUType::IDR:
            ++idrCount;
            if (lastIdr > 0 && info.timestampMs > lastIdr) {
                const qint64 gap = info.timestampMs - lastIdr;
                maxIdrGap = qMax(maxIdrGap, gap);
                sumIdrGap += gap;
                ++idrGapCount;
            }
            lastIdr = info.timestampMs;
            break;
        case NALUType::P_Slice:
        case NALUType::Slice:
            ++pCount;
            break;
        case NALUType::B_Slice:
            ++bCount;
            break;
        case NALUType::SPS:
            ++spsCount;
            break;
        case NALUType::PPS:
            ++ppsCount;
            break;
        case NALUType::VPS:
            ++vpsCount;
            break;
        case NALUType::SEI:
            ++seiCount;
            break;
        default:
            break;
        }
        if (!info.complianceValid) {
            ++invalidCount;
        }
        if (i >= naluStart) {
            QJsonObject nalu;
            nalu["pts_ms"] = QString::number(info.timestampMs);
            nalu["type"] = naluTypeLabel(info);
            nalu["size_bytes"] = info.size;
            nalu["video_frame_no"] = QString::number(info.videoFrameNo);
            nalu["gop_index"] = QString::number(info.gopIndex);
            nalu["keyframe"] = info.isKeyFrame;
            nalu["compliance_valid"] = info.complianceValid;
            if (!info.complianceValid) {
                nalu["compliance_error"] = info.complianceError.left(300);
            }
            recentNalus.append(nalu);
        }
    }

    QJsonObject gopSummary;
    gopSummary["source_type"] = "gop_video_diagnostics";
    gopSummary["source_id"] = "shared.gop_video_diagnostics";
    gopSummary["source_scope"] = "shared_diagnostics";
    gopSummary["source_partition"] = QJsonArray{
        "frame_sequence",
        "gop_span",
        "decoder_flags",
        "packet_health"
    };
    gopSummary["total_cached_nalus"] = m_gopHistory.size();
    gopSummary["idr_count"] = idrCount;
    gopSummary["p_slice_count"] = pCount;
    gopSummary["b_slice_count"] = bCount;
    gopSummary["sps_count"] = spsCount;
    gopSummary["pps_count"] = ppsCount;
    gopSummary["vps_count"] = vpsCount;
    gopSummary["sei_count"] = seiCount;
    gopSummary["invalid_nalu_count"] = invalidCount;
    gopSummary["avg_idr_interval_ms"] = idrGapCount > 0 ? sumIdrGap / double(idrGapCount) : 0.0;
    gopSummary["max_idr_interval_ms"] = QString::number(maxIdrGap);
    gopSummary["recent_nalu_sequence"] = recentNalus;
    QJsonArray gopEvidence;
    if (idrCount == 0 && !m_gopHistory.isEmpty()) {
        gopEvidence.append("No IDR NALU observed in the bounded GOP/NALU cache.");
    }
    if (maxIdrGap > 5000) {
        gopEvidence.append(QString("Max observed IDR interval exceeds 5000 ms: %1 ms.").arg(maxIdrGap));
    }
    if (invalidCount > 0) {
        gopEvidence.append(QString("NALU compliance failures observed: %1.").arg(invalidCount));
    }
    gopSummary["diagnostic_evidence"] = gopEvidence;
    root["gop_video_diagnostics"] = gopSummary;

    QJsonObject packetLayer;
    if (m_packetManager) {
        const size_t totalPackets = m_packetManager->count();
        const size_t scanCount = qMin<size_t>(totalPackets, kPacketScanWindow);
        const size_t scanStart = totalPackets > scanCount ? totalPackets - scanCount : 0;
        QMap<QString, int> protocolCounts;
        QMap<QString, int> truthCounts;
        int seqGapPackets = 0;
        int damagedPackets = 0;
        int criticalPackets = 0;
        QJsonArray packetIssues;
        QJsonArray recentPackets;

        for (size_t i = scanStart; i < totalPackets; ++i) {
            const PacketSummary packet = m_packetManager->getAt(i);
            const QString protocol = packet.protocol.isEmpty() ? "Unknown" : packet.protocol;
            protocolCounts[protocol] += 1;
            truthCounts[truthSourceLabel(packet.truthSource)] += 1;
            if (packet.hasSeqGap) {
                ++seqGapPackets;
            }
            if (packet.healthStatus == PacketSummary::DAMAGED) {
                ++damagedPackets;
            } else if (packet.healthStatus == PacketSummary::CRITICAL) {
                ++criticalPackets;
            }
            if ((packet.hasSeqGap || packet.healthStatus != PacketSummary::HEALTHY) && packetIssues.size() < kMaxPacketIssues) {
                QJsonObject issue;
                issue["frame_number"] = QString::number(packet.frameNumber);
                issue["timestamp_sec"] = packet.timestamp;
                issue["protocol"] = protocol;
                issue["rtp_seq"] = packet.rtpSeq;
                issue["loss_count"] = packet.lossCount;
                issue["health"] = packetHealthLabel(packet.healthStatus);
                issue["truth_source"] = truthSourceLabel(packet.truthSource);
                issue["info"] = packet.info.left(500);
                packetIssues.append(issue);
            }
            if (totalPackets - i <= kMaxRecentPackets) {
                QJsonObject recent;
                recent["frame_number"] = QString::number(packet.frameNumber);
                recent["timestamp_sec"] = packet.timestamp;
                recent["src"] = includeSensitive ? packet.srcIp : QString("[redacted]");
                recent["dst"] = includeSensitive ? packet.dstIp : QString("[redacted]");
                recent["protocol"] = protocol;
                recent["length"] = static_cast<int>(packet.length);
                recent["rtp_seq"] = packet.rtpSeq;
                recent["video_frame_no"] = QString::number(packet.videoFrameNo);
                recent["nalu_type"] = packet.naluType;
                recent["keyframe"] = packet.isKeyframe;
                recent["fu_start"] = packet.fuStart;
                recent["fu_end"] = packet.fuEnd;
                recent["complete"] = packet.isComplete;
                recent["health"] = packetHealthLabel(packet.healthStatus);
                recent["info"] = packet.info.left(500);
                recentPackets.append(recent);
            }
        }

        QJsonObject protocolDistribution;
        for (auto it = protocolCounts.constBegin(); it != protocolCounts.constEnd(); ++it) {
            protocolDistribution[it.key()] = it.value();
        }
        QJsonObject truthDistribution;
        for (auto it = truthCounts.constBegin(); it != truthCounts.constEnd(); ++it) {
            truthDistribution[it.key()] = it.value();
        }
        packetLayer["total_cached_packets"] = static_cast<int>(qMin<size_t>(totalPackets, INT_MAX));
        packetLayer["scan_window"] = static_cast<int>(scanCount);
        packetLayer["protocol_distribution"] = protocolDistribution;
        packetLayer["truth_source_distribution"] = truthDistribution;
        packetLayer["seq_gap_packets"] = seqGapPackets;
        packetLayer["damaged_packets"] = damagedPackets;
        packetLayer["critical_packets"] = criticalPackets;
        packetLayer["key_issues"] = packetIssues;
        packetLayer["recent_packets"] = recentPackets;
    }
    root["packet_protocol_layer_summary"] = packetLayer;

    QJsonObject deepSummary;
    deepSummary["source_type"] = "deep_analysis_summary";
    deepSummary["source_id"] = "shared.deep_analysis_summary";
    deepSummary["source_scope"] = "shared_diagnostics";
    deepSummary["source_partition"] = QJsonArray{
        "protocol_tree",
        "recent_nalus",
        "discovered_protocols"
    };
    QStringList discoveredProtocols;
    for (const QString& protocol : m_discoveredProtocols) {
        discoveredProtocols << protocol;
    }
    discoveredProtocols.sort();
    deepSummary["discovered_protocols"] = QJsonArray::fromStringList(discoveredProtocols);
    if (m_protocolTree && m_protocolTree->topLevelItemCount() > 0) {
        QStringList lines;
        for (int i = 0; i < m_protocolTree->topLevelItemCount() && lines.size() < kMaxProtocolTreeLines; ++i) {
            collectTreeLines(m_protocolTree->topLevelItem(i), 0, lines, kMaxProtocolTreeLines);
        }
        deepSummary["selected_protocol_tree_excerpt"] = lines.join("\n");
    }
    if (m_packetCountLabel) {
        deepSummary["packet_window_label"] = m_packetCountLabel->text();
    }
    if (m_totalGlobalCountLabel) {
        deepSummary["total_global_label"] = m_totalGlobalCountLabel->text();
    }
    root["deep_analysis_summary"] = deepSummary;

    QJsonArray anomalies;
    const int maxAnomalies = qMin(20, m_anomalySnapshots.size());
    for (int i = qMax(0, m_anomalySnapshots.size() - maxAnomalies); i < m_anomalySnapshots.size(); ++i) {
        anomalies.append(m_anomalySnapshots.at(i));
    }
    QJsonObject signalingEvidence;
    signalingEvidence["source_type"] = "signaling_shadow_log";
    signalingEvidence["source_id"] = "signaling.shadow.latest";
    signalingEvidence["record_count"] = m_signalingShadowLog.isEmpty() ? 0 : m_signalingShadowLog.count('\n') + 1;
    signalingEvidence["excerpt_char_limit"] = 4000;
    signalingEvidence["excerpt"] = m_signalingShadowLog.left(4000);

    QJsonObject evidenceSchema;
    evidenceSchema["schema_version"] = "evidence_schema.v1";
    evidenceSchema["bounded"] = true;
    evidenceSchema["field_naming"] = "snake_case";
    evidenceSchema["time_unit"] = "milliseconds unless key suffix is _sec or _seconds";
    evidenceSchema["rate_unit"] = "percent for keys ending with _pct; kilobits per second for bitrate_kbps";
    evidenceSchema["sensitive_fields"] = includeSensitive ? "included" : "redacted";
    evidenceSchema["primary_sections"] = QJsonArray{
        "session_summary",
        "score_summary",
        "assessment_summary",
        "qos_network_summary",
        "sdp_summary",
        "gop_video_diagnostics",
        "packet_protocol_layer_summary",
        "deep_analysis_summary",
        "event_timeline"
    };

    QJsonArray evidenceSummary;
    auto appendEvidenceSummary = [&evidenceSummary](const QString& sourceType,
                                                    const QString& sourceId,
                                                    const QString& title,
                                                    int count,
                                                    const QString& unit,
                                                    const QString& confidence,
                                                    const QString& notes) {
        QJsonObject item;
        item["source_type"] = sourceType;
        item["source_id"] = sourceId;
        item["title"] = title;
        item["count"] = count;
        item["unit"] = unit;
        item["confidence"] = confidence;
        item["notes"] = notes;
        evidenceSummary.append(item);
    };
    appendEvidenceSummary("qos", "qos_network_summary.recent_samples",
                          "Recent QoS samples", qosSamples.size(), "samples",
                          qosSamples.isEmpty() ? "low" : "medium",
                          QString("Latest %1 samples plus aggregate window fields.").arg(kMaxRecentQosSamples));
    appendEvidenceSummary("sdp", "sdp_summary.media_streams",
                          "SDP media streams", mediaStreams.size(), "streams",
                          mediaStreams.isEmpty() ? "low" : "high",
                          "Parsed SDP media descriptions and bounded attributes.");
    appendEvidenceSummary("gop", "gop_video_diagnostics.recent_nalu_sequence",
                          "Recent NALU sequence", recentNalus.size(), "nalus",
                          recentNalus.isEmpty() ? "low" : "medium",
                          QString("Latest %1 cached NALU records.").arg(kMaxRecentNalus));
    appendEvidenceSummary("packet", "packet_protocol_layer_summary.recent_packets",
                          "Recent packet summaries", packetLayer.value("recent_packets").toArray().size(), "packets",
                          packetLayer.isEmpty() ? "low" : "medium",
                          QString("Packet scan window capped at %1 records.").arg(kPacketScanWindow));
    appendEvidenceSummary("anomaly", "evidence.anomalies",
                          "Recent anomaly snapshots", anomalies.size(), "items",
                          anomalies.isEmpty() ? "low" : "medium",
                          "Latest bounded anomaly snapshots from the analyzer.");
    appendEvidenceSummary("signaling", "evidence.signaling_shadow",
                          "Signaling shadow excerpt", signalingEvidence.value("record_count").toInt(), "lines",
                          m_signalingShadowLog.isEmpty() ? "low" : "medium",
                          "Excerpt is capped and may omit older signaling lines.");
    appendEvidenceSummary("assessment", "assessment_summary.active_deductions",
                          "Assessment deductions", activeDeductions.size(), "items",
                          activeDeductions.isEmpty() ? "low" : "high",
                          "Deterministic deduction details with ownership and source references.");

    root["evidence_schema"] = evidenceSchema;
    root["evidence_summary"] = evidenceSummary;
    root["evidence"] = QJsonObject{
        {"anomalies", anomalies},
        {"signaling_shadow", signalingEvidence},
        {"signaling_shadow_excerpt", signalingEvidence.value("excerpt").toString()}
    };

    QJsonObject sharedContext;
    sharedContext["session_summary"] = summary;
    sharedContext["signaling_summary"] = signalingSummary;
    sharedContext["score_summary"] = scoreSummary;
    sharedContext["assessment_summary"] = assessmentSummary;
    sharedContext["qos_network_summary"] = qosSummary;
    sharedContext["sdp_summary"] = sdpSummary;
    sharedContext["gop_video_diagnostics"] = gopSummary;
    sharedContext["packet_protocol_layer_summary"] = packetLayer;
    sharedContext["evidence_summary"] = evidenceSummary;
    sharedContext["evidence"] = root.value("evidence").toObject();

    QJsonObject aiViewOverlay;
    aiViewOverlay["source_type"] = "ai_view_overlay";
    aiViewOverlay["source_id"] = "ai.analysis.sidebar";
    aiViewOverlay["source_scope"] = "tab_local_view_state";
    aiViewOverlay["source_freshness"] = "derived_on_demand";
    aiViewOverlay["preview_refresh_ms"] = m_aiState.lastContextPreviewRefreshMs;
    aiViewOverlay["context_dirty"] = m_aiState.contextDirty;
    aiViewOverlay["active_provider_index"] = m_aiState.activeProviderIndex;
    aiViewOverlay["chat_message_count"] = m_aiState.chatMessages.size();
    aiViewOverlay["last_tab_name"] = m_aiState.contextLastTabName;

    QJsonObject deepViewOverlay;
    deepViewOverlay["source_type"] = "deep_diagnosis_view_overlay";
    deepViewOverlay["source_id"] = "deep.diagnosis.panel";
    deepViewOverlay["source_scope"] = "tab_local_view_state";
    deepViewOverlay["source_freshness"] = "derived_on_demand";
    deepViewOverlay["source_partition"] = QJsonArray{
        "packet_window_label",
        "total_global_label",
        "filter_source",
        "filter_dest",
        "filter_protocol"
    };
    deepViewOverlay["packet_window_label"] = m_packetCountLabel ? m_packetCountLabel->text() : QString();
    deepViewOverlay["total_global_label"] = m_totalGlobalCountLabel ? m_totalGlobalCountLabel->text() : QString();
    deepViewOverlay["filter_source"] = m_filterSource ? m_filterSource->text() : QString();
    deepViewOverlay["filter_dest"] = m_filterDest ? m_filterDest->text() : QString();
    deepViewOverlay["filter_protocol"] = m_filterProtocol ? m_filterProtocol->text() : QString();

    root["context_layers"] = QJsonObject{
        {"shared", sharedContext},
        {"views", QJsonObject{
            {"ai_analysis", aiViewOverlay},
            {"deep_diagnosis", deepViewOverlay}
        }}
    };

    QJsonArray recentEvents;
    QJsonArray recentWarnings;
    QJsonObject eventCounts;
    const int eventStart = qMax(0, m_aiState.contextEvents.size() - 20);
    for (int i = 0; i < m_aiState.contextEvents.size(); ++i) {
        const QVariantMap event = m_aiState.contextEvents.at(i).toMap();
        const QString type = event.value("event_type").toString();
        eventCounts[type] = eventCounts.value(type).toInt() + 1;
        if (i >= eventStart) {
            recentEvents.append(QJsonObject::fromVariantMap(event));
        }
        const QString severity = event.value("severity").toString();
        if ((severity == "warning" || severity == "error") && recentWarnings.size() < 10) {
            recentWarnings.prepend(QJsonObject::fromVariantMap(event));
        }
    }
    root["event_timeline"] = QJsonObject{
        {"total_events", m_aiState.contextEvents.size()},
        {"recent_events", recentEvents},
        {"recent_warnings", recentWarnings},
        {"event_counts", eventCounts}
    };
    root["limitations"] = QJsonArray{
        "Preview is condensed and tab-scoped overlays are shown separately from shared diagnostics.",
        "Packet, GOP, and deep view labels are UI-derived hints, not primary evidence."
    };
    return root;
}

QString RTSPAnalysisPage::buildAiContextPreviewText(const QJsonObject& context) const
{
    const QJsonObject layers = context.value("context_layers").toObject();
    const QJsonObject viewLayers = layers.value("views").toObject();
    const QJsonObject session = context.value("session_summary").toObject();
    const QJsonObject signaling = context.value("signaling_summary").toObject();
    const QJsonObject assessment = context.value("assessment_summary").toObject();
    const QJsonObject qos = context.value("qos_network_summary").toObject();
    const QJsonObject sdp = context.value("sdp_summary").toObject();
    const QJsonObject gop = context.value("gop_video_diagnostics").toObject();
    const QJsonObject packets = context.value("packet_protocol_layer_summary").toObject();
    const QJsonObject deepAnalysis = context.value("deep_analysis_summary").toObject();
    const QJsonObject timeline = context.value("event_timeline").toObject();
    const QJsonArray evidenceSummary = context.value("evidence_summary").toArray();

    QStringList lines;
    lines << "AI Context";
    lines << "Preview: condensed summary. Send, Copy Context, and Export Context use the complete bounded JSON.";
    lines << "";
    lines << "Shared Diagnostics";
    lines << "This section is authoritative and independent of the active tab.";
    lines << QString("RTSP: %1").arg(session.value("active_url").toString().isEmpty()
        ? session.value("target_url").toString()
        : session.value("active_url").toString());
    lines << QString("Status: %1").arg(session.value("status").toString("unknown"));
    lines << QString("Started: %1").arg(session.value("started_at").toString().isEmpty()
        ? QString("not started")
        : session.value("started_at").toString());
    lines << QString("Runtime: %1 seconds").arg(QString::number(session.value("elapsed_seconds").toDouble(), 'f', 1));
    lines << QString("RTSP state: %1").arg(signaling.value("latest_state_label").toString("waiting"));
    if (!assessment.isEmpty()) {
        lines << QString("Assessment: %1 (%2)")
            .arg(QString::number(assessment.value("overall_score").toDouble(), 'f', 1),
                 assessment.value("category").toString("unknown"));
    }
    lines << "";
    lines << "Shared Data Sources";
    if (!evidenceSummary.isEmpty()) {
        for (const QJsonValue& value : evidenceSummary) {
            const QJsonObject item = value.toObject();
            lines << QString("%1: %2 %3 (%4)")
                .arg(item.value("title").toString(),
                     QString::number(item.value("count").toInt()),
                     item.value("unit").toString(),
                     item.value("confidence").toString("unknown"));
        }
    } else {
        lines << QString("QoS: %1 samples").arg(session.value("qos_sample_count").toInt());
        lines << QString("GOP/NALU: %1 cached records").arg(gop.value("total_cached_nalus").toInt());
        lines << QString("SDP: %1").arg(sdp.value("media_streams").toArray().isEmpty() ? "not available" : "available");
        lines << QString("Packets: recent %1 scanned / %2 included")
            .arg(packets.value("scan_window").toInt())
            .arg(packets.value("recent_packets").toArray().size());
    }
    lines << QString("Events: %1 recorded").arg(timeline.value("total_events").toInt());
    lines << "";
    lines << "Deep Diagnosis Overlay";
    lines << "This section is tab-scoped UI state layered on top of shared diagnostics.";
    const QJsonObject deepView = viewLayers.value("deep_diagnosis").toObject();
    if (!deepView.isEmpty()) {
        lines << QString("Source: %1 / %2")
            .arg(deepView.value("source_type").toString("deep_diagnosis_view_overlay"),
                 deepView.value("source_id").toString("deep.diagnosis.panel"));
        lines << QString("Packet window label: %1").arg(deepView.value("packet_window_label").toString("n/a"));
        lines << QString("Global label: %1").arg(deepView.value("total_global_label").toString("n/a"));
        lines << QString("Filter: src=%1 dst=%2 proto=%3")
            .arg(deepView.value("filter_source").toString(),
                 deepView.value("filter_dest").toString(),
                 deepView.value("filter_protocol").toString());
        if (!deepAnalysis.isEmpty()) {
        lines << QString("Deep analysis summary: %1 protocols, %2 cached NALUs, %3 packet rows")
            .arg(deepAnalysis.value("discovered_protocols").toArray().size())
            .arg(gop.value("total_cached_nalus").toInt())
            .arg(deepView.value("packet_window_label").toString("n/a"));
        const QJsonArray deepSources = deepAnalysis.value("source_partition").toArray();
        if (!deepSources.isEmpty()) {
            QStringList sourceNames;
            for (const QJsonValue& source : deepSources) {
                sourceNames << source.toString();
            }
            lines << QString("Deep analysis sources: %1").arg(sourceNames.join(", "));
        }
        const QJsonArray deepViewSources = deepView.value("source_partition").toArray();
        if (!deepViewSources.isEmpty()) {
            QStringList sourceNames;
            for (const QJsonValue& source : deepViewSources) {
                sourceNames << source.toString();
            }
            lines << QString("Deep overlay sources: %1").arg(sourceNames.join(", "));
        }
        lines << "Source partitions: shared diagnostics are authoritative; deep diagnosis overlays are tab-local.";
        lines << QString("Protocols discovered: %1").arg(deepAnalysis.value("discovered_protocols").toArray().size());
    }
    } else if (!deepAnalysis.isEmpty()) {
        lines << QString("Protocols discovered: %1").arg(deepAnalysis.value("discovered_protocols").toArray().size());
    }
    lines << "";
    lines << "AI View State";
    lines << "This section reflects the AI sidebar state, not additional capture evidence.";
    const QJsonObject aiView = viewLayers.value("ai_analysis").toObject();
    if (!aiView.isEmpty()) {
        lines << QString("Source: %1 / %2")
            .arg(aiView.value("source_type").toString("ai_view_overlay"),
                 aiView.value("source_id").toString("ai.analysis.sidebar"));
        lines << QString("Dirty: %1").arg(aiView.value("context_dirty").toBool() ? "yes" : "no");
        lines << QString("Chat messages: %1").arg(aiView.value("chat_message_count").toInt());
    }
    lines << "Audio: metadata only";
    lines << "";
    lines << "Key Evidence";
    lines << QString("- Signaling: %1 records, %2 keepalive, latest %3")
        .arg(signaling.value("record_count").toInt())
        .arg(signaling.value("keepalive_count").toInt())
        .arg(signaling.value("latest_state").toString("waiting"));
    const QString liveFingerprintSummary = context.value("live_fingerprint_summary").toString();
    if (!liveFingerprintSummary.isEmpty()) {
        lines << QString("- Live in-band fingerprint: %1").arg(liveFingerprintSummary);
    }
    const QString sdpFingerprintSummary = context.value("sdp_fingerprint_summary").toString();
    if (!sdpFingerprintSummary.isEmpty()) {
        lines << QString("- SDP declaration summary: %1").arg(sdpFingerprintSummary);
    }
    if (qos.contains("latest")) {
        const QJsonObject latest = qos.value("latest").toObject();
        lines << QString("- Loss: %1%, jitter: %2 ms, bitrate: %3 kbps")
            .arg(QString::number(latest.value("rtp_loss_rate_pct").toDouble(), 'f', 2))
            .arg(QString::number(latest.value("jitter_ms").toDouble(), 'f', 1))
            .arg(QString::number(latest.value("bitrate_kbps").toDouble(), 'f', 0));
    }
    lines << QString("- Max IDR interval: %1 ms").arg(gop.value("max_idr_interval_ms").toString("0"));
    lines << QString("- Packet issues: %1 critical, %2 damaged, %3 sequence gaps")
        .arg(packets.value("critical_packets").toInt())
        .arg(packets.value("damaged_packets").toInt())
        .arg(packets.value("seq_gap_packets").toInt());
    if (!deepAnalysis.isEmpty()) {
        lines << QString("- Deep analysis overlay: %1 protocols discovered, packet label %2, total global %3")
            .arg(deepAnalysis.value("discovered_protocols").toArray().size())
            .arg(deepAnalysis.value("packet_window_label").toString("n/a"))
            .arg(deepAnalysis.value("total_global_label").toString("n/a"));
    }
    if (!assessment.isEmpty()) {
        const QJsonArray deductions = assessment.value("active_deductions").toArray();
        lines << QString("- Active deductions: %1").arg(deductions.size());
        for (int i = 0; i < deductions.size() && i < 3; ++i) {
            const QJsonObject item = deductions.at(i).toObject();
            lines << QString("- %1 [%2] %3 (%4)")
                .arg(item.value("ownership").toString(),
                     item.value("confidence").toString(),
                     item.value("reason").toString(),
                     item.value("detail").toString());
        }
    }
    const QJsonArray warnings = timeline.value("recent_warnings").toArray();
    for (int i = 0; i < warnings.size() && i < 3; ++i) {
        const QJsonObject event = warnings.at(i).toObject();
        lines << QString("- %1: %2")
            .arg(event.value("event_type").toString(),
                 event.value("summary").toString());
    }
    lines << "";
    lines << "Limitations";
    const QJsonArray limitations = context.value("limitations").toArray();
    for (const QJsonValue& limitation : limitations) {
        lines << QString("- %1").arg(limitation.toString());
    }
    return lines.join('\n');
}

void RTSPAnalysisPage::markAiContextDirty()
{
    m_aiState.contextDirty = true;
}

void RTSPAnalysisPage::appendAiContextEvent(const QString& type,
                                            const QString& source,
                                            const QString& summary,
                                            const QString& severity,
                                            const QJsonObject& evidence)
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 lastMs = m_aiState.lastEventByTypeMs.value(type, 0);
    if (lastMs > 0 && nowMs - lastMs < 10000 && severity == "info") {
        markAiContextDirty();
        return;
    }
    m_aiState.lastEventByTypeMs[type] = nowMs;

    QVariantMap event;
    event["time"] = QDateTime::fromMSecsSinceEpoch(nowMs).toString(Qt::ISODate);
    event["elapsed_ms"] = m_sessionStartTimeMs > 0 ? nowMs - m_sessionStartTimeMs : 0;
    event["event_type"] = type;
    event["source"] = source;
    event["summary"] = summary.left(500);
    event["severity"] = severity;
    event["evidence"] = evidence.toVariantMap();
    m_aiState.contextEvents.append(event);
    while (m_aiState.contextEvents.size() > 200) {
        m_aiState.contextEvents.removeFirst();
    }
    markAiContextDirty();
}

void RTSPAnalysisPage::refreshAiContextPreview(bool force)
{
    if (!m_aiContextPreview) {
        return;
    }
    if (!force && !m_aiState.contextDirty) {
        return;
    }
    if (!force && m_analysisTabs && m_analysisTabs->currentWidget() != m_aiAnalysisWidget) {
        return;
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (!force && m_aiState.lastContextPreviewRefreshMs > 0 && nowMs - m_aiState.lastContextPreviewRefreshMs < 5000) {
        return;
    }
    if (!force) {
        if (auto* bar = m_aiContextPreview->verticalScrollBar()) {
            if (bar->maximum() > 0 && bar->value() < bar->maximum()) {
                return;
            }
        }
    }
    const QJsonObject context = buildAiContextSnapshot(false);
    m_aiContextPreview->setPlainText(buildAiContextPreviewText(context));
    m_aiState.lastContextPreviewRefreshMs = nowMs;
    m_aiState.contextDirty = false;
}

void RTSPAnalysisPage::refreshAiContextPreviewForActiveTab(bool force)
{
    if (!m_analysisTabs || m_analysisTabs->currentWidget() != m_aiAnalysisWidget) {
        if (!force) {
            return;
        }
    }
    refreshAiContextPreview(force);
}

void RTSPAnalysisPage::onAiCopyContext()
{
    const QJsonDocument doc(buildAiContextSnapshot(false));
    if (m_aiContextPreview) {
        m_aiContextPreview->setPlainText(buildAiContextPreviewText(doc.object()));
        m_aiState.contextDirty = false;
    }
    QGuiApplication::clipboard()->setText(QString::fromUtf8(doc.toJson(QJsonDocument::Indented)));
}

void RTSPAnalysisPage::onAiExportChatHistory()
{
    const QString filePath = QFileDialog::getSaveFileName(
        this,
        "Export Chat History",
        QString("ai_chat_%1.html").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "HTML Files (*.html);;Markdown Files (*.md);;Text Files (*.txt)");
    if (filePath.isEmpty()) {
        return;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("Failed to export chat history");
        }
        return;
    }

    QTextStream out(&file);
    if (filePath.endsWith(".html", Qt::CaseInsensitive)) {
        out << "<html><body style='font-family:Segoe UI,Arial,sans-serif;'>\n";
        for (const QVariant& value : m_aiState.chatMessages) {
            out << chatBubbleHtml(value.toMap()) << "\n";
        }
        out << "</body></html>\n";
    } else {
        for (const QVariant& value : m_aiState.chatMessages) {
            const QVariantMap message = value.toMap();
            out << "## " << chatRoleLabel(message.value("role").toString())
                << " - " << message.value("timestamp").toString() << "\n\n";
            out << message.value("content").toString() << "\n\n";
        }
    }
    file.close();

    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("Chat history exported");
    }
}

void RTSPAnalysisPage::onAiClearChatHistory()
{
    m_aiState.chatMessages.clear();
    saveAiChatHistory();
    renderAiChatHistory();
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("Chat history cleared");
    }
}

void RTSPAnalysisPage::onAiToggleImmersiveChat()
{
    applyAiChatImmersiveMode(!m_aiState.chatImmersive);
}

void RTSPAnalysisPage::applyAiChatImmersiveMode(bool enabled)
{
    m_aiState.chatImmersive = enabled;
    if (m_videoContainer) {
        m_videoContainer->setVisible(!enabled);
    }
    if (m_videoWidget) {
        m_videoWidget->setPreviewSuspended(enabled);
    }
    if (m_aiImmersiveChatBtn) {
        m_aiImmersiveChatBtn->setText(enabled ? "Exit Immersive" : "Immersive");
    }
    if (enabled && m_analysisTabs && m_aiAnalysisWidget) {
        const int index = m_analysisTabs->indexOf(m_aiAnalysisWidget);
        if (index >= 0) {
            m_analysisTabs->setCurrentIndex(index);
        }
    }
    if (m_mainSplitter) {
        m_mainSplitter->setSizes(enabled ? QList<int>{0, 1} : QList<int>{900, 900});
    }
}

void RTSPAnalysisPage::onAiExportContext()
{
    const QString filePath = QFileDialog::getSaveFileName(
        this,
        "Export AI Context",
        QString("ai_context_%1.json").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "JSON Files (*.json)");
    if (filePath.isEmpty()) {
        return;
    }
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return;
    }
    const QJsonDocument doc(buildAiContextSnapshot(false));
    file.write(doc.toJson(QJsonDocument::Indented));
    file.close();
}

} // namespace nccs
