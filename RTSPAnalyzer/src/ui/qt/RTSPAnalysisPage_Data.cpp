#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QCryptographicHash>
#include <QHeaderView>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStringList>
#include <QTextCursor>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>

#include "ModernMessageDialog.h"
#include "analysis/GopUpdater.h"
#include "analysis/QoSUpdater.h"
#include "analysis/SDPTranslationHelper.h"
#include "analysis/ScoresUpdater.h"
#include "application/controllers/RTSPPlayerController.h"

namespace nccs {

namespace {

QString safeMethodLabel(const SignalingRecord& record)
{
    const QString method = record.method.trimmed().toUpper();
    if (method.isEmpty()) {
        return record.statusCode > 0 ? QString::number(record.statusCode) : QString("UNKNOWN");
    }
    if (method == "GET_PARAMETER") {
        return "KEEPALIVE / GET_PARAMETER";
    }
    if (method == "OPTIONS" && record.statusCode == 0 && record.rawBody.isEmpty()) {
        return "KEEPALIVE / OPTIONS";
    }
    return method;
}

QString rtspStateLabel(const SignalingRecord& record)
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

QString shortHash(const QByteArray& data)
{
    if (data.isEmpty()) return QString();
    return QString(QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex().left(8)).toUpper();
}

QString summarizeSpsPayload(const QByteArray& payload)
{
    if (payload.isEmpty()) return "payload unavailable";
    const MediaStreamInfo deep = NALUParser::parseSPS(payload);
    if (deep.width > 0 && deep.height > 0) {
        QStringList parts;
        parts << QString("%1x%2").arg(deep.width).arg(deep.height);
        if (!deep.profile.isEmpty()) parts << QString("profile %1").arg(deep.profile);
        if (!deep.level.isEmpty()) parts << QString("level %1").arg(deep.level);
        return parts.join(" | ");
    }
    return QString("payload %1 bytes").arg(payload.size());
}

QString displayProtocolBucket(const PacketSummary& packet)
{
    const QString proto = packet.protocol.trimmed().toUpper();
    if (packet.isKeepAlive) {
        return "RTSP";
    }
    if (proto.contains("RTSP")) {
        return "RTSP";
    }
    if (proto.contains("SDP")) {
        return "SDP";
    }
    if (proto.contains("RTCP")) {
        return "RTCP";
    }
    if (proto.contains("RTP")) {
        if (packet.hasSeqGap || packet.healthStatus != PacketSummary::HEALTHY) {
            return "RTP";
        }
        return packet.isKeyframe ? "RTP" : "data";
    }
    if (packet.naluType == 7 || packet.naluType == 8 || packet.naluType == 9) {
        return "data";
    }
    return proto.isEmpty() ? QString("Other") : proto;
}

QString mediaStreamSignature(const SDPMediaDesc& media)
{
    QStringList parts;
    parts.reserve(12 + media.attributes.size() * 2);
    parts << media.mediaType
          << QString::number(media.port)
          << media.transport
          << QString::number(media.payloadType)
          << media.codec
          << QString::number(media.clockRate)
          << media.profileLevelId
          << media.controlUrl
          << media.spropParameterSets;

    for (auto it = media.attributes.constBegin(); it != media.attributes.constEnd(); ++it) {
        parts << it.key() << it.value();
    }

    return parts.join('|');
}

void dedupeMediaStreams(SDPInfo& info)
{
    if (info.mediaStreams.size() < 2) {
        return;
    }

    QVector<SDPMediaDesc> uniqueStreams;
    uniqueStreams.reserve(info.mediaStreams.size());
    QSet<QString> seen;
    for (const auto& media : info.mediaStreams) {
        const QString signature = mediaStreamSignature(media);
        if (seen.contains(signature)) {
            continue;
        }
        seen.insert(signature);
        uniqueStreams.append(media);
    }

    if (uniqueStreams.size() != info.mediaStreams.size()) {
        info.mediaStreams = uniqueStreams;
    }
}

AudioStreamInfo buildAudioStreamInfoFromSdp(const SDPInfo& sdpInfo)
{
    AudioStreamInfo info;
    const SDPMediaDesc* audioMedia = nullptr;
    for (const auto& media : sdpInfo.mediaStreams) {
        if (media.mediaType.compare("audio", Qt::CaseInsensitive) == 0) {
            audioMedia = &media;
            break;
        }
    }

    if (!audioMedia) {
        info.codec = "No audio stream";
        return info;
    }

    info.payloadType = audioMedia->payloadType;
    info.codec = audioMedia->codec.isEmpty() ? QStringLiteral("audio") : audioMedia->codec;
    info.sampleRate = audioMedia->clockRate > 0 ? audioMedia->clockRate : 48000;

    const QString codecUpper = info.codec.trimmed().toUpper();
    if (codecUpper.contains("OPUS") || codecUpper.contains("AAC")) {
        info.channels = 2;
    } else if (codecUpper.contains("L16")) {
        bool ok = false;
        const int parsedChannels = audioMedia->attributes.value("channels").toInt(&ok);
        info.channels = ok && parsedChannels > 0 ? parsedChannels : 2;
    } else {
        bool ok = false;
        const int parsedChannels = audioMedia->attributes.value("channels").toInt(&ok);
        info.channels = ok && parsedChannels > 0 ? parsedChannels : 1;
    }

    if (audioMedia->attributes.contains("bitrate-bps")) {
        bool ok = false;
        const int bitrateBps = audioMedia->attributes.value("bitrate-bps").toInt(&ok);
        if (ok && bitrateBps > 0) {
            info.bitrate = qMax(1, bitrateBps / 1000);
        }
    }

    if (info.bitrate <= 0) {
        if (codecUpper.contains("OPUS") || codecUpper.contains("AAC")) {
            info.bitrate = 128;
        } else if (codecUpper.contains("PCMU") || codecUpper.contains("PCMA") || codecUpper.contains("G722")) {
            info.bitrate = 64;
        } else if (codecUpper.contains("L16")) {
            info.bitrate = qMax(1, info.sampleRate * qMax(info.channels, 1) * 16 / 1000);
        }
    }

    return info;
}

bool isBenignShutdownError(const QString& error)
{
    const QString lowered = error.toLower();
    return lowered.contains("immediate exit requested")
        || lowered.contains("remote host closed the connection")
        || lowered.contains("operation canceled")
        || lowered.contains("operation cancelled")
        || lowered.contains("broken pipe")
        || lowered.contains("probe disconnected");
}

} // namespace

bool RTSPAnalysisPage::urlHasCredentials(const QString& url) const
{
    const QUrl parsed(url);
    return parsed.isValid() && !parsed.userName().isEmpty();
}

QString RTSPAnalysisPage::stripCredentialsFromUrl(const QString& url) const
{
    QUrl parsed(url);
    if (!parsed.isValid()) {
        return url.trimmed();
    }
    parsed.setUserName(QString());
    parsed.setPassword(QString());
    return parsed.toString();
}

QString RTSPAnalysisPage::buildUrlWithCredentials(const QString& url,
                                                  const QString& username,
                                                  const QString& password) const
{
    QUrl parsed(url);
    if (!parsed.isValid()) {
        return url.trimmed();
    }
    parsed.setUserName(username);
    parsed.setPassword(password);
    return parsed.toString();
}

bool RTSPAnalysisPage::isAuthenticationFailure(const QString& text) const
{
    const QString lowered = text.trimmed().toLower();
    return lowered.contains("401")
        || lowered.contains("unauthorized")
        || lowered.contains("authorization")
        || lowered.contains("authentication")
        || lowered.contains("access denied");
}

void RTSPAnalysisPage::promptForRtspCredentials(const QString& failedUrl, bool retryingAfterFailure)
{
    if (m_authDialogVisible || m_isShuttingDown) {
        return;
    }

    m_authDialogVisible = true;

    QDialog dialog(this);
    dialog.setWindowTitle(retryingAfterFailure ? "RTSP Authentication Failed" : "RTSP Authentication Required");

    auto* layout = new QVBoxLayout(&dialog);
    auto* hintLabel = new QLabel(retryingAfterFailure
        ? "Authentication failed. Please verify the username and password."
        : "This RTSP stream requires authentication. Please enter the username and password.");
    hintLabel->setWordWrap(true);
    layout->addWidget(hintLabel);

    auto* formLayout = new QFormLayout();
    auto* usernameEdit = new QLineEdit(&dialog);
    auto* passwordEdit = new QLineEdit(&dialog);
    passwordEdit->setEchoMode(QLineEdit::Password);
    const QUrl parsedFailedUrl(failedUrl);
    const QString prefilledUsername = !parsedFailedUrl.userName().isEmpty()
        ? parsedFailedUrl.userName()
        : m_lastAuthUsername;
    usernameEdit->setText(prefilledUsername);
    formLayout->addRow("Username", usernameEdit);
    formLayout->addRow("Password", passwordEdit);
    layout->addLayout(formLayout);

    auto* urlLabel = new QLabel(QString("Target: %1").arg(redactRtspUrl(stripCredentialsFromUrl(failedUrl))));
    urlLabel->setWordWrap(true);
    layout->addWidget(urlLabel);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    const int result = dialog.exec();
    m_authDialogVisible = false;

    if (result != QDialog::Accepted) {
        m_authRetryInProgress = false;
        if (m_statusLabel) {
            m_statusLabel->setText("Authentication cancelled");
        }
        return;
    }

    const QString username = usernameEdit->text().trimmed();
    const QString password = passwordEdit->text();
    if (username.isEmpty()) {
        ModernMessageDialog::showWarning(this, "Missing Username", "Please enter a username.");
        promptForRtspCredentials(failedUrl, retryingAfterFailure);
        return;
    }

    const QString authenticatedUrl = buildUrlWithCredentials(failedUrl, username, password);
    m_lastAuthUsername = username;
    m_lastAuthAttemptUrl = authenticatedUrl;
    m_pendingAuthUrl = authenticatedUrl;
    m_authRetryInProgress = true;

    if (m_urlInput) {
        m_urlInput->setText(stripCredentialsFromUrl(authenticatedUrl));
    }
    if (m_statusLabel) {
        m_statusLabel->setText("Authenticating...");
    }

    const QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : QString("AUTO");
    proceedWithPlay(authenticatedUrl, iface);
}

void RTSPAnalysisPage::handlePlaybackStatusText(const QString& status)
{
    const QString lowered = status.trimmed().toLower();
    if ((lowered.contains("playing") || lowered.contains("connected")) && m_authRetryInProgress) {
        m_authRetryInProgress = false;
        if (m_statusLabel) {
            m_statusLabel->setText("Authentication succeeded, stream is playing");
        }
        ModernMessageDialog::showInfo(this, "Authentication Succeeded", "RTSP authentication succeeded.");
    }
}

void RTSPAnalysisPage::handlePlaybackErrorText(const QString& error)
{
    if (!isAuthenticationFailure(error)) {
        return;
    }
    if (m_statusLabel) {
        m_statusLabel->setText(QString("Authentication failed: %1").arg(error));
    }
    if (m_isShuttingDown) {
        return;
    }
    const QString targetUrl = m_activeSessionUrl.isEmpty()
        ? (m_urlInput ? m_urlInput->text().trimmed() : QString())
        : m_activeSessionUrl;
    promptForRtspCredentials(targetUrl, m_authRetryInProgress);
}

void RTSPAnalysisPage::updateLiveFingerprint(const SDPInfo& sdpInfo)
{
    if (!m_liveFingerprintText) {
        return;
    }

    const NALUInfo* live = nullptr;
    const QVector<NALUInfo>& naluHistory = m_sessionStore.naluHistory();
    for (int i = naluHistory.size() - 1; i >= 0; --i) {
        const auto& n = naluHistory.at(i);
        if (n.type == NALUType::SPS || n.type == NALUType::VPS || n.type == NALUType::PPS) {
            live = &n;
            if (n.type == NALUType::SPS) {
                break;
            }
        }
    }

    QString liveFp;
    QString liveSummary = "waiting for in-stream SPS/PPS/VPS";
    QString state = "waiting";
    if (live) {
        liveFp = live->getFingerprint();
        liveSummary = summarizeSpsPayload(live->payload);
        if (m_lastLiveFingerprint.isEmpty()) state = "new";
        else if (m_lastLiveFingerprint == liveFp) state = "stable";
        else state = "changed";
    }

    QString matchedRef;
    QString refFp;
    QString refId;
    for (const auto& media : sdpInfo.mediaStreams) {
        QString b64;
        if (!media.spropParameterSets.isEmpty()) {
            b64 = media.spropParameterSets.split(',').value(0).trimmed();
        } else if (media.attributes.contains("sprop-sps")) {
            b64 = media.attributes.value("sprop-sps").trimmed();
        }
        if (b64.isEmpty()) continue;
        const QByteArray decoded = QByteArray::fromBase64(b64.toUtf8());
        if (decoded.isEmpty()) continue;
        refFp = shortHash(decoded);
        refId = media.controlUrl.isEmpty()
            ? QString("%1/pt%2").arg(media.mediaType, QString::number(media.payloadType))
            : media.controlUrl;
        if (!liveFp.isEmpty() && liveFp == refFp) {
            matchedRef = refId;
            break;
        }
    }

    m_lastLiveFingerprint = liveFp;
    m_lastLiveFingerprintSummary = QString("state=%1 live=%2 %3")
        .arg(state, liveFp.isEmpty() ? QString("n/a") : liveFp, liveSummary);
    if (!matchedRef.isEmpty()) {
        m_lastLiveFingerprintSummary += QString(" | matched_sdp=%1").arg(matchedRef);
    } else if (!refFp.isEmpty()) {
        m_lastLiveFingerprintSummary += QString(" | sdp_ref=%1").arg(refFp);
    }

    QStringList lines;
    lines << "Live SPS Fingerprint";
    lines << QString("Status: %1").arg(state);
    lines << QString("Live Fingerprint: %1").arg(liveFp.isEmpty() ? "waiting" : liveFp);
    lines << QString("Live Summary: %1").arg(liveSummary);
    lines << QString("SDP Match: %1").arg(matchedRef.isEmpty() ? "no exact match yet" : matchedRef);
    if (liveFp.isEmpty() && !refFp.isEmpty()) {
        lines << QString("SDP Reference: %1 (%2)").arg(refFp, refId);
    }
    m_liveFingerprintText->setPlainText(lines.join('\n'));
    markAiContextDirty();
}

void RTSPAnalysisPage::onSignalingRecordCaptured(const SignalingRecord& record)
{
    QString shadowEntry = QString("[%1] %2 %3 [%4]\n")
        .arg(record.timestampMs)
        .arg(record.direction)
        .arg(safeMethodLabel(record))
        .arg(rtspStateLabel(record));

    for (auto it = record.headers.begin(); it != record.headers.end(); ++it) {
        shadowEntry += QString("%1: %2\n").arg(it.key(), it.value());
    }
    if (!record.rawBody.isEmpty()) {
        shadowEntry += "\n" + QString::fromUtf8(record.rawBody) + "\n";
    }
    shadowEntry += "----------------------------------------\n";
    m_signalingShadowLog.append(shadowEntry);

    if (m_signalingTable) {
        addSignalingToTable(record);
    }
    if (m_sequenceDiagramWidget) {
        updateSequenceDiagram();
    }
    if (record.statusCode >= 400) {
        recordDiagnosticEvent("RTSP",
                              "error",
                              "RTSP signaling error",
                              QString("%1 %2 -> %3 %4")
                                  .arg(record.direction,
                                       safeMethodLabel(record),
                                       QString::number(record.statusCode),
                                       record.statusText),
                              "rtsp",
                              QString("latency=%1ms").arg(record.latencyMs));
    } else if (record.method.trimmed().compare("GET_PARAMETER", Qt::CaseInsensitive) == 0 && record.latencyMs > 2500) {
        recordDiagnosticEvent("RTSP",
                              "warning",
                              "RTSP keepalive latency high",
                              QString("%1 %2 latency=%3ms").arg(record.direction, safeMethodLabel(record)).arg(record.latencyMs),
                              "rtsp",
                              QString("headers=%1").arg(record.headers.size()));
    }
    markTabRefreshDirty(m_aiAnalysisWidget);
    if (record.method.trimmed().compare("GET_PARAMETER", Qt::CaseInsensitive) == 0) {
        appendAiContextEvent("keepalive_event", "signaling",
                             QString("keepalive %1 %2ms").arg(record.direction, QString::number(record.latencyMs)),
                             record.statusCode >= 400 ? "warning" : "info");
    } else if (record.statusCode >= 400) {
        appendAiContextEvent("signaling_error", "signaling",
                             QString("%1 %2 -> %3").arg(record.direction, safeMethodLabel(record), QString::number(record.statusCode)),
                             "error");
    }
}

void RTSPAnalysisPage::onSignalingRecordSelected(const SignalingRecord& record)
{
    if (!m_packetManager || !m_expertModel || !m_packetTableView || !m_analysisTabs) {
        return;
    }

    const size_t count = m_packetManager->count();
    const double targetTime = record.timestampMs / 1000.0;
    uint64_t targetFrame = 0;
    for (size_t i = 0; i < count; ++i) {
        const PacketSummary packet = m_packetManager->getAt(i);
        if (packet.protocol != "RTSP") {
            continue;
        }
        if (qAbs(packet.timestamp - targetTime) > 0.5) {
            continue;
        }
        const bool match = record.statusCode > 0
            ? packet.info.contains(QString::number(record.statusCode))
            : packet.info.contains(record.method, Qt::CaseInsensitive);
        if (match) {
            targetFrame = packet.frameNumber;
            break;
        }
    }

    if (!targetFrame) {
        return;
    }

    const int tabIndex = getTabIndexByPriority(4);
    if (tabIndex >= 0) {
        m_analysisTabs->setCurrentIndex(tabIndex);
    }

    for (int row = 0; row < m_expertModel->rowCount(); ++row) {
        if (m_expertModel->getPacket(row).frameNumber == targetFrame) {
            const QModelIndex index = m_expertModel->index(row, 0);
            m_packetTableView->scrollTo(index, QAbstractItemView::PositionAtCenter);
            m_packetTableView->selectRow(row);
            m_packetTableView->setFocus();
            break;
        }
    }
}

void RTSPAnalysisPage::onAnomalyDetected(const QString& type, const QString& description)
{
    const QString timestamp = QDateTime::currentDateTime().toString(Qt::ISODate);
    recordDiagnosticEvent(type, "warning", type, description, "analyzer", description);
    appendAiContextEvent("anomaly_detected", "analyzer",
                         QString("%1 - %2").arg(type, description),
                         "warning");
    if (m_statusLabel) {
        m_statusLabel->setText(QString("Warning: %1 - %2").arg(type, description));
    }
}

void RTSPAnalysisPage::onSdpParsed(const SDPInfo& sdpInfo)
{
    auto makeTrackKey = [](const SDPMediaDesc& media) {
        if (!media.controlUrl.isEmpty()) {
            return QString("control:%1").arg(media.controlUrl);
        }
        return QString("%1|pt=%2|%3|%4")
            .arg(media.mediaType)
            .arg(media.payloadType)
            .arg(media.codec)
            .arg(media.clockRate);
    };

    auto isRich = [](const SDPMediaDesc& media) {
        return !media.profileLevelId.isEmpty()
            || !media.spropParameterSets.isEmpty()
            || (media.attributes.contains("sprop-sps") && !media.attributes.value("sprop-sps").isEmpty())
            || (media.attributes.contains("sprop-pps") && !media.attributes.value("sprop-pps").isEmpty())
            || (media.attributes.contains("sprop-vps") && !media.attributes.value("sprop-vps").isEmpty());
    };

    SDPInfo merged = m_lastSdpInfo.mediaStreams.isEmpty() ? sdpInfo : m_lastSdpInfo;
    QMap<QString, int> keys;
    for (int i = 0; i < merged.mediaStreams.size(); ++i) {
        keys[makeTrackKey(merged.mediaStreams[i])] = i;
    }

    for (const auto& media : sdpInfo.mediaStreams) {
        const QString key = makeTrackKey(media);
        if (!keys.contains(key)) {
            merged.mediaStreams.push_back(media);
            keys[key] = merged.mediaStreams.size() - 1;
            continue;
        }

        auto& target = merged.mediaStreams[keys.value(key)];
        const bool mediaRich = isRich(media);
        const bool targetRich = isRich(target);

        if (target.mediaType.isEmpty()) target.mediaType = media.mediaType;
        if (target.port == 0) target.port = media.port;
        if (target.transport.isEmpty()) target.transport = media.transport;
        if (target.payloadType == 0) target.payloadType = media.payloadType;
        if (target.codec.isEmpty()) target.codec = media.codec;
        if (target.clockRate == 0) target.clockRate = media.clockRate;
        if (target.controlUrl.isEmpty()) target.controlUrl = media.controlUrl;

        if ((!targetRich || target.profileLevelId.isEmpty()) && !media.profileLevelId.isEmpty()) {
            target.profileLevelId = media.profileLevelId;
        }
        if ((!targetRich || target.spropParameterSets.isEmpty()) && !media.spropParameterSets.isEmpty()) {
            target.spropParameterSets = media.spropParameterSets;
        }
        if (!media.attributes.isEmpty() && (!targetRich || mediaRich)) {
            for (auto it = media.attributes.constBegin(); it != media.attributes.constEnd(); ++it) {
                if (!target.attributes.contains(it.key()) || target.attributes.value(it.key()).isEmpty() || mediaRich) {
                    target.attributes[it.key()] = it.value();
                }
            }
        }
    }

    dedupeMediaStreams(merged);
    m_lastSdpInfo = merged;
    m_currentAudioStreamInfo = buildAudioStreamInfoFromSdp(merged);
    m_sessionStore.updateRtpStreamSdpInfo(merged);
    updateSDPTranslation(merged);
    updateLiveFingerprint(merged);
    if (m_audioAnalysisWidget) {
        m_audioAnalysisWidget->setAudioStreamInfo(m_currentAudioStreamInfo);
        if (m_analyzer && m_analyzer->getAudioVideoSyncAnalyzer()) {
            auto* syncAnalyzer = m_analyzer->getAudioVideoSyncAnalyzer();
            m_audioAnalysisWidget->setSyncMetrics(syncAnalyzer->getCurrentMetrics());
            m_audioAnalysisWidget->updateHistoricalSamples(syncAnalyzer->getHistoricalSamples());
        }
    }
    markTabRefreshDirty(m_rtpInventoryWidget);
    if (merged.mediaStreams.isEmpty()) {
        recordDiagnosticEvent("SDP",
                              "error",
                              "SDP parse produced no media streams",
                              "No media streams were available after parsing the SDP payload.",
                              "sdp",
                              QString("warnings=%1 raw_lines=%2")
                                  .arg(merged.warnings.size())
                                  .arg(merged.rawLines.size()));
    } else if (merged.hasWarnings || !merged.warnings.isEmpty()) {
        recordDiagnosticEvent("SDP",
                              "warning",
                              "SDP warning",
                              merged.warnings.join("; "),
                              "sdp",
                              merged.warnings.join("; "),
                              QString(),
                              -1,
                              -1,
                              -1);
    }
    appendAiContextEvent("sdp_parsed", "sdp",
                         QString("SDP parsed with %1 media stream(s)").arg(merged.mediaStreams.size()),
                         merged.hasWarnings ? "warning" : "info");
}

void RTSPAnalysisPage::onRtpStatsUpdated(const RTPStats& stats)
{
    bool backendHealthy = m_useBackendTruth && m_probeClient && m_probeClient->isConnected();
    if (backendHealthy && m_lastBackendDataTime > 0) {
        backendHealthy = (QDateTime::currentMSecsSinceEpoch() - m_lastBackendDataTime) <= 3000;
        if (!backendHealthy) {
            m_useBackendTruth = false;
        }
    }

    RTPStats effectiveStats = stats;
    if (m_videoWidget && m_videoWidget->getPlayer()) {
        const auto playerStats = m_videoWidget->getPlayer()->getStreamStats();
        effectiveStats.demuxedPackets = playerStats.packetsReceived;
        effectiveStats.decodedFrames = playerStats.frameCount;
        effectiveStats.demuxLostPackets = playerStats.packetsLost;
        effectiveStats.corruptPackets = playerStats.packetsDisordered;
    }

    updateQoSDisplay(effectiveStats);
    if (!backendHealthy) {
        updateLossLabels(effectiveStats);
    }

    m_sessionStore.addRtpStats(effectiveStats);
    markTabRefreshDirty(m_rtpInventoryWidget);
    if (effectiveStats.lostPackets > 0 || effectiveStats.disorderedPackets > 0 || effectiveStats.corruptPackets > 0 || effectiveStats.jitterMs > 120.0) {
        recordDiagnosticEvent("RTP",
                              effectiveStats.corruptPackets > 0 ? "error" : "warning",
                              "RTP stream anomaly",
                              QString("lost=%1 disordered=%2 corrupt=%3 jitter=%4 bitrate=%5")
                                  .arg(effectiveStats.lostPackets)
                                  .arg(effectiveStats.disorderedPackets)
                                  .arg(effectiveStats.corruptPackets)
                                  .arg(QString::number(effectiveStats.jitterMs, 'f', 1))
                                  .arg(QString::number(effectiveStats.bitrateKbps, 'f', 1)),
                              "rtp",
                              QString("lost=%1 disordered=%2 corrupt=%3")
                                  .arg(effectiveStats.lostPackets)
                                  .arg(effectiveStats.disorderedPackets)
                                  .arg(effectiveStats.corruptPackets));
    }
    markAiContextDirty();
}

void RTSPAnalysisPage::syncAudioStreamRuntimeStats()
{
    if (!m_videoWidget || !m_videoWidget->getPlayer()) {
        return;
    }

    const auto playerStats = m_videoWidget->getPlayer()->getStreamStats();
    m_currentAudioStreamInfo.packetsReceived = static_cast<quint64>(qMax<qint64>(0, playerStats.packetsReceived));
    m_currentAudioStreamInfo.packetsLost = static_cast<quint64>(qMax<qint64>(0, playerStats.packetsLost));
    m_currentAudioStreamInfo.sinkWrites = static_cast<quint64>(qMax<qint64>(0, playerStats.audioSinkWrites));
    m_currentAudioStreamInfo.partialWrites = static_cast<quint64>(qMax<qint64>(0, playerStats.audioPartialWrites));
    m_currentAudioStreamInfo.droppedBytes = static_cast<quint64>(qMax<qint64>(0, playerStats.audioDroppedBytes));
    m_currentAudioStreamInfo.backpressureEvents = static_cast<quint64>(qMax<qint64>(0, playerStats.audioBackpressureEvents));

    if (m_audioAnalysisWidget) {
        m_audioAnalysisWidget->setAudioStreamInfo(m_currentAudioStreamInfo);
    }
}

void RTSPAnalysisPage::onNaluCaptured(const NALUInfo& info)
{
    m_sessionStore.addNalu(info);

    if (m_naluTable) {
        m_naluPendingQueue.append(info);
    }
    markTabRefreshDirty(m_naluTimelineWidget);
    if (!info.complianceValid) {
        recordDiagnosticEvent("NALU",
                              "warning",
                              info.typeName.isEmpty() ? "NALU compliance issue" : info.typeName,
                              info.complianceError.isEmpty() ? "NALU compliance check failed" : info.complianceError,
                              "nalu",
                              info.complianceError,
                              QString(),
                              -1,
                              info.videoFrameNo,
                              info.gopIndex);
    } else if (info.type == NALUType::SEI || info.type == NALUType::Unknown) {
        recordDiagnosticEvent("NALU",
                              "info",
                              info.typeName.isEmpty() ? "NALU observed" : info.typeName,
                              QString("frame=%1 size=%2").arg(info.videoFrameNo).arg(info.size),
                              "nalu",
                              QString(),
                              QString(),
                              -1,
                              info.videoFrameNo,
                              info.gopIndex);
    }
    if (info.type == NALUType::SPS || info.type == NALUType::VPS || info.type == NALUType::PPS) {
        updateLiveFingerprint(m_lastSdpInfo);
    }
    markAiContextDirty();
}

void RTSPAnalysisPage::onGopMetricsUpdated(const GOPMetrics& metrics)
{
    if (!m_gopHealthLabel) {
        return;
    }
    const int frameCount = metrics.lastGopFrameCount > 0 ? metrics.lastGopFrameCount : metrics.gopFrameCount;
    const double durationMs = metrics.lastGopDurationMs > 0 ? metrics.lastGopDurationMs : metrics.gopDurationMs;
    m_gopHealthLabel->setText(QString("GOP stability %1 | frames %2 | duration %3 ms")
        .arg(QString::number(metrics.gopStability, 'f', 1))
        .arg(frameCount)
        .arg(QString::number(durationMs, 'f', 0)));
    if (!metrics.anomalyType.isEmpty() || metrics.gopStability < 80.0 || metrics.timingScore < 80.0) {
        recordDiagnosticEvent("GOP",
                              (metrics.gopStability < 60.0 || metrics.timingScore < 60.0) ? "error" : "warning",
                              metrics.anomalyType.isEmpty() ? "GOP instability" : metrics.anomalyType,
                              QString("stability=%1 frames=%2 duration=%3 timing=%4")
                                  .arg(QString::number(metrics.gopStability, 'f', 1))
                                  .arg(frameCount)
                                  .arg(QString::number(durationMs, 'f', 0))
                                  .arg(QString::number(metrics.timingScore, 'f', 1)),
                              "gop",
                              QString("last_gop_frames=%1 last_gop_duration_ms=%2")
                                  .arg(metrics.lastGopFrameCount)
                                  .arg(QString::number(metrics.lastGopDurationMs, 'f', 0)),
                              QString(),
                              -1,
                              -1,
                              -1);
    }
}

void RTSPAnalysisPage::onMetadataReady(int, const StreamMetadata& metadata)
{
    if (m_metadataLabel) {
        m_metadataLabel->setText(QString("%1 | %2x%3 | %4 FPS | %5")
            .arg(metadata.codec)
            .arg(metadata.width)
            .arg(metadata.height)
            .arg(QString::number(metadata.fps, 'f', 1))
            .arg(metadata.pixelFormat));
    }

    if (!metadata.extradata.isEmpty()) {
        bool updated = false;
        for (auto& stream : m_lastSdpInfo.mediaStreams) {
            if (stream.mediaType != "video") {
                continue;
            }
            const QString base64 = metadata.extradata.toBase64();
            if (!stream.spropParameterSets.contains(base64)) {
                if (!stream.spropParameterSets.isEmpty()) {
                    stream.spropParameterSets += ",";
                }
                stream.spropParameterSets += base64;
                updated = true;
            }
        }
        if (updated && m_analyzer) {
            m_analyzer->updateSDPInfo(m_lastSdpInfo);
            updateSDPTranslation(m_lastSdpInfo);
            updateLiveFingerprint(m_lastSdpInfo);
            recordDiagnosticEvent("Decoder",
                                  "info",
                                  "Decoder metadata updated",
                                  QString("%1 %2x%3 %4")
                                      .arg(metadata.codec)
                                      .arg(metadata.width)
                                      .arg(metadata.height)
                                      .arg(metadata.pixelFormat),
                                  "decoder",
                                  QString("extradata=%1").arg(metadata.extradata.size()),
                                  QString(),
                                  -1,
                                  -1,
                                  -1);
        }
    }
}

void RTSPAnalysisPage::onConnectionStatusChanged(const QString& status)
{
    if (m_statusLabel) {
        m_statusLabel->setText(status);
    }
    const QString lowered = status.trimmed().toLower();
    if ((lowered.contains("playing") || lowered.contains("connected")) && m_probeClient && m_probeClient->isConnected()) {
        ensureProbeCaptureArmed(QString("session-status:%1").arg(status), false);
    }
    if (lowered.contains("error") || lowered.contains("failed") || lowered.contains("disconnect")) {
        recordDiagnosticEvent("RTSP",
                              lowered.contains("error") ? "error" : "warning",
                              "Session state change",
                              status,
                              "session",
                              status);
    }
    appendAiContextEvent("connection_status_changed", "session", status, "info");
}

void RTSPAnalysisPage::onErrorOccurred(const QString& error)
{
    if (isAuthenticationFailure(error)) {
        handlePlaybackErrorText(error);
        return;
    }
    if (m_statusLabel) {
        m_statusLabel->setText(QString("Error: %1").arg(error));
    }
    if (m_isShuttingDown || (isBenignShutdownError(error) && !isVisible())) {
        return;
    }
    recordDiagnosticEvent("Decoder",
                          "error",
                          "Analysis error",
                          error,
                          "decoder",
                          error);
    ModernMessageDialog::showError(this, "Analysis Error", error);
}

void RTSPAnalysisPage::onNaluBatchTimeout()
{
    if (!m_naluTable || m_naluPendingQueue.isEmpty()) {
        return;
    }

    QVector<NALUInfo> batch;
    batch.swap(m_naluPendingQueue);

    for (const auto& info : batch) {
        if (info.type == NALUType::IDR) {
            ++m_gopIdrCount;
            if (m_lastIdrTimeMs > 0) {
                const qint64 interval = info.timestampMs - m_lastIdrTimeMs;
                if (interval > 0) {
                    if (m_minIdrIntervalMs == 0 || interval < m_minIdrIntervalMs) m_minIdrIntervalMs = interval;
                    if (interval > m_maxIdrIntervalMs) m_maxIdrIntervalMs = interval;
                    m_sumIdrIntervalMs += interval;
                    ++m_idrIntervalCount;
                }
            }
            m_lastIdrTimeMs = info.timestampMs;
        } else if (info.type == NALUType::P_Slice || info.type == NALUType::Slice) {
            ++m_gopPCount;
        } else if (info.type == NALUType::B_Slice) {
            ++m_gopBCount;
        } else if (info.type == NALUType::SPS) {
            ++m_gopSpsCount;
        } else if (info.type == NALUType::PPS) {
            ++m_gopPpsCount;
        }
    }

    const int total = m_gopIdrCount + m_gopPCount + m_gopBCount + m_gopSpsCount + m_gopPpsCount;
    if (total > 0) {
        const double idrRatio = m_gopIdrCount * 100.0 / total;
        const double avgInterval = m_idrIntervalCount > 0 ? m_sumIdrIntervalMs / double(m_idrIntervalCount) : 0.0;
        if (m_gopCountLabel) {
            m_gopCountLabel->setText(QString("IDR %1 (%2%%) | P %3 | B %4 | SPS %5 | PPS %6")
                .arg(m_gopIdrCount)
                .arg(QString::number(idrRatio, 'f', 1))
                .arg(m_gopPCount)
                .arg(m_gopBCount)
                .arg(m_gopSpsCount)
                .arg(m_gopPpsCount));
        }
        if (m_gopIntervalLabel) {
            m_gopIntervalLabel->setText(QString("IDR interval avg %1 ms | min %2 | max %3")
                .arg(QString::number(avgInterval, 'f', 0))
                .arg(m_minIdrIntervalMs)
                .arg(m_maxIdrIntervalMs));
        }
    }

    if (m_gopIdrCount > 0 && m_gopPatternLabel) {
        const int avgGopLength = (m_gopPCount + m_gopBCount) / qMax(1, m_gopIdrCount);
        m_gopPatternLabel->setText(QString("Pattern: I + %1 dependent frames").arg(avgGopLength));
    }

    markTabRefreshDirty(m_naluTimelineWidget);
    refreshVisibleDirtyTab();
    checkNaluAutoScrollState();

    m_naluTable->setUpdatesEnabled(false);
    for (const auto& info : batch) {
        if (info.type != NALUType::IDR
            && info.type != NALUType::SPS
            && info.type != NALUType::PPS
            && info.type != NALUType::VPS
            && info.type != NALUType::SEI) {
            continue;
        }

        int row = m_naluTable->rowCount();
        if (row > 200) {
            m_naluTable->removeRow(0);
            row = m_naluTable->rowCount();
        }
        m_naluTable->insertRow(row);

        auto* ptsItem = new QTableWidgetItem(QString::number(info.timestampMs));
        auto* typeItem = new QTableWidgetItem(info.typeName.isEmpty() ? QString("Type %1").arg(int(info.type)) : info.typeName);
        auto* sizeItem = new QTableWidgetItem(QString::number(info.size));

        ptsItem->setTextAlignment(Qt::AlignCenter);
        typeItem->setTextAlignment(Qt::AlignCenter);
        sizeItem->setTextAlignment(Qt::AlignCenter);

        if (!info.complianceValid) {
            typeItem->setText(typeItem->text() + QString(" [FAIL %1]").arg(info.complianceError));
            for (auto* item : {ptsItem, typeItem, sizeItem}) {
                item->setBackground(QColor("#FDE7E9"));
            }
        }

        m_naluTable->setItem(row, 0, ptsItem);
        m_naluTable->setItem(row, 1, typeItem);
        m_naluTable->setItem(row, 2, sizeItem);
    }
    m_naluTable->setUpdatesEnabled(true);

    if (m_naluAutoScroll) {
        m_naluTable->scrollToBottom();
    }
}

void RTSPAnalysisPage::checkNaluAutoScrollState()
{
    if (!m_naluTable || !m_naluAutoScroll) {
        return;
    }
    if (auto* bar = m_naluTable->verticalScrollBar()) {
        if (bar->value() < bar->maximum() - 10) {
            m_naluAutoScroll = false;
            if (m_naluAutoScrollBtn) {
                m_naluAutoScrollBtn->setText("Auto-scroll: OFF");
            }
        }
    }
}

void RTSPAnalysisPage::updateGopBar()
{
    static quint64 s_gopSummaryUpdateCount = 0;
    ++s_gopSummaryUpdateCount;
    QElapsedTimer timer;
    timer.start();
    const QVector<NALUInfo>& storeNalus = m_sessionStore.naluHistory();
    const QVector<GopSummaryItem> storeGops = m_sessionStore.gopSummary();
    if (s_gopSummaryUpdateCount <= 5 || (s_gopSummaryUpdateCount % 100) == 0) {
        qDebug() << "[GOP][SummaryCache]"
                 << "update=" << s_gopSummaryUpdateCount
                 << "mode=store"
                 << "history=" << storeNalus.size()
                 << "gops=" << storeGops.size()
                 << "elapsedMs=" << timer.elapsed();
    }
    if (m_gopBarWidget) {
        m_gopBarWidget->updateData(storeNalus, storeGops);
    }
}

void RTSPAnalysisPage::updateProtocolPie()
{
    if (!m_protocolPieWidget) {
        return;
    }
    const QString cacheKey = QString("%1|%2|%3|%4")
        .arg(m_filterSource ? m_filterSource->text().trimmed() : QString(),
             m_filterDest ? m_filterDest->text().trimmed() : QString(),
             m_filterProtocol ? m_filterProtocol->text().trimmed() : QString(),
             QString::number(m_sessionStore.packetCount()));
    if (cacheKey != m_protocolPieCacheKey) {
        m_protocolPieCacheValue = buildProtocolDistribution(2000);
        m_protocolPieCacheKey = cacheKey;
    }
    m_protocolPieWidget->setData(m_protocolPieCacheValue);
}

QMap<QString, double> RTSPAnalysisPage::buildProtocolDistribution(int maxWindow,
                                                                  const QString& filterSrc,
                                                                  const QString& filterDst,
                                                                  const QString& filterProto) const
{
    QElapsedTimer timer;
    timer.start();
    const int window = qMax(1, maxWindow);
    const bool hasFilter = !filterSrc.trimmed().isEmpty()
        || !filterDst.trimmed().isEmpty()
        || !filterProto.trimmed().isEmpty();
    const QMap<QString, double> stats = m_sessionStore.protocolDistribution(window, filterSrc, filterDst, filterProto);

    static quint64 s_protocolPieMetricCount = 0;
    ++s_protocolPieMetricCount;
    if (s_protocolPieMetricCount <= 5 || (s_protocolPieMetricCount % 100) == 0) {
        qDebug() << "[DeepDiagnosis][ProtocolPie]"
                 << "storeMode=" << (hasFilter ? "scan" : "cache")
                 << "boundedRows=" << qMin(window, m_sessionStore.packetCount())
                 << "elapsedMs=" << timer.elapsed()
                 << "window=" << window;
    }

    return stats;
}

void RTSPAnalysisPage::initializeLogTailer()
{
    QFile initFile("D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/build/Debug/rtsp_analyzer_debug.log");
    if (initFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_logFilePos = initFile.size();
        initFile.close();
    }

    if (m_logFileTailer) {
        connect(m_logFileTailer, &QTimer::timeout, this, &RTSPAnalysisPage::onLogFileTailTimeout);
        m_logFileTailer->start(500);
    }
}

void RTSPAnalysisPage::onLogFileTailTimeout()
{
    QFile file("D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/build/Debug/rtsp_analyzer_debug.log");
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }

