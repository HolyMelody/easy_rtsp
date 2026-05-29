#include "RTSPAnalysisPage.h"

#include <QUrl>
#include <QDateTime>
#include <QDesktopServices>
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

#include <algorithm>
#include <climits>
#include <functional>
#include <memory>

#include "ui/qt/LocalAiChatServer.h"
#include "analysis/ScoresUpdater.h"
#include "infrastructure/EnvironmentChecker.h"
#include "infrastructure/settings/AiProviderSettingsStore.h"
#include "ui/qt/AiAnalysisOrchestrator.h"
#include "ui/qt/ThemeManager.h"
#include "ui/qt/AiChatDelegate.h"
#include "ui/qt/AiChatModel.h"
#include "ui/qt/AiEvidenceProvider.h"
#include "ui/qt/AiToolCardWidget.h"
#include "ui/qt/PacketDetailPresenter.h"

#include <QAbstractItemView>
#include <QListView>
#include <QListWidget>
#include <QListWidgetItem>

namespace nccs {

namespace {

QString renderMarkdownFragment(const QString& text)
{
    QString html;
    const QStringList lines = text.split('\n');
    bool inList = false;
    bool inCode = false;
    bool inTable = false;
    auto closeList = [&]() {
        if (inList) {
            html += "</ul>";
            inList = false;
        }
    };
    auto closeTable = [&]() {
        if (inTable) {
            html += "</tbody></table>";
            inTable = false;
        }
    };
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.startsWith("```")) {
            closeList();
            closeTable();
            if (inCode) {
                html += "</code></pre>";
                inCode = false;
            } else {
                html += "<pre style='background:#0f172a;color:#e2e8f0;padding:12px;border-radius:12px;overflow:auto;'><code>";
                inCode = true;
            }
            continue;
        }
        if (inCode) {
            html += rawLine.toHtmlEscaped() + "\n";
            continue;
        }
        if (line.isEmpty()) {
            closeList();
            closeTable();
            html += "<br>";
            continue;
        }
        if (line.startsWith("|") && line.endsWith("|") && line.count('|') >= 2) {
            const QStringList cells = line.mid(1, line.size() - 2).split('|');
            const bool isSeparator = std::all_of(cells.begin(), cells.end(), [](const QString& cell) {
                const QString trimmed = cell.trimmed();
                return !trimmed.isEmpty() && trimmed.count('-') >= qMax(1, trimmed.size() / 2);
            });
            if (isSeparator) {
                continue;
            }
            closeList();
            if (!inTable) {
                html += "<table style='width:100%;border-collapse:collapse;margin:8px 0;'><tbody>";
                inTable = true;
            }
            html += "<tr>";
            for (const QString& cell : cells) {
                html += "<td style='border:1px solid #CBD5E1;padding:6px 8px;vertical-align:top;'>";
                html += cell.trimmed().toHtmlEscaped();
                html += "</td>";
            }
            html += "</tr>";
            continue;
        }
        closeTable();
        if (line.startsWith("### ")) {
            closeList();
            html += "<h3 style='margin:8px 0 4px 0;font-size:15px;'>" + line.mid(4).toHtmlEscaped() + "</h3>";
            continue;
        }
        if (line.startsWith("## ")) {
            closeList();
            html += "<h2 style='margin:10px 0 6px 0;font-size:16px;'>" + line.mid(3).toHtmlEscaped() + "</h2>";
            continue;
        }
        if (line.startsWith("# ")) {
            closeList();
            html += "<h1 style='margin:10px 0 6px 0;font-size:18px;'>" + line.mid(2).toHtmlEscaped() + "</h1>";
            continue;
        }
        if (line == "---" || line == "***") {
            closeList();
            html += "<hr style='border:none;border-top:1px solid #E2E8F0;margin:10px 0;'>";
            continue;
        }
        if (line.startsWith("- ") || line.startsWith("* ")) {
            if (!inList) {
                html += "<ul style='margin:4px 0 4px 20px;'>";
                inList = true;
            }
            html += "<li>" + line.mid(2).toHtmlEscaped() + "</li>";
            continue;
        }
        {
            static const QRegularExpression orderedListRx(R"(^\d+\.\s+)");
            const auto match = orderedListRx.match(rawLine);
            if (match.hasMatch()) {
                if (!inList) {
                    html += "<ol style='margin:4px 0 4px 20px;'>";
                    inList = true;
                }
                html += "<li>" + rawLine.mid(match.capturedLength()).toHtmlEscaped() + "</li>";
                continue;
            }
        }
        closeList();
        html += "<p style='margin:6px 0;line-height:1.6;'>" + rawLine.toHtmlEscaped() + "</p>";
    }
    if (inCode) {
        html += "</code></pre>";
    }
    closeList();
    closeTable();
    return html;
}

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

QString buildRecentChatHistoryForPrompt(const QVariantList& chatMessages, int maxTurns = 6)
{
    if (chatMessages.isEmpty()) {
        return QString();
    }

    QStringList lines;
    lines << "Recent chat history (for continuity):";
    int appendedTurns = 0;
    for (int i = chatMessages.size() - 1; i >= 0 && appendedTurns < maxTurns; --i) {
        const QVariantMap msg = chatMessages.at(i).toMap();
        const QString role = msg.value("role").toString().trimmed();
        QString content = msg.value("content").toString().trimmed();
        if (role.isEmpty() || content.isEmpty()) {
            continue;
        }
        if (content == "AI is thinking...") {
            continue;
        }
        content = content.left(320);
        lines << QString("%1: %2").arg(chatRoleLabel(role), content.replace('\n', ' '));
        ++appendedTurns;
    }
    std::reverse(lines.begin() + 1, lines.end());
    return lines.join('\n');
}

