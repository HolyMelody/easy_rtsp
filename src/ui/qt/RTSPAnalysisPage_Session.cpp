#include "RTSPAnalysisPage.h"

#include <QUrl>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QSettings>
#include <QSignalBlocker>
#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include "infrastructure/EnvironmentChecker.h"
#include "infrastructure/settings/AiProviderSettingsStore.h"
#include "ui/qt/PacketDetailPresenter.h"

namespace nccs {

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
    m_uiFrameToBackendFrame.clear();
    m_useBackendTruth = false;
    m_lastBackendDataTime = 0;
    m_lastRealPacketTimestamp = 0.0;
    if (m_packetDetailPresenter) {
        m_packetDetailPresenter->clear();
    }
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
        m_statusLabel->setText("Connecting...");
        m_statusLabel->setToolTip(url);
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

void RTSPAnalysisPage::loadPersistentSettings()
{
    loadRtspHistory();
    loadAiProviderConfigs();
    if (m_aiContextPreview) {
        const QJsonDocument doc(buildAiContextSnapshot(false));
        m_aiContextPreview->setPlainText(QString::fromUtf8(doc.toJson(QJsonDocument::Indented)));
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
    m_aiProviderConfigs = AiProviderSettingsStore::load();
    rebuildAiProviderSelector();
}

void RTSPAnalysisPage::saveAiProviderConfigs()
{
    AiProviderSettingsStore::save(m_aiProviderConfigs);
}

void RTSPAnalysisPage::rebuildAiProviderSelector()
{
    if (!m_aiProviderCombo) {
        return;
    }
    QSignalBlocker blocker(m_aiProviderCombo);
    m_aiProviderCombo->clear();
    for (const QVariant& v : m_aiProviderConfigs) {
        const QVariantMap cfg = v.toMap();
        m_aiProviderCombo->addItem(cfg.value("provider").toString());
    }
    if (m_aiProviderCombo->count() > 0) {
        m_aiProviderCombo->setCurrentIndex(0);
        onAiProviderSelectionChanged(0);
    } else {
        m_activeAiProviderIndex = -1;
        if (m_aiBaseUrlInput) m_aiBaseUrlInput->clear();
        if (m_aiModelInput) m_aiModelInput->clear();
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
    m_activeAiProviderIndex = index;
    if (index < 0 || index >= m_aiProviderConfigs.size()) {
        return;
    }
    const QVariantMap cfg = m_aiProviderConfigs.at(index).toMap();
    if (m_aiBaseUrlInput) m_aiBaseUrlInput->setText(cfg.value("base_url").toString());
    if (m_aiModelInput) m_aiModelInput->setText(cfg.value("model").toString());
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
    cfg["model"] = m_aiModelInput ? m_aiModelInput->text().trimmed() : QString();
    cfg["api_key"] = m_aiApiKeyInput ? m_aiApiKeyInput->text() : QString();
    cfg["timeout_ms"] = m_aiTimeoutInput ? m_aiTimeoutInput->text().toInt() : 15000;
    cfg["temperature"] = m_aiTemperatureInput ? m_aiTemperatureInput->text().trimmed() : QString();

    int existing = -1;
    for (int i = 0; i < m_aiProviderConfigs.size(); ++i) {
        if (m_aiProviderConfigs.at(i).toMap().value("provider").toString() == provider) {
            existing = i;
            break;
        }
    }
    if (existing >= 0) {
        m_aiProviderConfigs[existing] = cfg;
    } else {
        m_aiProviderConfigs.push_back(cfg);
    }
    saveAiProviderConfigs();
    rebuildAiProviderSelector();
}

void RTSPAnalysisPage::onAiDeleteConfig()
{
    if (m_activeAiProviderIndex < 0 || m_activeAiProviderIndex >= m_aiProviderConfigs.size()) {
        return;
    }
    m_aiProviderConfigs.removeAt(m_activeAiProviderIndex);
    saveAiProviderConfigs();
    rebuildAiProviderSelector();
}

void RTSPAnalysisPage::onAiTestConnection()
{
    const QString baseUrlText = m_aiBaseUrlInput ? m_aiBaseUrlInput->text().trimmed() : QString();
    const QString apiKey = m_aiApiKeyInput ? m_aiApiKeyInput->text() : QString();
    const QString model = m_aiModelInput ? m_aiModelInput->text().trimmed() : QString();
    const int timeoutMs = m_aiTimeoutInput ? qMax(1000, m_aiTimeoutInput->text().toInt()) : 15000;

    QUrl baseUrl(baseUrlText);
    if (!baseUrl.isValid() || baseUrl.scheme().isEmpty() || baseUrl.host().isEmpty()) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("AI connection test failed: invalid Base URL");
        }
        if (m_aiResultView) {
            m_aiResultView->setPlainText("Connection test failed: Base URL must include scheme and host, for example https://api.example.com/v1");
        }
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
        if (m_aiResultView) {
            m_aiResultView->setPlainText("Connection test needs a model name. Some providers do not expose /v1/models, so the fallback ping uses /v1/chat/completions.");
        }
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
        if (m_aiResultView) {
            m_aiResultView->setPlainText(detail);
        }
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

    auto runChatFallback = [=]() {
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
            detail += QString("\nModels endpoint was unavailable; fallback used chat completions.");
            detail += QString("\nEndpoint: %1").arg(reply->url().toString(QUrl::RemoveUserInfo));
            detail += QString("\nModel: %1").arg(model);
            if (!errorText.isEmpty()) {
                detail += QString("\nNetwork error: %1").arg(errorText);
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
            const QString summary = QString("AI connection OK: models HTTP %1 in %2 ms").arg(httpStatus).arg(ms);
            QString detail = summary;
            detail += QString("\nEndpoint: %1").arg(reply->url().toString(QUrl::RemoveUserInfo));
            finishTest(summary, detail);
        } else if (httpStatus == 404 || httpStatus == 405) {
            reply->deleteLater();
            delete elapsed;
            runChatFallback();
            return;
        } else {
            const QString summary = httpStatus > 0
                ? QString("AI connection failed: models HTTP %1 %2 in %3 ms").arg(httpStatus).arg(reason).arg(ms)
                : QString("AI connection failed: %1 in %2 ms").arg(errorText).arg(ms);
            QString detail = summary;
            detail += QString("\nEndpoint: %1").arg(reply->url().toString(QUrl::RemoveUserInfo));
            detail += "\nHint: For OpenAI-compatible providers, Base URL should usually be the host or /v1 prefix.";
            if (!errorText.isEmpty()) {
                detail += QString("\nNetwork error: %1").arg(errorText);
            }
            finishTest(summary, detail);
        }

        delete elapsed;
        reply->deleteLater();
    });
}

void RTSPAnalysisPage::onAiRunAnalysis()
{
    const QString baseUrlText = m_aiBaseUrlInput ? m_aiBaseUrlInput->text().trimmed() : QString();
    const QString apiKey = m_aiApiKeyInput ? m_aiApiKeyInput->text().trimmed() : QString();
    const QString model = m_aiModelInput ? m_aiModelInput->text().trimmed() : QString();
    const QString question = m_aiQuestionInput ? m_aiQuestionInput->toPlainText().trimmed() : QString();
    const int configuredTimeoutMs = m_aiTimeoutInput ? m_aiTimeoutInput->text().toInt() : 15000;
    const int timeoutMs = qMax(60000, configuredTimeoutMs);
    const double temperature = m_aiTemperatureInput ? m_aiTemperatureInput->text().toDouble() : 0.2;

    QUrl baseUrl(baseUrlText);
    if (!baseUrl.isValid() || baseUrl.scheme().isEmpty() || baseUrl.host().isEmpty()) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("AI analysis failed: invalid Base URL");
        }
        if (m_aiResultView) {
            m_aiResultView->setPlainText("Base URL must include scheme and host, for example https://api.example.com/v1");
        }
        return;
    }
    if (apiKey.isEmpty() || model.isEmpty()) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("AI analysis failed: API key and model are required");
        }
        if (m_aiResultView) {
            m_aiResultView->setPlainText("Please fill API Key and Model before running AI Analysis.");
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
    baseUrl.setPath(path + "/chat/completions");
    baseUrl.setQuery(QString());
    baseUrl.setFragment(QString());

    const QJsonDocument contextDoc(buildAiContextSnapshot(false));
    if (m_aiContextPreview) {
        m_aiContextPreview->setPlainText(QString::fromUtf8(contextDoc.toJson(QJsonDocument::Indented)));
    }

    QJsonObject systemMessage;
    systemMessage["role"] = "system";
    systemMessage["content"] =
        "You are an RTSP diagnostics assistant. Use only the supplied diagnostic context. "
        "Return concise sections: Conclusion, Evidence, Suggested Actions, Limitations.";

    QString userContent = question.isEmpty()
        ? QString("Analyze the current RTSP diagnostic context.")
        : question;
    userContent += "\n\nDiagnostic context JSON:\n";
    userContent += QString::fromUtf8(contextDoc.toJson(QJsonDocument::Compact)).left(12000);

    QJsonObject userMessage;
    userMessage["role"] = "user";
    userMessage["content"] = userContent;

    QJsonObject body;
    body["model"] = model;
    body["messages"] = QJsonArray{systemMessage, userMessage};
    body["temperature"] = temperature;
    body["max_tokens"] = 900;

    QNetworkRequest request(baseUrl);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "RTSPAnalyzer-AI-Analysis/1.0");
    request.setRawHeader("Authorization", QString("Bearer %1").arg(apiKey).toUtf8());

    if (m_aiRunBtn) {
        m_aiRunBtn->setEnabled(false);
        m_aiRunBtn->setText("Running...");
    }
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("Running AI analysis...");
    }
    if (m_aiResultView) {
        m_aiResultView->setPlainText("Waiting for AI response...");
    }

    auto* manager = new QNetworkAccessManager(this);
    auto* elapsed = new QElapsedTimer();
    elapsed->start();
    QNetworkReply* reply = manager->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));

    auto* timeout = new QTimer(reply);
    auto* timedOut = new bool(false);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, reply, [reply, timedOut]() {
        *timedOut = true;
        reply->abort();
    });
    timeout->start(timeoutMs);

    connect(reply, &QNetworkReply::finished, this, [=]() {
        const qint64 ms = elapsed->elapsed();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString reason = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
        const QString errorText = reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
        const QByteArray payload = reply->readAll();

        QString resultText;
        QString summary;
        if (reply->error() == QNetworkReply::NoError && httpStatus >= 200 && httpStatus < 300) {
            const QJsonDocument doc = QJsonDocument::fromJson(payload);
            const QJsonArray choices = doc.object().value("choices").toArray();
            if (!choices.isEmpty()) {
                resultText = choices.first().toObject().value("message").toObject().value("content").toString().trimmed();
            }
            if (resultText.isEmpty()) {
                resultText = QString::fromUtf8(payload).left(8000);
            }
            summary = QString("AI analysis complete: HTTP %1 in %2 ms").arg(httpStatus).arg(ms);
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
        }

        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText(summary);
        }
        if (m_aiResultView) {
            m_aiResultView->setPlainText(resultText);
        }
        if (m_aiRunBtn) {
            m_aiRunBtn->setEnabled(true);
            m_aiRunBtn->setText("Run Analysis");
        }

        delete elapsed;
        delete timedOut;
        reply->deleteLater();
        manager->deleteLater();
    });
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