    file.seek(m_logFilePos);
    QTextStream in(&file);
    QString newContent;
    while (!in.atEnd()) {
        QString line = in.readLine();
        if (line.contains("[ProbeClient] RECV FrameHeader")) {
            continue;
        }
        line.remove(QRegularExpression(R"(^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d+ - )"));
        newContent += line + '\n';
    }
    m_logFilePos = file.pos();
    file.close();

    if (newContent.isEmpty() || !m_backendLogView) {
        return;
    }

    if (m_backendLogView->document()->blockCount() > 2000) {
        QTextCursor cursor(m_backendLogView->document());
        cursor.movePosition(QTextCursor::Start);
        cursor.movePosition(QTextCursor::Down, QTextCursor::KeepAnchor, 500);
        cursor.removeSelectedText();
    }
    m_backendLogView->append(newContent.trimmed());
}

void RTSPAnalysisPage::onProbeConnectionChanged(bool connected)
{
    if (m_probeConnectionStatus) {
        m_probeConnectionStatus->setText(connected ? "Probe: connected" : "Probe: disconnected");
    }
    if (m_probeInlineSummaryLabel && !connected) {
        m_probeInlineSummaryLabel->setText("Waiting for probe data");
        m_probeInlineSummaryLabel->setToolTip("Backend probe is disconnected");
    }
    if (!connected) {
        m_hasProbeSummary = false;
    }
    updateStreamHealthSummary();

    if (connected) {
        if (m_probeClient) {
            ensureProbeCaptureArmed("probe-connected", true);
        }
    } else {
        m_useBackendTruth = false;
        resetProbeCaptureState();
    }
}