QString stripContinuationMarker(const QString& text)
{
    QString normalized = text;
    normalized.replace("[CONTINUE]", "");
    return normalized.trimmed();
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
    html += "<div style='margin-top:10px;padding-top:10px;border-top:1px solid #E2E8F0;'>";
    html += "<div style='font-size:11px;font-weight:800;color:#2563EB;letter-spacing:0.8px;text-transform:uppercase;margin-bottom:6px;'>Confidence</div>";
    html += QString(
        "<div style='background:#F8FBFF;border:1px solid #BFDBFE;border-radius:12px;padding:10px 12px;color:#0F172A;'>"
        "<div style='font-weight:800;color:#1D4ED8;margin-bottom:4px;'>%1</div>"
        "<div style='color:#475569;line-height:1.45;'>%2</div></div>")
        .arg(metadata.value("confidence_label").toString().toHtmlEscaped(),
             metadata.value("confidence_note").toString().toHtmlEscaped());

    const QString status = metadata.value("status").toString();
    if (!status.isEmpty()) {
        html += QString("<div style='font-size:12px;color:#64748B;margin-top:8px;line-height:1.45;'>%1</div>")
            .arg(status.toHtmlEscaped());
    }

    const QVariantList sources = metadata.value("sources").toList();
    html += "<div style='font-size:11px;font-weight:800;color:#2563EB;letter-spacing:0.8px;text-transform:uppercase;margin:12px 0 6px 0;'>Sources</div>";
    if (sources.isEmpty()) {
        html += "<div style='color:#64748B;'>No bounded evidence source was attached.</div>";
    } else {
        html += "<div style='display:block;'>";
        const int maxSources = qMin(6, sources.size());
        for (int i = 0; i < maxSources; ++i) {
            const QVariantMap source = sources.at(i).toMap();
            html += QString(
                "<div style='border:1px solid #E2E8F0;border-radius:10px;padding:8px 10px;margin:6px 0;background:#FFFFFF;'>"
                "<div style='font-weight:700;color:#0F172A;'>%1</div>"
                "<div style='font-size:11px;color:#64748B;line-height:1.4;'>%2 / %3 / %4 %5 / confidence %6</div>"
                "</div>")
                .arg(source.value("title").toString().toHtmlEscaped(),
                     source.value("source_type").toString().toHtmlEscaped(),
                     source.value("source_id").toString().toHtmlEscaped(),
                     source.value("count").toString().toHtmlEscaped(),
                     source.value("unit").toString().toHtmlEscaped(),
                     source.value("confidence").toString().toHtmlEscaped());
        }
        if (sources.size() > maxSources) {
            html += QString("<div style='font-size:11px;color:#64748B;margin-top:4px;'>"
                            "Showing %1 of %2 sources here -- the AI received the full list.</div>")
                .arg(maxSources)
                .arg(sources.size());
        }
        html += "</div>";
    }
    html += "</div>";
    return html;
}

// Inline markdown transforms on already-HTML-escaped text.
static QString exportInlineMd(const QString& s)
{
    QString r = s;
    r.replace(QRegularExpression(QStringLiteral("`([^`]+)`")),
              QStringLiteral("<code style='background:#F1F5F9;border-radius:3px;padding:1px 4px;font-family:Consolas,monospace;'>\\1</code>"));
    r.replace(QRegularExpression(QStringLiteral("\\*\\*(.+?)\\*\\*")),
              QStringLiteral("<b>\\1</b>"));
    r.replace(QRegularExpression(QStringLiteral("(?<!\\*)\\*(?!\\*)(.+?)(?<!\\*)\\*(?!\\*)")),
              QStringLiteral("<i>\\1</i>"));
    r.replace(QRegularExpression(QStringLiteral("~~(.+?)~~")),
              QStringLiteral("<s>\\1</s>"));
    return r;
}

// Convert markdown subset to HTML for chat export.
static QString exportMarkdownToHtml(const QString& markdown)
{
    QStringList lines = markdown.split('\n');
    QString html;
    bool inCodeBlock = false;

    for (const QString& rawLine : lines) {
        QString line = rawLine;
        if (line.trimmed().startsWith(QStringLiteral("```"))) {
            if (inCodeBlock) { html += QStringLiteral("</pre>"); inCodeBlock = false; }
            else { html += QStringLiteral("<pre style='background:#F1F5F9;border-radius:6px;padding:10px;font-family:Consolas,monospace;font-size:12px;'>"); inCodeBlock = true; }
            continue;
        }
        if (inCodeBlock) { html += line.toHtmlEscaped() + QStringLiteral("\n"); continue; }
        if (line.trimmed().isEmpty()) { html += QStringLiteral("<br>"); continue; }
        if (line.trimmed() == QStringLiteral("---")) { html += QStringLiteral("<hr style='border:none;border-top:1px solid #E2E8F0;margin:8px 0;'>"); continue; }

        QString escaped = line.toHtmlEscaped();
        if (line.trimmed().startsWith(QStringLiteral("- ")) || line.trimmed().startsWith(QStringLiteral("* "))) {
            html += QStringLiteral("&bull; ") + exportInlineMd(escaped.trimmed().mid(2)) + QStringLiteral("<br>");
        } else if (line.trimmed().startsWith(QStringLiteral("### "))) {
            html += QStringLiteral("<b>") + exportInlineMd(escaped.trimmed().mid(4)) + QStringLiteral("</b><br>");
        } else if (line.trimmed().startsWith(QStringLiteral("## "))) {
            html += QStringLiteral("<b style='font-size:14px;'>") + exportInlineMd(escaped.trimmed().mid(3)) + QStringLiteral("</b><br>");
        } else if (line.trimmed().startsWith(QStringLiteral("# "))) {
            html += QStringLiteral("<b style='font-size:15px;'>") + exportInlineMd(escaped.trimmed().mid(2)) + QStringLiteral("</b><br>");
        } else {
            html += exportInlineMd(escaped) + QStringLiteral("<br>");
        }
    }
    if (inCodeBlock) html += QStringLiteral("</pre>");
    return html;
}