QJsonObject RTSPAnalysisPage::buildAiContextSnapshot(bool includeSensitive) const
{
    QJsonObject root;
    root["schema_version"] = "ai_context.v1";
    root["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    root["limitations"] = QJsonArray{
        "audio metadata only; no audio decode/playback pipeline",
        "online model invocation disabled by default"
    };

    QJsonObject summary;
    const QString url = m_urlInput ? m_urlInput->text().trimmed() : QString();
    summary["target_url"] = includeSensitive ? url : redactRtspUrl(url);
    summary["status"] = m_statusLabel ? m_statusLabel->text() : "unknown";
    summary["qos_sample_count"] = m_qosSamples.size();
    summary["gop_sample_count"] = m_gopHistory.size();
    root["session_summary"] = summary;

    QJsonArray anomalies;
    const int maxAnomalies = qMin(20, m_anomalySnapshots.size());
    for (int i = qMax(0, m_anomalySnapshots.size() - maxAnomalies); i < m_anomalySnapshots.size(); ++i) {
        anomalies.append(m_anomalySnapshots.at(i));
    }
    root["evidence"] = QJsonObject{
        {"anomalies", anomalies},
        {"signaling_shadow_excerpt", m_signalingShadowLog.left(4000)}
    };
    return root;
}

void RTSPAnalysisPage::onAiCopyContext()
{
    const QJsonDocument doc(buildAiContextSnapshot(false));
    if (m_aiContextPreview) {
        m_aiContextPreview->setPlainText(QString::fromUtf8(doc.toJson(QJsonDocument::Indented)));
    }
    QGuiApplication::clipboard()->setText(QString::fromUtf8(doc.toJson(QJsonDocument::Indented)));
}

void RTSPAnalysisPage::onAiCopyResult()
{
    if (!m_aiResultView) {
        return;
    }
    const QString text = m_aiResultView->toPlainText();
    if (text.trimmed().isEmpty()) {
        if (m_aiStatusLabel) {
            m_aiStatusLabel->setText("No AI answer to copy");
        }
        return;
    }
    QGuiApplication::clipboard()->setText(text);
    if (m_aiStatusLabel) {
        m_aiStatusLabel->setText("AI answer copied to clipboard");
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