QString RTSPAnalysisPage::currentProbeInterfaceSelection() const
{
    const QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString().trimmed() : QString("AUTO");
    return iface.compare("AUTO", Qt::CaseInsensitive) == 0 ? QString() : iface;
}

void RTSPAnalysisPage::resetProbeCaptureState()
{
    m_probeCaptureArmed = false;
    m_probeEmptyWatchdogRaised = false;
    m_probeCaptureSignature.clear();
    m_probeCaptureArmTimeMs = 0;
}

void RTSPAnalysisPage::ensureProbeCaptureArmed(const QString& reason, bool forceReset)
{
    if (!m_probeClient || !m_probeClient->isConnected() || !m_shouldBeConnected || !m_isAnalyzing || !m_urlInput) {
        return;
    }

    const QString url = m_urlInput->text().trimmed();
    if (url.isEmpty()) {
        return;
    }

    const QString iface = currentProbeInterfaceSelection();
    const QString signature = QString("%1|%2").arg(url, iface);
    if (!forceReset && m_probeCaptureArmed && m_probeCaptureSignature == signature) {
        return;
    }

    m_probeClient->sendSubscribeDiagnosis();
    if (forceReset || m_probeCaptureSignature != signature) {
        m_probeClient->sendResetCapture();
    }
    m_probeClient->sendStartCapture(url, iface);

    m_probeCaptureArmed = true;
    m_probeEmptyWatchdogRaised = false;
    m_probeCaptureSignature = signature;
    m_probeCaptureArmTimeMs = QDateTime::currentMSecsSinceEpoch();

    if (m_probeLogView) {
        m_probeLogView->append(QString("[INFO] Probe capture armed (%1) for %2 on %3")
            .arg(reason,
                 redactRtspUrl(url),
                 iface.isEmpty() ? QString("AUTO") : iface));
    }
}