QString chatBubbleHtml(const QVariantMap& message)
{
    const QString role = message.value("role").toString();
    const QString rawContent = message.value("content").toString();
    const QString content = (role == "assistant")
        ? exportMarkdownToHtml(rawContent)
        : rawContent.toHtmlEscaped().replace("\n", "<br>");
    const QString metadataHtml = diagnosisCardHtml(message.value("metadata").toMap());
    const QString timestamp = message.value("timestamp").toString().toHtmlEscaped();
    const QString align = role == "user" ? "right" : "left";
    const QString bubbleBg = role == "user" ? "#EFF6FF" : (role == "assistant" ? "#F8FAFC" : "#FFF7ED");
    const QString border = role == "user" ? "#BFDBFE" : (role == "assistant" ? "#E2E8F0" : "#FED7AA");
    const QString labelColor = role == "user" ? "#1D4ED8" : (role == "assistant" ? "#334155" : "#9A3412");
    const QString width = role == "system" ? "92%" : "78%";
    const QString borderRadius = role == "user" ? "18px 18px 4px 18px" : "18px 18px 18px 4px";
    const QString roleBadge = role == "user" ? "You" : (role == "assistant" ? "AI" : "System");

    return QString(
        "<div style='margin:10px 0;text-align:%1;'>"
        "<div style='display:inline-block;max-width:%2;text-align:left;'>"
        "<div style='font-size:11px;color:%3;font-weight:800;letter-spacing:0.5px;text-transform:uppercase;margin:0 8px 5px 8px;'>%4 <span style='color:#94A3B8;font-weight:600;text-transform:none;letter-spacing:0;'>%5</span></div>"
        "<div style='background:%6;border:1px solid %7;border-radius:%8;padding:12px 14px;line-height:1.55;color:#0F172A;'>%9%10</div>"
        "</div>"
        "</div>")
        .arg(align)
        .arg(width)
        .arg(labelColor)
        .arg(roleBadge.toHtmlEscaped())
        .arg(timestamp)
        .arg(bubbleBg)
        .arg(border)
        .arg(borderRadius)
        .arg(content)
        .arg(metadataHtml);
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
    m_sessionStore.clear();
    m_dirtyTabs.clear();
    m_protocolPieCacheKey.clear();
    m_protocolPieCacheValue.clear();
    if (m_diagnosticTimelineWidget) {
        m_diagnosticTimelineWidget->clear();
    }
    m_useBackendTruth = false;
    m_lastBackendDataTime = 0;
    m_lastRealPacketTimestamp = 0.0;
    if (m_packetDetailPresenter) {
        m_packetDetailPresenter->clear();
    }
    resetProbeCaptureState();
    m_lastSdpInfo = SDPInfo();
    m_currentAudioStreamInfo = AudioStreamInfo();
    m_localGopIndex = 0;
    m_naluPendingQueue.clear();
    m_historicalDeductionKeys.clear();
    m_historicalDeductionDetails.clear();
    if (m_audioAnalysisWidget) {
        m_audioAnalysisWidget->clear();
    }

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
    if (m_uiRefreshTimer) {
        m_uiRefreshTimer->stop();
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
        const QString iface = selectedIface.compare("AUTO", Qt::CaseInsensitive) == 0 ? QString() : selectedIface.trimmed();
        if (iface.isEmpty() && m_probeLogView) {
            m_probeLogView->append("[INFO] Probe capture interface: AUTO. Backend resolver will choose the NIC.");
        }
        ensureProbeCaptureArmed("play-entry", true);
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
        m_probeClient->sendResetCapture();
    }
    resetProbeCaptureState();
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

void RTSPAnalysisPage::loadAiConversations()
{
    QSettings settings("NCCS", "RTSPAnalyzer");
    const QByteArray raw = settings.value("ai/conversations_json").toByteArray();
    m_aiState.conversations.clear();
    m_aiState.activeConversationId.clear();

    if (!raw.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(raw);
        if (doc.isArray()) {
            for (const QJsonValue& val : doc.array()) {
                const QJsonObject obj = val.toObject();
                if (obj.contains("id") && obj.contains("messages")) {
                    m_aiState.conversations.append(obj.toVariantMap());
                }
            }
        }
    }

    // Migration: if old single-history exists but no conversations, create one
    if (m_aiState.conversations.isEmpty() && !m_aiState.chatMessages.isEmpty()) {
        QVariantMap conv;
        conv["id"] = QString("conv_%1").arg(QDateTime::currentMSecsSinceEpoch());
        conv["title"] = QStringLiteral("Migrated Conversation");
        conv["createdAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        conv["updatedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        conv["messages"] = m_aiState.chatMessages;
        m_aiState.conversations.append(conv);
        saveAiConversations();
    }

    // Ensure at least one conversation exists
    if (m_aiState.conversations.isEmpty()) {
        QVariantMap conv;
        conv["id"] = QString("conv_%1").arg(QDateTime::currentMSecsSinceEpoch());
        conv["title"] = QStringLiteral("New Conversation");
        conv["createdAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        conv["updatedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        conv["messages"] = QVariantList();
        m_aiState.conversations.append(conv);
        saveAiConversations();
    }

    // Activate the most recent conversation
    m_aiState.activeConversationId = m_aiState.conversations.last()
        .toMap().value("id").toString();
    const QVariantList msgs = m_aiState.conversations.last()
        .toMap().value("messages").toList();
    m_aiState.chatMessages = msgs;
}

void RTSPAnalysisPage::saveAiConversations() const
{
    QJsonArray arr;
    for (const QVariant& v : m_aiState.conversations) {
        const QVariantMap conv = v.toMap();
        QJsonObject obj;
        obj["id"] = conv.value("id").toString();
        obj["title"] = conv.value("title").toString();
        obj["createdAt"] = conv.value("createdAt").toString();
        obj["updatedAt"] = conv.value("updatedAt").toString();

        QJsonArray msgs;
        for (const QVariant& mv : conv.value("messages").toList()) {
            const QVariantMap message = mv.toMap();
            QJsonObject mObj;
            mObj["role"] = message.value("role").toString();
            mObj["content"] = message.value("content").toString();
            mObj["timestamp"] = message.value("timestamp").toString();
            const QVariantMap metadata = message.value("metadata").toMap();
            if (!metadata.isEmpty()) {
                mObj["metadata"] = QJsonObject::fromVariantMap(metadata);
            }
            msgs.append(mObj);
        }
        obj["messages"] = msgs;
        arr.append(obj);
    }

    QSettings settings("NCCS", "RTSPAnalyzer");
    settings.setValue("ai/conversations_json",
                      QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

void RTSPAnalysisPage::saveCurrentConversation()
{
    if (m_aiState.activeConversationId.isEmpty()) {
        return;
    }
    for (int i = 0; i < m_aiState.conversations.size(); ++i) {
        QVariantMap conv = m_aiState.conversations[i].toMap();
        if (conv.value("id").toString() == m_aiState.activeConversationId) {
            conv["messages"] = m_aiState.chatMessages;
            conv["updatedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);

            // Auto-title from first user message if still "New Conversation"
            if (conv.value("title").toString() == QStringLiteral("New Conversation")) {
                for (const QVariant& mv : m_aiState.chatMessages) {
                    const QVariantMap msg = mv.toMap();
                    if (msg.value("role").toString() == "user") {
                        QString text = msg.value("content").toString().simplified();
                        if (text.size() > 50) text = text.left(50) + QStringLiteral("...");
                        conv["title"] = text;
                        break;
                    }
                }
            }
            m_aiState.conversations[i] = conv;
            break;
        }
    }
    saveAiConversations();
}

void RTSPAnalysisPage::refreshAiConversationSidebar()
{
    if (!m_aiConversationList) return;

    m_aiConversationList->blockSignals(true);
    m_aiConversationList->clear();

    // Show conversations in reverse order (newest first)
    for (int i = m_aiState.conversations.size() - 1; i >= 0; --i) {
        const QVariantMap conv = m_aiState.conversations.at(i).toMap();
        const QString title = conv.value("title").toString();
        const QString updated = conv.value("updatedAt").toString();
        QDateTime dt = QDateTime::fromString(updated, Qt::ISODate);
        QString timeStr;
        if (dt.isValid()) {
            timeStr = dt.toLocalTime().toString("MM-dd hh:mm");
        }

        auto* item = new QListWidgetItem();
        item->setData(Qt::UserRole, conv.value("id").toString());
        item->setText(title);
        item->setToolTip(QString("%1\n%2").arg(title, timeStr));
        m_aiConversationList->addItem(item);

        if (conv.value("id").toString() == m_aiState.activeConversationId) {
            m_aiConversationList->setCurrentItem(item);
        }
    }
    m_aiConversationList->blockSignals(false);
}

namespace {

// Populate the evidence + tool-call side panels from current chat state.
// Pulled out so appendAiChatMessage can refresh them without forcing a full
// chat-rail rebuild (which would reset scroll position).
void populateAiSidePanels(const QVariantList& chatMessages,
                          const QVariantList& contextEvents,
                          QListWidget* evidenceList,
                          QListWidget* toolCallList)
{
    if (evidenceList) {
        evidenceList->clear();
        for (int i = chatMessages.size() - 1; i >= 0; --i) {
            const QVariantMap msg = chatMessages.at(i).toMap();
            if (msg.value("role").toString() != "assistant") continue;
            const QVariantMap meta = msg.value("metadata").toMap();
            if (meta.value("card_type").toString() != "diagnosis_result") continue;
            const QVariantList sources = meta.value("sources").toList();
            const int cap = qMin(8, sources.size());
            for (int s = 0; s < cap; ++s) {
                const QVariantMap src = sources.at(s).toMap();
                const QString title = src.value("title").toString();
                const QString sub = QString("%1 · %2 %3 · %4")
                    .arg(src.value("source_type").toString())
                    .arg(src.value("count").toString())
                    .arg(src.value("unit").toString())
                    .arg(src.value("confidence").toString());
                auto* item = new QListWidgetItem(title + "\n" + sub, evidenceList);
                item->setData(Qt::UserRole, src);
            }
            break;
        }
    }
    if (toolCallList) {
        toolCallList->clear();
        // Most recent first; cap at 12 cards to keep the side panel manageable.
        const int viewW = toolCallList->viewport()
            ? toolCallList->viewport()->width()
            : toolCallList->width();
        const int rowW = qMax(160, viewW);
        int shown = 0;
        for (int i = contextEvents.size() - 1; i >= 0 && shown < 12; --i) {
            const QVariantMap ev = contextEvents.at(i).toMap();
            if (ev.value("event_type").toString() != "ai_tool_call_executed") continue;
            const QVariantMap evidence = ev.value("evidence").toMap();

            auto* item = new QListWidgetItem(toolCallList);
            item->setData(Qt::UserRole, ev);
            const int h = nccs::AiToolCardWidget::heightForWidth(evidence, rowW);
            item->setSizeHint(QSize(rowW, qMax(72, h)));
            auto* card = new nccs::AiToolCardWidget(evidence, toolCallList);
            toolCallList->setItemWidget(item, card);
            ++shown;
        }
    }
}

} // namespace

void RTSPAnalysisPage::appendAiChatMessage(const QString& role,
                                           const QString& content,
                                           bool persist,
                                           const QVariantMap& metadata)
{
    if (content.trimmed().isEmpty()) {
        return;
    }
    const QVariantMap msg = chatMessage(role, content, metadata);
    m_aiState.chatMessages.push_back(msg);

    // Fast path: append-only model update preserves user's scroll position.
    if (m_aiChatModel) {
        bool wasAtBottom = true;
        if (m_aiChatListView) {
            if (auto* bar = m_aiChatListView->verticalScrollBar()) {
                wasAtBottom = bar->value() >= bar->maximum() - 8;
            }
        }
        m_aiChatModel->appendMessage(msg);
        if (wasAtBottom && m_aiChatListView) {
            const int last = m_aiChatModel->rowCount() - 1;
            if (last >= 0) {
                m_aiChatListView->scrollTo(m_aiChatModel->index(last),
                                           QAbstractItemView::PositionAtBottom);
            }
        }
        populateAiSidePanels(m_aiState.chatMessages, m_aiState.contextEvents,
                             m_aiEvidenceList, m_aiToolCallList);
    } else {
        renderAiChatHistory();
    }

    if (persist) {
        saveAiChatHistory();
        saveCurrentConversation();
        refreshAiConversationSidebar();
    }
}

void RTSPAnalysisPage::renderAiChatHistory()
{
    populateAiSidePanels(m_aiState.chatMessages, m_aiState.contextEvents,
                         m_aiEvidenceList, m_aiToolCallList);

    if (m_aiChatModel) {
        m_aiChatModel->setMessages(m_aiState.chatMessages);
        if (m_aiChatDelegate) {
            m_aiChatDelegate->invalidateCache();
        }
        if (m_aiChatListView) {
            const int last = m_aiChatModel->rowCount() - 1;
            if (last >= 0) {
                m_aiChatListView->scrollTo(m_aiChatModel->index(last),
                                           QAbstractItemView::PositionAtBottom);
            }
        }
        return;
    }

    if (!m_aiResultView) {
        return;
    }

    const bool isDark = ThemeManager::instance().mode() == ThemeManager::Mode::Dark;
    const QString bgColor = isDark ? "#252526" : "#FFFFFF";
    const QString textColor = isDark ? "#cccccc" : "#0F172A";
    const QString mutedColor = isDark ? "#858585" : "#6B7280";

    QString html;
    html += QString("<html><body style='font-family:Segoe UI,Arial,sans-serif;background:%1;color:%2;margin:0;'>")
        .arg(bgColor, textColor);
    if (m_aiState.chatMessages.isEmpty()) {
        html += QString("<div style='color:%1;padding:18px;'>No chat history yet.</div>").arg(mutedColor);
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
        if (m_aiMaxTokensInput) m_aiMaxTokensInput->setText("16384");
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
    if (m_aiMaxTokensInput) {
        const int mt = cfg.value("max_tokens").toInt();
        m_aiMaxTokensInput->setText(QString::number(mt > 0 ? mt : 16384));
    }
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
    cfg["max_tokens"] = m_aiMaxTokensInput ? qMax(1024, m_aiMaxTokensInput->text().toInt()) : 16384;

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

void RTSPAnalysisPage::onAiTestToolCall()
{
    // Create a fake tool call event for testing the Tools side panel
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    QVariantMap toolEvent;
    toolEvent["time"] = QDateTime::fromMSecsSinceEpoch(nowMs).toString(Qt::ISODate);
    toolEvent["elapsed_ms"] = m_sessionStartTimeMs > 0 ? nowMs - m_sessionStartTimeMs : 0;
    toolEvent["event_type"] = QStringLiteral("ai_tool_call_executed");
    toolEvent["source"] = QStringLiteral("ai");
    toolEvent["summary"] = QStringLiteral("Tool get_stats ok");
    toolEvent["severity"] = QStringLiteral("info");

    QVariantMap evidenceMap;
    evidenceMap["tool_name"] = QStringLiteral("get_stats");
    evidenceMap["arguments"] = QVariantMap{
        {"stream_id", "rtsp-main-probe"},
        {"interval_s", 5}
    };
    evidenceMap["status"] = QStringLiteral("ok");
    evidenceMap["latency_ms"] = 42;
    evidenceMap["result_preview"] = QStringLiteral(
        R"({"packets":15234,"errors":2,"loss_rate":0.013,"jitter_ms":8.5})"
    );
    toolEvent["evidence"] = evidenceMap;
    m_aiState.contextEvents.append(toolEvent);
    while (m_aiState.contextEvents.size() > 200) {
        m_aiState.contextEvents.removeFirst();
    }

    // Refresh tools side panel to show the new tool card immediately.
    populateAiSidePanels(m_aiState.chatMessages, m_aiState.contextEvents,
                         m_aiEvidenceList, m_aiToolCallList);

    appendAiChatMessage("assistant",
                        "**Tool call test**: Retrieved stream statistics via `get_stats` tool. Check the Tools panel on the right ->",
                        false);
    appendAiContextEvent("ai_test_tool_call", "ai",
                        "Test tool call injected for UI verification",
                        "info");
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("Test tool call completed");
    }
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
    const int maxTokens = m_aiMaxTokensInput ? qMax(1024, m_aiMaxTokensInput->text().toInt()) : 16384;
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

    const QJsonDocument contextDoc(cachedAiContextSnapshot(false));
    if (m_aiContextPreview) {
        m_aiContextPreview->setPlainText(cachedAiContextPreviewText());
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
    auto forceFinalRoundUsed = std::make_shared<bool>(false);
    auto continuationCounter = std::make_shared<int>(0);
    auto accumulatedAnswerParts = std::make_shared<QStringList>();

    auto runRound = std::make_shared<std::function<void(QStringList, QString)>>();
    *runRound = [=](QStringList cumulativeToolNotes, QString continuationInstruction) mutable {
        QString roundQuestion = analysisQuestion;
        if (!continuationInstruction.trimmed().isEmpty()) {
            roundQuestion += "\n\nContinuation directive:\n";
            roundQuestion += continuationInstruction.trimmed();
        }
        const QString userContent = buildAiAnalysisUserContent(roundQuestion, contextDoc, toolCatalog, cumulativeToolNotes);
        const QJsonObject body = buildAiAnalysisMessageBody(model, temperature, systemPrompt, userContent, maxTokens);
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
            QStringList nextToolNotes = cumulativeToolNotes;
            QString nextContinuationInstruction;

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
                const bool payloadHasToolCalls = !payloadToolCalls.isEmpty();
                if ((!parsedOk || toolCalls.isEmpty()) && payloadRequestsTools && payloadHasToolCalls) {
                    toolCalls = payloadToolCalls;
                    finalFlag = payloadFinalFlag;
                    toolReason = payloadReason;
                    parsedOk = true;
                    if (!finalFlag) {
                        resultText.clear();
                    }
                }
                const bool wantsTools = parsedOk && !toolCalls.isEmpty() && !finalFlag;

                if (wantsTools && *roundCounter < 2) {
                    ++(*roundCounter);
                    QStringList currentToolNotes = cumulativeToolNotes;
                    for (const QJsonValue& callValue : toolCalls) {
                        const QJsonObject callObj = callValue.toObject();
                        const QString toolName = callObj.value("tool_name").toString().trimmed();
                        const QJsonObject args = callObj.value("arguments").toObject();
                        QElapsedTimer toolTimer;
                        toolTimer.start();
                        QString toolError;
                        const QJsonObject toolResult = executeLocalAiToolCall(toolName, args, false, &toolError);
                        const qint64 toolElapsedMs = toolTimer.elapsed();
                        const QJsonObject note = AiAnalysisOrchestrator::normalizeToolEnvelope(
                            toolName,
                            args,
                            toolResult,
                            toolError,
                            boundedString(args, "reason"),
                            false);
                        currentToolNotes.append(QString::fromUtf8(QJsonDocument(note).toJson(QJsonDocument::Compact)));

                        // Emit a structured per-tool event so the Tools side panel
                        // can render one card per call. Bypass appendAiContextEvent's
                        // 10s dedup since multiple tools may fire within a second.
                        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
                        QVariantMap toolEvent;
                        toolEvent["time"] = QDateTime::fromMSecsSinceEpoch(nowMs).toString(Qt::ISODate);
                        toolEvent["elapsed_ms"] = m_sessionStartTimeMs > 0 ? nowMs - m_sessionStartTimeMs : 0;
                        toolEvent["event_type"] = QStringLiteral("ai_tool_call_executed");
                        toolEvent["source"] = QStringLiteral("ai");
                        toolEvent["summary"] = QString("Tool %1 %2").arg(
                            toolName.isEmpty() ? QStringLiteral("(unnamed)") : toolName,
                            toolError.isEmpty() ? QStringLiteral("ok") : QStringLiteral("error"));
                        toolEvent["severity"] = toolError.isEmpty()
                            ? QStringLiteral("info") : QStringLiteral("warning");
                        QVariantMap evidenceMap;
                        evidenceMap["tool_name"] = toolName;
                        evidenceMap["arguments"] = args.toVariantMap();
                        evidenceMap["status"] = toolError.isEmpty()
                            ? QStringLiteral("ok") : QStringLiteral("error");
                        evidenceMap["latency_ms"] = toolElapsedMs;
                        if (!toolError.isEmpty()) {
                            evidenceMap["result_preview"] = toolError;
                        } else {
                            const QString preview = QString::fromUtf8(
                                QJsonDocument(toolResult).toJson(QJsonDocument::Compact));
                            evidenceMap["result_preview"] = preview;
                        }
                        toolEvent["evidence"] = evidenceMap;
                        m_aiState.contextEvents.append(toolEvent);
                        while (m_aiState.contextEvents.size() > 200) {
                            m_aiState.contextEvents.removeFirst();
                        }
                        markAiContextDirty();
                        // Refresh tools side panel to show the new tool card immediately.
                        populateAiSidePanels(m_aiState.chatMessages, m_aiState.contextEvents,
                                             m_aiEvidenceList, m_aiToolCallList);
                    }
                    nextToolNotes = currentToolNotes;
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
                        const QString cleanedText = stripContinuationMarker(resultText);
                        const bool truncated = AiAnalysisOrchestrator::responseLikelyTruncated(payload, resultText);
                        if (truncated && *continuationCounter < 3) {
                            ++(*continuationCounter);
                            accumulatedAnswerParts->append(cleanedText);
                            nextContinuationInstruction =
                                "Continue exactly from where you stopped. Do not repeat earlier sections. "
                                "Output only the remaining content, keep the same language, and omit any preface.";
                            shouldContinue = true;
                            nextToolNotes = cumulativeToolNotes;
                            appendAiContextEvent("ai_response_continues", "ai",
                                                 QString("AI continuation requested (%1)").arg(*continuationCounter),
                                                 "info");
                            if (m_aiStatusLabel) {
                                m_aiStatusLabel->setText(QString("AI response continuing (%1)").arg(*continuationCounter));
                            }
                        } else {
                            if (!cleanedText.isEmpty()) {
                                accumulatedAnswerParts->append(cleanedText);
                            }
                            appendAiChatMessage("assistant",
                                                accumulatedAnswerParts->join("\n\n"),
                                                true,
                                                diagnosisCardMetadata(contextDoc.object(), summary));
                            accumulatedAnswerParts->clear();
                        }
                    } else if (payloadRequestsTools && !toolCalls.isEmpty()) {
                        if (!(*forceFinalRoundUsed)) {
                            *forceFinalRoundUsed = true;
                            shouldContinue = true;
                            nextToolNotes = cumulativeToolNotes;
                            nextContinuationInstruction =
                                "Do not request any more tools. "
                                "Use the already provided local tool results and context to produce the final user-facing answer now. "
                                "Return plain natural language only, not JSON.";
                            appendAiContextEvent("ai_response_continues", "ai",
                                                 "AI returned tool-calls-only output; forcing final answer round",
                                                 "warning");
                            if (m_aiStatusLabel) {
                                m_aiStatusLabel->setText("AI finalizing answer...");
                            }
                        } else {
                            appendAiChatMessage("assistant",
                                                QString("Tool request received for %1 call(s), but no final answer was returned after forced finalization. Please retry with a simpler question.").arg(toolCalls.size()),
                                                true,
                                                diagnosisCardMetadata(contextDoc.object(), summary));
                        }
                    } else {
                        QString fallbackMessage =
                            "AI analysis completed but did not return a visible final answer text.";
                        if (!toolReason.trimmed().isEmpty()) {
                            fallbackMessage += QString("\nProvider reason: %1").arg(toolReason.trimmed());
                        }
                        const QString payloadPreview = QString::fromUtf8(payload).trimmed().left(1200);
                        if (!payloadPreview.isEmpty()) {
                            fallbackMessage += QString("\nResponse preview: %1").arg(payloadPreview);
                        }
                        appendAiChatMessage("assistant",
                                            fallbackMessage,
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
                (*runRound)(nextToolNotes, nextContinuationInstruction);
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

    (*runRound)(QStringList(), QString());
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
    QString scopedQuestion = question;
    const QString recentHistory = buildRecentChatHistoryForPrompt(m_aiState.chatMessages, 6);
    if (!recentHistory.isEmpty()) {
        scopedQuestion += "\n\n";
        scopedQuestion += recentHistory.left(2200);
        scopedQuestion += "\n\nUser language preference: reply in the same language as the latest user message.";
    }
    if (!contextDoc.isEmpty()) {
        return AiAnalysisOrchestrator::buildUserContent(scopedQuestion, contextDoc, toolCatalog, priorToolNotes);
    }
    const QJsonDocument cachedContext(cachedAiContextSnapshot(false));
    return AiAnalysisOrchestrator::buildUserContent(scopedQuestion, cachedContext, toolCatalog, priorToolNotes);
}

QJsonObject RTSPAnalysisPage::buildAiAnalysisMessageBody(const QString& model,
                                                         double temperature,
                                                         const QString& systemPrompt,
                                                         const QString& userContent,
                                                         int maxTokens) const
{
    return AiAnalysisOrchestrator::buildMessageBody(model, temperature, systemPrompt, userContent, maxTokens);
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

bool RTSPAnalysisPage::isKeepAliveRecord(const SignalingRecord& record)
{
    const QString method = record.method.trimmed().toUpper();
    return method == "GET_PARAMETER" || (method == "OPTIONS" && record.statusCode == 0 && record.rawBody.isEmpty());
}

AiEvidenceProvider::SessionSnapshot RTSPAnalysisPage::buildAiEvidenceSnapshot() const
{
    AiEvidenceProvider::SessionSnapshot snapshot;
    const QString targetUrl = m_activeSessionUrl;
    snapshot.targetUrl = targetUrl;
    snapshot.redactedTargetUrl = redactRtspUrl(targetUrl);
    snapshot.activeUrl = m_activeSessionUrl;
    snapshot.redactedActiveUrl = redactRtspUrl(m_activeSessionUrl);
    snapshot.statusText = m_isAnalyzing ? QString("Analyzing") : QString("Idle");
    snapshot.liveFingerprintSummary = m_lastLiveFingerprintSummary;
    snapshot.signalingShadowLog = m_signalingShadowLog;
    snapshot.lastTabName = m_aiState.contextLastTabName;
    snapshot.isAnalyzing = m_isAnalyzing;
    snapshot.sessionStartTimeMs = m_sessionStartTimeMs;
    snapshot.lastContextPreviewRefreshMs = m_aiState.lastContextPreviewRefreshMs;
    snapshot.contextDirty = m_aiState.contextDirty;
    snapshot.activeProviderIndex = m_aiState.activeProviderIndex;
    snapshot.chatMessageCount = m_aiState.chatMessages.size();
    snapshot.analyzer = m_analyzer;
    snapshot.complianceScorer = m_complianceScorer.get();
    snapshot.transportScorer = m_transportScorer.get();
    snapshot.codecScorer = m_codecScorer.get();
    snapshot.packetManager = m_packetManager;
    snapshot.qosSamples = m_sessionStore.qosSamples();
    snapshot.gopHistory = m_sessionStore.naluHistory();
    snapshot.lastSdpInfo = m_lastSdpInfo;
    snapshot.protocolDistribution = m_sessionStore.protocolDistribution(2000);
    snapshot.anomalySnapshots = m_sessionStore.anomalySnapshots();
    snapshot.diagnosticEvents = m_sessionStore.diagnosticEvents();
    snapshot.contextEvents = m_aiState.contextEvents;
    snapshot.audioStreamInfo = m_currentAudioStreamInfo;
    if (m_analyzer && m_analyzer->getAudioVideoSyncAnalyzer()) {
        auto* syncAnalyzer = m_analyzer->getAudioVideoSyncAnalyzer();
        snapshot.audioVideoSyncMetrics = syncAnalyzer->getCurrentMetrics();
        snapshot.audioVideoSyncHistory = syncAnalyzer->getHistoricalSamples();
    }
    return snapshot;
}

void RTSPAnalysisPage::invalidateAiContextCache()
{
    m_cachedAiContextValid = false;
    m_cachedAiContextPreviewText.clear();
    m_cachedAiContextGeneratedAtMs = 0;
}

QJsonObject RTSPAnalysisPage::cachedAiContextSnapshot(bool includeSensitive) const
{
    if (!includeSensitive && m_cachedAiContextValid) {
        return m_cachedAiContextSnapshot;
    }
    AiEvidenceProvider provider(buildAiEvidenceSnapshot());
    QJsonObject context = provider.buildContextSnapshot(includeSensitive);
    if (!includeSensitive) {
        m_cachedAiContextSnapshot = context;
        m_cachedAiContextValid = true;
        m_cachedAiContextGeneratedAtMs = QDateTime::currentMSecsSinceEpoch();
    }
    return context;
}

QString RTSPAnalysisPage::cachedAiContextPreviewText() const
{
    if (!m_cachedAiContextPreviewText.isEmpty() && m_cachedAiContextValid) {
        return m_cachedAiContextPreviewText;
    }
    const QJsonObject context = cachedAiContextSnapshot(false);
    m_cachedAiContextPreviewText = buildAiContextPreviewText(context);
    return m_cachedAiContextPreviewText;
}

void RTSPAnalysisPage::ensureLocalAiChatServerStarted()
{
    if (!m_localAiChatServer) {
        m_localAiChatServer = new LocalAiChatServer(this, this);
    }
    if (!m_localAiChatServer->isRunning() && !m_localAiChatServer->start(18080)) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("Failed to start local AI chat server");
        }
        return;
    }
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText(QString("Local AI chat server listening on %1").arg(m_localAiChatServer->baseUrl().toString()));
    }
}

QUrl RTSPAnalysisPage::localAiChatServerUrl() const
{
    if (m_localAiChatServer && m_localAiChatServer->isRunning()) {
        return m_localAiChatServer->baseUrl();
    }
    QUrl url;
    url.setScheme("http");
    url.setHost("127.0.0.1");
    url.setPort(18080);
    return url;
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
    AiEvidenceProvider provider(buildAiEvidenceSnapshot());
    return provider.executeToolCall(toolName, arguments, includeSensitive, error);
}
QJsonObject RTSPAnalysisPage::buildAiContextSnapshot(bool includeSensitive) const
{
    return cachedAiContextSnapshot(includeSensitive);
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
    invalidateAiContextCache();
    if (m_uiRefreshTimer && !m_uiRefreshTimer->isActive()) {
        m_uiRefreshTimer->start(100);
    }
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

void RTSPAnalysisPage::recordDiagnosticEvent(const QString& category,
                                             const QString& severity,
                                             const QString& title,
                                             const QString& summary,
                                             const QString& source,
                                             const QString& evidence,
                                             const QString& protocol,
                                             qint64 frameNumber,
                                             qint64 videoFrameNo,
                                             qint64 gopIndex,
                                             const QMap<QString, QString>& rawFields)
{
    DiagnosticEvent event;
    event.timestampMs = QDateTime::currentMSecsSinceEpoch();
    event.type = category.trimmed().isEmpty() ? title : category.trimmed();
    const QString normalizedCategory = event.type.trimmed().toUpper();
    if (normalizedCategory == "RTSP" || normalizedCategory == "SDP" || normalizedCategory == "RTP"
        || normalizedCategory == "GOP" || normalizedCategory == "NALU" || normalizedCategory == "PROBE"
        || normalizedCategory == "DECODER" || normalizedCategory == "AI") {
        event.category = normalizedCategory;
    } else {
        event.category = "Other";
    }
    event.source = source;
    event.title = title.trimmed().isEmpty() ? event.type : title.trimmed();
    event.summary = summary.left(500);
    event.severity = severity.trimmed().isEmpty() ? QString("info") : severity.trimmed().toLower();
    event.evidence = evidence.left(1000);
    event.protocol = protocol;
    event.frameNumber = frameNumber;
    event.videoFrameNo = videoFrameNo;
    event.gopIndex = gopIndex;
    event.rawFields = rawFields;
    m_sessionStore.addDiagnosticEvent(event);
    markTabRefreshDirty(m_diagnosticTimelineWidget);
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
    const QString previewText = cachedAiContextPreviewText();
    if (m_aiContextPreview->toPlainText() != previewText) {
        m_aiContextPreview->setPlainText(previewText);
    }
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
    const QJsonDocument doc(cachedAiContextSnapshot(false));
    if (m_aiContextPreview) {
        const QString previewText = cachedAiContextPreviewText();
        if (m_aiContextPreview->toPlainText() != previewText) {
            m_aiContextPreview->setPlainText(previewText);
        }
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
        out << "<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width, initial-scale=1'>"
               "<style>body{font-family:Segoe UI,Arial,sans-serif;line-height:1.6;background:#f8fafc;color:#0f172a;padding:18px;}"
               ".bubble{max-width:960px;margin:10px auto;padding:0 4px;}</style></head><body>\n";
        for (const QVariant& value : m_aiState.chatMessages) {
            out << "<div class='bubble'>" << chatBubbleHtml(value.toMap()) << "</div>\n";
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
    saveCurrentConversation();
    renderAiChatHistory();
    refreshAiConversationSidebar();
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("Chat history cleared");
    }
}

void RTSPAnalysisPage::onAiNewChat()
{
    onAiNewConversation();
}

void RTSPAnalysisPage::onAiToggleImmersiveChat()
{
    applyAiChatImmersiveMode(!m_aiState.chatImmersive);
}

void RTSPAnalysisPage::onAiOpenWebChat()
{
    ensureLocalAiChatServerStarted();
    const QUrl url = localAiChatServerUrl();
    if (!url.isValid() || url.host().isEmpty()) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("Local AI chat server is unavailable");
        }
        return;
    }
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText(QString("Opening web chat at %1").arg(url.toString()));
    }
    QDesktopServices::openUrl(url);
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

void RTSPAnalysisPage::onAiNewConversation()
{
    // Save current conversation first
    saveCurrentConversation();

    // Create a new conversation
    const QString newId = QString("conv_%1").arg(QDateTime::currentMSecsSinceEpoch());
    QVariantMap conv;
    conv["id"] = newId;
    conv["title"] = QStringLiteral("New Conversation");
    conv["createdAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    conv["updatedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    conv["messages"] = QVariantList();
    m_aiState.conversations.append(conv);

    // Activate the new conversation
    m_aiState.activeConversationId = newId;
    m_aiState.chatMessages.clear();

    saveAiConversations();
    renderAiChatHistory();
    refreshAiConversationSidebar();

    if (m_aiQuestionInput) {
        m_aiQuestionInput->clear();
        m_aiQuestionInput->setFocus();
    }
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("New conversation started");
    }
}

void RTSPAnalysisPage::onAiSelectConversation(int row)
{
    if (row < 0 || row >= m_aiConversationList->count()) return;

    const QString convId = m_aiConversationList->item(row)->data(Qt::UserRole).toString();
    if (convId == m_aiState.activeConversationId) return;

    // Save current conversation
    saveCurrentConversation();

    // Find and load the selected conversation
    for (const QVariant& v : m_aiState.conversations) {
        const QVariantMap conv = v.toMap();
        if (conv.value("id").toString() == convId) {
            m_aiState.activeConversationId = convId;
            m_aiState.chatMessages = conv.value("messages").toList();
            break;
        }
    }

    renderAiChatHistory();
    refreshAiConversationSidebar();
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("Conversation loaded");
    }
}

void RTSPAnalysisPage::onAiDeleteConversation()
{
    if (!m_aiConversationList || m_aiConversationList->currentRow() < 0) return;

    const int row = m_aiConversationList->currentRow();
    // Map sidebar row (reversed order) to conversations index
    const int convIdx = m_aiState.conversations.size() - 1 - row;
    if (convIdx < 0 || convIdx >= m_aiState.conversations.size()) return;

    const QString deletedId = m_aiState.conversations.at(convIdx).toMap().value("id").toString();
    m_aiState.conversations.removeAt(convIdx);
    saveAiConversations();

    // If we deleted the active conversation, switch to another or create new
    if (deletedId == m_aiState.activeConversationId) {
        if (!m_aiState.conversations.isEmpty()) {
            // Switch to the last (most recent) conversation
            const QVariantMap conv = m_aiState.conversations.last().toMap();
            m_aiState.activeConversationId = conv.value("id").toString();
            m_aiState.chatMessages = conv.value("messages").toList();
        } else {
            // Create a fresh conversation
            const QString newId = QString("conv_%1").arg(QDateTime::currentMSecsSinceEpoch());
            QVariantMap conv;
            conv["id"] = newId;
            conv["title"] = QStringLiteral("New Conversation");
            conv["createdAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
            conv["updatedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
            conv["messages"] = QVariantList();
            m_aiState.conversations.append(conv);
            m_aiState.activeConversationId = newId;
            m_aiState.chatMessages.clear();
            saveAiConversations();
        }
        renderAiChatHistory();
    }

    refreshAiConversationSidebar();
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("Conversation deleted");
    }
}

void RTSPAnalysisPage::onAiCreateConversation(const QString& title)
{
    onAiNewConversation();
    if (!title.trimmed().isEmpty()) {
        if (!m_aiState.conversations.isEmpty()) {
            QVariantMap conv = m_aiState.conversations.last().toMap();
            conv["title"] = title.trimmed();
            conv["updatedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
            m_aiState.conversations.last() = conv;
            saveAiConversations();
            refreshAiConversationSidebar();
        }
    }
}

void RTSPAnalysisPage::onAiRenameConversation(const QString& conversationId, const QString& title)
{
    const QString trimmed = title.trimmed();
    if (conversationId.isEmpty() || trimmed.isEmpty()) {
        return;
    }
    for (int i = 0; i < m_aiState.conversations.size(); ++i) {
        QVariantMap conv = m_aiState.conversations[i].toMap();
        if (conv.value("id").toString() == conversationId) {
            conv["title"] = trimmed;
            conv["updatedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
            m_aiState.conversations[i] = conv;
            saveAiConversations();
            refreshAiConversationSidebar();
            break;
        }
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