void RTSPAnalysisPage::updateSDPTranslation(const SDPInfo& sdpInfo)
{
    updateSDPTranslationWidget(m_sdpTranslationText, sdpInfo);
}

void RTSPAnalysisPage::updateQoSDisplay(const RTPStats& stats)
{
    if (m_ppsValLabel) {
        m_ppsValLabel->setText(QString::number(static_cast<double>(stats.totalPackets), 'f', 1));
    }
    if (m_bitrateValLabel) {
        m_bitrateValLabel->setText(QString::number(stats.bitrateKbps, 'f', 1));
    }
    if (!m_useBackendTruth && m_lossValLabel) {
        const double loss = (stats.totalPackets + stats.lostPackets) > 0
            ? stats.lostPackets * 100.0 / (stats.totalPackets + stats.lostPackets)
            : 0.0;
        m_lossValLabel->setText(QString::number(loss, 'f', 2));
    }
    if (m_jitterValLabel) {
        m_jitterValLabel->setText(QString::number(stats.jitterMs, 'f', 1));
    }

    QoSWidgets widgets;
    widgets.lossChart = m_lossChart;
    widgets.lossGraph = m_lossGraph;
    widgets.bitrateChart = m_bitrateChart;
    widgets.bitrateGraph = m_bitrateGraph;
    widgets.jitterChart = m_jitterChart;
    widgets.jitterGraph = m_jitterGraph;
    widgets.jitterWidget = m_jitterWaterLevel;
    widgets.videoWidget = m_videoWidget;
    widgets.statusLabel = m_statusLabel;
    widgets.lossValLabel = m_lossValLabel;
    widgets.useBackendTruth = m_useBackendTruth;
    nccs::updateQoSDisplay(stats, widgets);
    updateStreamHealthSummary();
}

void RTSPAnalysisPage::updateStreamHealthSummary()
{
    if (!m_probeSummaryRtspLabel || !m_probeSummaryRuntimeLabel || !m_probeSummaryTransportLabel || !m_probeSummaryBufferLabel) {
        return;
    }

    const QString runtimeText = m_sessionRuntimeLabel
        ? m_sessionRuntimeLabel->text().trimmed()
        : QStringLiteral("--:--");
    const QString urlText = redactRtspUrl(m_activeSessionUrl.isEmpty()
        ? (m_urlInput ? m_urlInput->text().trimmed() : QString())
        : m_activeSessionUrl);
    const auto lineHtml = [](const QString& label, const QString& value) {
        return QString("<span style=\"color:#64748B;font-weight:700;\">%1:</span> <span>%2</span>")
            .arg(label, value.toHtmlEscaped());
    };

    if (!m_hasProbeSummary) {
        m_probeSummaryRtspLabel->setText(QString("<div>%1</div>").arg(lineHtml("RTSP", urlText)));
        m_probeSummaryRuntimeLabel->setText(QString("<div>%1</div>").arg(lineHtml("Runtime", runtimeText)));
        m_probeSummaryTransportLabel->setText("<div><span style=\"color:#64748B;font-weight:700;\">Transport:</span> <span>waiting for data</span></div>");
        m_probeSummaryBufferLabel->setText("<div><span style=\"color:#64748B;font-weight:700;\">Buffer:</span> <span>waiting for data</span></div>");
        m_probeSummaryRtspLabel->setToolTip("Stream Health Summary");
        return;
    }

    const QString transportLine = QString("PPS %1 | Bitrate %2 kbps | Loss %3% | Jitter %4 ms")
        .arg(QString::number(m_lastProbeSummary.pps, 'f', 1))
        .arg(QString::number(m_lastProbeSummary.bitrateKbps, 'f', 1))
        .arg(QString::number(m_lastProbeSummary.packetLossRate, 'f', 2))
        .arg(QString::number(m_lastProbeSummary.jitterMs, 'f', 1));

    const QString bufferLine = QString("Buffer %1 ms | Overflow %2 | Underflow %3")
        .arg(QString::number(m_lastProbeSummary.bufferWatermark, 'f', 1))
        .arg(m_lastProbeSummary.bufferOverflows)
        .arg(m_lastProbeSummary.bufferUnderflows);

    m_probeSummaryRtspLabel->setText(QString("<div>%1</div>").arg(lineHtml("RTSP", urlText)));
    m_probeSummaryRuntimeLabel->setText(QString("<div>%1</div>").arg(lineHtml("Runtime", runtimeText)));
    m_probeSummaryTransportLabel->setText(QString("<div>%1</div>").arg(lineHtml("Transport", transportLine)));
    m_probeSummaryBufferLabel->setText(QString("<div>%1</div>").arg(lineHtml("Buffer", bufferLine)));
    m_probeSummaryRtspLabel->setToolTip(QString("Backend probe transport summary\n%1").arg(bufferLine));
}

void RTSPAnalysisPage::updateLossLabels(const RTPStats& stats)
{
    if (!m_lossDetailsLabel) {
        return;
    }

    const double rtpLoss = stats.totalPackets > 0 ? stats.lostPackets * 100.0 / stats.totalPackets : 0.0;
    const double appLoss = stats.appTotalFramesExpected > 0
        ? stats.appLostFrames * 100.0 / stats.appTotalFramesExpected
        : 0.0;

    m_lossDetailsLabel->setText(QString("RTP loss %1%% (%2/%3) | App loss %4%% (%5/%6)")
        .arg(QString::number(rtpLoss, 'f', 2))
        .arg(stats.lostPackets)
        .arg(stats.totalPackets)
        .arg(QString::number(appLoss, 'f', 2))
        .arg(stats.appLostFrames)
        .arg(stats.appTotalFramesExpected));
}

void RTSPAnalysisPage::updateSequenceDiagram()
{
    if (!m_analyzer) {
        return;
    }
    const QVector<SignalingRecord> records = m_analyzer->getSignalingRecords();
    QVector<SignalingRecord> displayRecords;
    displayRecords.reserve(records.size());
    for (const auto& rec : records) {
        if (m_hideKeepAliveCheck && m_hideKeepAliveCheck->isChecked() && isKeepAliveRecord(rec)) {
            continue;
        }
        displayRecords.push_back(rec);
    }
    if (displayRecords.isEmpty()) {
        displayRecords = records;
    }
    if (m_nativeFlowWidget) {
        m_nativeFlowWidget->setRecords(displayRecords);
    }
    if (auto* seq = m_sequenceDiagramWidget ? qobject_cast<SequenceDiagramWidget*>(m_sequenceDiagramWidget) : nullptr) {
        seq->setRecords(displayRecords);
    } else if (m_sequenceDiagramWidget) {
        if (auto* child = m_sequenceDiagramWidget->findChild<SequenceDiagramWidget*>()) {
            child->setRecords(displayRecords);
        }
    }
}

void RTSPAnalysisPage::updateScores()
{
    if (!m_analyzer || !m_complianceScorer || !m_transportScorer || !m_codecScorer) {
        return;
    }

    ScoresContext ctx;
    ctx.analyzer = m_analyzer;
    ctx.complianceScorer = m_complianceScorer.get();
    ctx.transportScorer = m_transportScorer.get();
    ctx.codecScorer = m_codecScorer.get();
    ctx.complianceTable = m_complianceTable;
    ctx.overallScoreLabel = m_overallScoreLabel;
    ctx.scoreCategoryLabel = m_scoreCategoryLabel;
    ctx.transportScoreLabel = m_transportScoreLabel;
    ctx.codecScoreLabel = m_codecScoreLabel;
    ctx.complianceScoreLabel = m_complianceScoreLabel;
    ctx.audioScoreLabel = m_audioScoreLabel;
    ctx.qosSamples = &m_sessionStore.qosSamples();
    ctx.gopHistory = &m_sessionStore.naluHistory();
    ctx.lastSdpInfo = &m_lastSdpInfo;
    ctx.audioStreamInfo = &m_currentAudioStreamInfo;
    AudioVideoSyncMetrics audioSyncMetrics;
    if (m_analyzer && m_analyzer->getAudioVideoSyncAnalyzer()) {
        audioSyncMetrics = m_analyzer->getAudioVideoSyncAnalyzer()->getCurrentMetrics();
        ctx.audioSyncMetrics = &audioSyncMetrics;
    }
    const AssessmentSnapshot snapshot = nccs::buildAssessmentSnapshot(ctx);
    setDeductions(snapshot.compliance.deductionDetails);
    nccs::applyAssessmentSnapshot(ctx, snapshot);
}

void RTSPAnalysisPage::onNaluAutoScrollToggled()
{
    m_naluAutoScroll = !m_naluAutoScroll;
    if (m_naluAutoScrollBtn) {
        m_naluAutoScrollBtn->setText(m_naluAutoScroll ? "Auto-scroll: ON" : "Auto-scroll: OFF");
    }
    if (m_naluAutoScroll && m_naluTable) {
        m_naluTable->scrollToBottom();
    }
}

void RTSPAnalysisPage::onNaluTabChanged(int index)
{
    if (!m_analysisTabs || index < 0 || index >= m_analysisTabs->count()) {
        return;
    }

    QWidget* tabWidget = m_analysisTabs->widget(index);
    markTabRefreshDirty(tabWidget);
    refreshVisibleDirtyTab();
}

void RTSPAnalysisPage::refreshTabScopedViews(QWidget* tabWidget, bool force)
{
    if (!tabWidget) {
        return;
    }

    if (m_analysisTabs) {
        const int index = m_analysisTabs->indexOf(tabWidget);
        if (index >= 0) {
            m_aiState.contextLastTabName = m_analysisTabs->tabText(index);
        }
    }

    const auto* descriptor = tabDescriptorForWidget(tabWidget);
    if (descriptor && descriptor->refreshCallback) {
        (this->*(descriptor->refreshCallback))(force);
    }
}

void RTSPAnalysisPage::refreshGopAnalysisTab(bool /*force*/)
{
    updateGopBar();
}

void RTSPAnalysisPage::refreshRtpInventoryTab(bool /*force*/)
{
    if (!m_rtpInventoryWidget) {
        return;
    }
    m_rtpInventoryWidget->setStreams(m_sessionStore.rtpStreamSummary());
}

void RTSPAnalysisPage::refreshDeepDiagnosisTab(bool force)
{
    if (!m_packetTableView || !m_expertModel) {
        return;
    }

    // Deep Diagnosis is a live window; refresh the backing model whenever this tab is repainted.
    m_deepDiagnosisTabPrimed = true;
    m_expertModel->forceRefresh();
    ++m_deepDiagnosisTabRefreshCount;
    updateProtocolPie();
    if (m_deepDiagnosisTabRefreshCount <= 5 || (m_deepDiagnosisTabRefreshCount % 100) == 0) {
        qDebug() << "[DeepDiagnosis][TabRefresh]"
                 << "count=" << m_deepDiagnosisTabRefreshCount
                 << "force=" << force
                 << "rows=" << m_expertModel->rowCount();
    }
}

void RTSPAnalysisPage::refreshAiAnalysisTab(bool force)
{
    refreshAiContextPreviewForActiveTab(force);
}

void RTSPAnalysisPage::refreshSequenceDiagramTab(bool /*force*/)
{
    updateSequenceDiagram();
}

void RTSPAnalysisPage::refreshDiagnosticTimelineTab(bool /*force*/)
{
    if (m_diagnosticTimelineWidget) {
        m_diagnosticTimelineWidget->setEvents(m_sessionStore.diagnosticEvents());
    }
}

void RTSPAnalysisPage::markTabRefreshDirty(QWidget* tabWidget)
{
    if (tabWidget) {
        m_dirtyTabs.insert(tabWidget);
        if (m_uiRefreshTimer && !m_uiRefreshTimer->isActive()) {
            m_uiRefreshTimer->start(100);
        }
    }
}

void RTSPAnalysisPage::refreshVisibleDirtyTab()
{
    if (!m_analysisTabs) {
        return;
    }

    QWidget* tabWidget = m_analysisTabs->currentWidget();
    if (!tabWidget) {
        return;
    }

    const bool needsImmediateRefresh = (tabWidget == m_deepDiagnosisWidget)
        || (tabWidget == m_rtpInventoryWidget)
        || (tabWidget == m_diagnosticTimelineWidget);
    if (!needsImmediateRefresh && !m_dirtyTabs.contains(tabWidget)) {
        return;
    }

    m_dirtyTabs.remove(tabWidget);
    refreshTabScopedViews(tabWidget, needsImmediateRefresh);
}

void RTSPAnalysisPage::processDeferredUiRefresh()
{
    if (!m_analysisTabs) {
        return;
    }

    refreshVisibleDirtyTab();
    // Only keep draining when the active tab is still dirty after a refresh pass.
    QWidget* active = m_analysisTabs->currentWidget();
    if (m_uiRefreshTimer && active && m_dirtyTabs.contains(active)) {
        m_uiRefreshTimer->start(100);
    }

    if (m_analysisTabs->currentWidget() == m_aiAnalysisWidget) {
        refreshAiContextPreview(false);
    }
}

void RTSPAnalysisPage::addSignalingToTable(const SignalingRecord& record)
{
    if (!m_signalingTable) {
        return;
    }

    const int row = m_signalingTable->rowCount();
    m_signalingTable->insertRow(row);

    auto* timeItem = new QTableWidgetItem(QString::number(record.timestampMs));
    auto* directionItem = new QTableWidgetItem(record.direction);
    auto* methodItem = new QTableWidgetItem(record.method.isEmpty()
        ? QString("%1 %2").arg(record.statusCode).arg(record.statusText)
        : safeMethodLabel(record));
    auto* statusItem = new QTableWidgetItem(record.statusCode == 0 ? "-" : QString::number(record.statusCode));
    auto* latencyItem = new QTableWidgetItem(QString::number(record.latencyMs));

    QString headers;
    for (auto it = record.headers.begin(); it != record.headers.end(); ++it) {
        if (!headers.isEmpty()) {
            headers += " | ";
        }
        headers += QString("%1=%2").arg(it.key(), it.value());
    }
    auto* headersItem = new QTableWidgetItem(headers);
    headersItem->setToolTip(headers);

    for (auto* item : {timeItem, directionItem, methodItem, statusItem, latencyItem}) {
        item->setTextAlignment(Qt::AlignCenter);
    }

    if (record.direction == "C->S") {
        directionItem->setData(Qt::UserRole, QColor("#0F6CBD"));
    } else {
        directionItem->setData(Qt::UserRole, QColor("#107C10"));
    }
    if (record.statusCode >= 200 && record.statusCode < 300) {
        statusItem->setData(Qt::UserRole, QColor("#107C10"));
    } else if (record.statusCode >= 400) {
        statusItem->setData(Qt::UserRole, QColor("#D13438"));
    }

    m_signalingTable->setItem(row, 0, timeItem);
    m_signalingTable->setItem(row, 1, directionItem);
    m_signalingTable->setItem(row, 2, methodItem);
    m_signalingTable->setItem(row, 3, statusItem);
    m_signalingTable->setItem(row, 4, latencyItem);
    m_signalingTable->setItem(row, 5, headersItem);
    m_signalingTable->scrollToBottom();
}

} // namespace nccs
