#include "LocalAiChatServer.h"

#include "RTSPAnalysisPage.h"
#include "ui/qt/AiAnalysisOrchestrator.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QEventLoop>
#include <QCoreApplication>
#include <QFuture>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QMetaObject>
#include <QThread>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QUuid>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>
#include <cstring>
#include <type_traits>

namespace nccs {

namespace {

constexpr qsizetype kMaxHttpRequestBytes = 1024 * 1024;

QString escapeHtml(const QString& text)
{
    return text.toHtmlEscaped().replace("\n", "<br>");
}

QString renderInlineMarkdown(QString text)
{
    text.replace("&", "&amp;");
    text.replace("<", "&lt;");
    text.replace(">", "&gt;");

    static const QRegularExpression boldRx(R"(\*\*(.+?)\*\*)");
    static const QRegularExpression italicRx(R"(\*(.+?)\*)");
    static const QRegularExpression codeRx(R"(`([^`]+)`)"); // intentional small inline formatting helper
    text.replace(codeRx, "<code>$1</code>");
    text.replace(boldRx, "<strong>$1</strong>");
    text.replace(italicRx, "<em>$1</em>");
    return text;
}

QString renderMarkdownWithHtmlBlocks(const QString& markdown)
{
    QString out;
    const QStringList lines = markdown.split('\n');
    bool inList = false;
    bool inOrderedList = false;
    bool inCode = false;
    bool inTable = false;
    bool tableHeaderDone = false;

    auto closeList = [&]() {
        if (inList) {
            out += "</ul>";
            inList = false;
        }
        if (inOrderedList) {
            out += "</ol>";
            inOrderedList = false;
        }
    };
    auto closeTable = [&]() {
        if (inTable) {
            out += "</tbody></table>";
            inTable = false;
            tableHeaderDone = false;
        }
    };

    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();

        if (line.startsWith("```")) {
            closeList();
            closeTable();
            if (inCode) {
                out += "</code></pre>";
                inCode = false;
            } else {
                out += "<pre style='background:#0f172a;color:#e2e8f0;padding:12px;border-radius:12px;overflow:auto;'><code>";
                inCode = true;
            }
            continue;
        }
        if (inCode) {
            out += rawLine.toHtmlEscaped() + "\n";
            continue;
        }

        if (line.isEmpty()) {
            closeList();
            closeTable();
            out += "<div style='height:8px;'></div>";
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
                out += "<table style='width:100%;border-collapse:collapse;margin:8px 0;border:1px solid #CBD5E1;border-radius:10px;overflow:hidden;'>";
                out += "<tbody>";
                inTable = true;
            }
            out += "<tr>";
            for (const QString& cell : cells) {
                out += "<td style='border:1px solid #CBD5E1;padding:6px 8px;vertical-align:top;'>";
                out += renderInlineMarkdown(cell.trimmed());
                out += "</td>";
            }
            out += "</tr>";
            continue;
        }

        closeTable();

        if (line.startsWith("### ")) {
            closeList();
            out += "<h3 style='margin:10px 0 6px 0;font-size:15px;'>" + renderInlineMarkdown(line.mid(4)) + "</h3>";
            continue;
        }
        if (line.startsWith("## ")) {
            closeList();
            out += "<h2 style='margin:12px 0 8px 0;font-size:17px;'>" + renderInlineMarkdown(line.mid(3)) + "</h2>";
            continue;
        }
        if (line.startsWith("# ")) {
            closeList();
            out += "<h1 style='margin:14px 0 8px 0;font-size:19px;'>" + renderInlineMarkdown(line.mid(2)) + "</h1>";
            continue;
        }
        if (line == "---" || line == "***") {
            closeList();
            out += "<hr style='border:none;border-top:1px solid #E2E8F0;margin:12px 0;'>";
            continue;
        }
        if (line.startsWith("- ") || line.startsWith("* ")) {
            if (inOrderedList) {
                out += "</ol>";
                inOrderedList = false;
            }
            if (!inList) {
                out += "<ul style='margin:6px 0 6px 20px;padding:0;'>";
                inList = true;
            }
            out += "<li style='margin:4px 0;'>" + renderInlineMarkdown(line.mid(2)) + "</li>";
            continue;
        }
        {
            static const QRegularExpression orderedListRx(R"(^(\d+)\.\s+)");
            const auto match = orderedListRx.match(rawLine);
            if (match.hasMatch()) {
                if (inList) {
                    out += "</ul>";
                    inList = false;
                }
                if (!inOrderedList) {
                    out += "<ol style='margin:6px 0 6px 20px;padding:0;'>";
                    inOrderedList = true;
                }
                out += "<li style='margin:4px 0;'>" + renderInlineMarkdown(rawLine.mid(match.capturedLength())) + "</li>";
                continue;
            }
        }

        closeList();
        out += "<p style='margin:6px 0;line-height:1.62;'>" + renderInlineMarkdown(rawLine) + "</p>";
    }

    if (inCode) {
        out += "</code></pre>";
    }
    closeList();
    closeTable();
    return out;
}

QString chatBubbleHtml(const QVariantMap& message)
{
    const QString role = message.value("role").toString();
    const QString content = message.value("content").toString();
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
        "<div style='background:%6;border:1px solid %7;border-radius:%8;padding:12px 14px;line-height:1.55;color:#0F172A;'>%9</div>"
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
        .arg(renderMarkdownWithHtmlBlocks(content));
}

QString buildIndexPage(int port)
{
    QFile file(":/qml/local_ai_chat_index.html");
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QStringLiteral("<html><body><p>Failed to load AI chat template.</p></body></html>");
    }
    const QString html = QString::fromUtf8(file.readAll());
    return html.arg(port);
}


} // namespace

LocalAiChatServer::LocalAiChatServer(RTSPAnalysisPage* page, QObject* parent)
    : QObject(parent), m_page(page), m_server(new QTcpServer(this))
{
    connect(m_server, &QTcpServer::newConnection, this, &LocalAiChatServer::onNewConnection, Qt::DirectConnection);
}

LocalAiChatServer::~LocalAiChatServer()
{
    stop();
}

void LocalAiChatServer::onNewConnection()
{
    if (!m_server) {
        return;
    }

    while (m_server->hasPendingConnections()) {
        QTcpSocket* socket = m_server->nextPendingConnection();
        if (!socket) {
            continue;
        }
        handleClient(socket);
    }
}

bool LocalAiChatServer::start(quint16 preferredPort)
{
    if (m_server->isListening()) {
        return true;
    }
    const quint16 portsToTry[] = { preferredPort, quint16(preferredPort + 1), quint16(preferredPort + 2) };
    for (quint16 port : portsToTry) {
        if (m_server->listen(QHostAddress::LocalHost, port)) {
            m_port = port;
            return true;
        }
    }
    return false;
}

void LocalAiChatServer::stop()
{
    if (m_server->isListening()) {
        m_server->close();
    }
    QList<QFuture<void>> futures;
    {
        QMutexLocker locker(&m_chatJobsMutex);
        for (const ChatJob& job : std::as_const(m_chatJobs)) {
            futures.append(job.future);
        }
    }
    for (QFuture<void>& future : futures) {
        if (future.isStarted() && !future.isFinished()) {
            while (!future.isFinished()) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
                QThread::msleep(10);
            }
        }
    }
    m_port = 0;
}

bool LocalAiChatServer::isRunning() const
{
    return m_server->isListening();
}

QUrl LocalAiChatServer::baseUrl() const
{
    QUrl url;
    url.setScheme("http");
    url.setHost("127.0.0.1");
    url.setPort(m_port);
    return url;
}

void LocalAiChatServer::onWorkerStarted()
{
    m_workerReady = true;
}

void LocalAiChatServer::onWorkerFinished()
{
    m_workerReady = false;
}

namespace {

template <typename Func>
auto invokeOnPageBlocking(RTSPAnalysisPage* page, Func&& func)
    -> std::invoke_result_t<Func>
{
    using Result = std::invoke_result_t<Func>;
    if (!page) {
        if constexpr (std::is_void_v<Result>) {
            return;
        } else {
            return Result{};
        }
    }
    if (page->thread() == QThread::currentThread()) {
        if constexpr (std::is_void_v<Result>) {
            func();
            return;
        } else {
            return func();
        }
    }
    if constexpr (std::is_void_v<Result>) {
        QMetaObject::invokeMethod(page, [&]() {
            func();
        }, Qt::BlockingQueuedConnection);
    } else {
        Result result{};
        QMetaObject::invokeMethod(page, [&]() {
            result = func();
        }, Qt::BlockingQueuedConnection);
        return result;
    }
}

} // namespace

QString LocalAiChatServer::buildBrowserHistorySummary(const QJsonArray& messages, int maxTurns) const
{
    QStringList lines;
    int appended = 0;
    for (int i = messages.size() - 1; i >= 0 && appended < maxTurns; --i) {
        const QJsonObject msg = messages.at(i).toObject();
        const QString role = msg.value("role").toString().trimmed();
        QString content = msg.value("content").toString().trimmed();
        if (role.isEmpty() || content.isEmpty()) {
            continue;
        }
        if (content == "AI is thinking...") {
            continue;
        }
        content = content.left(320).replace('\n', ' ');
        lines << QString("%1: %2").arg(role, content);
        ++appended;
    }
    lines.removeDuplicates();
    lines.removeAll(QString());
    std::reverse(lines.begin(), lines.end());
    return lines.join("\n");
}

bool LocalAiChatServer::fetchRuntimeConfig(AiRuntimeConfig* config, QJsonObject* contextSnapshot) const
{
    if (!config || !m_page) {
        return false;
    }
    const auto runtime = invokeOnPageBlocking(m_page, [this]() {
        AiRuntimeConfig runtimeConfig;
        const QString baseUrlText = m_page->m_aiBaseUrlInput ? m_page->m_aiBaseUrlInput->text().trimmed() : QString();
        const QString apiKey = m_page->m_aiApiKeyInput ? m_page->m_aiApiKeyInput->text().trimmed() : QString();
        const QString model = m_page->m_aiModelCombo ? m_page->m_aiModelCombo->currentText().trimmed() : QString();
        const int configuredTimeoutMs = m_page->m_aiTimeoutInput ? m_page->m_aiTimeoutInput->text().toInt() : 15000;
        const double temperature = m_page->m_aiTemperatureInput ? m_page->m_aiTemperatureInput->text().toDouble() : 0.2;
        const int maxTokens = m_page->m_aiMaxTokensInput ? qMax(1024, m_page->m_aiMaxTokensInput->text().toInt()) : 16384;

        QUrl baseUrl(baseUrlText);
        if (!baseUrl.isValid() || baseUrl.scheme().isEmpty() || baseUrl.host().isEmpty()) {
            return runtimeConfig;
        }
        QString path = baseUrl.path();
        if (path.endsWith('/')) {
            path.chop(1);
        }
        if (!path.endsWith("/v1")) {
            path += "/v1";
        }
        runtimeConfig.baseUrl = baseUrl.scheme() + "://" + baseUrl.host() + (baseUrl.port() > 0 ? ":" + QString::number(baseUrl.port()) : QString()) + path;
        runtimeConfig.apiKey = apiKey;
        runtimeConfig.model = model;
        // Align the browser proxy with the main Qt client so slower models do not
        // fail just because the web surface uses a shorter default timeout.
        runtimeConfig.timeoutMs = qMax(60000, configuredTimeoutMs);
        runtimeConfig.temperature = temperature;
        runtimeConfig.maxTokens = maxTokens;
        return runtimeConfig;
    });

    *config = runtime;
    if (config->baseUrl.isEmpty()) {
        return false;
    }

    if (contextSnapshot) {
        *contextSnapshot = invokeOnPageBlocking(m_page, [this]() {
            return m_page->cachedAiContextSnapshot(false);
        });
    }
    return !config->apiKey.isEmpty() && !config->model.isEmpty();
}

QJsonObject LocalAiChatServer::executeToolOnPage(const QString& toolName,
                                                 const QJsonObject& arguments,
                                                 bool includeSensitive,
                                                 QString* error) const
{
    if (!m_page) {
        if (error) {
            *error = "page is unavailable";
        }
        return QJsonObject();
    }
    QString localError;
    const QJsonObject result = invokeOnPageBlocking(m_page, [this, &toolName, &arguments, includeSensitive, &localError]() {
        return m_page->executeLocalAiToolCall(toolName, arguments, includeSensitive, &localError);
    });
    if (error) {
        *error = localError;
    }
    return result;
}

LocalAiChatServer::ChatResult LocalAiChatServer::runChatPipeline(const QJsonObject& requestJson,
                                                                 const AiRuntimeConfig& runtimeConfig,
                                                                 const QJsonObject& contextSnapshot) const
{
    ChatResult result;
    if (runtimeConfig.baseUrl.isEmpty() || runtimeConfig.apiKey.isEmpty() || runtimeConfig.model.isEmpty()) {
        result.httpStatus = 400;
        result.statusText = "Bad Request";
        result.error = "AI provider config is incomplete";
        return result;
    }

    const QString question = requestJson.value("question").toString().trimmed();
    const QString priorHistory = buildBrowserHistorySummary(requestJson.value("history").toArray(), 6);
    const QJsonObject toolCatalog = AiAnalysisOrchestrator::buildToolCatalog(false);
    const QString systemPrompt = AiAnalysisOrchestrator::buildSystemPrompt();
    const QString toolPrompt = AiAnalysisOrchestrator::buildToolSelectionPrompt(question, contextSnapshot);
    QString scopedQuestion = question;
    if (!priorHistory.isEmpty()) {
        scopedQuestion += "\n\nRecent browser chat history:\n" + priorHistory;
    }
    scopedQuestion += "\n\n" + toolPrompt;

    const QString userContent = AiAnalysisOrchestrator::buildUserContent(
        scopedQuestion,
        QJsonDocument(contextSnapshot),
        toolCatalog,
        QStringList(),
        AiAnalysisOrchestrator::BudgetConfig());
    const QJsonObject body = AiAnalysisOrchestrator::buildMessageBody(
        runtimeConfig.model,
        runtimeConfig.temperature,
        systemPrompt,
        userContent,
        runtimeConfig.maxTokens);

    QNetworkAccessManager manager;
    QNetworkRequest request(QUrl(runtimeConfig.baseUrl + "/chat/completions"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "RTSPAnalyzer-LocalAiChat/1.0");
    request.setRawHeader("Authorization", QString("Bearer %1").arg(runtimeConfig.apiKey).toUtf8());

    QEventLoop loop;
    const QByteArray requestBody = QJsonDocument(body).toJson(QJsonDocument::Compact);
    QNetworkReply* reply = manager.post(request, requestBody);
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timeout.start(runtimeConfig.timeoutMs);
    loop.exec();

    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString reason = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
    const QByteArray responsePayload = reply->readAll();
    const QString errorText = reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
    const auto networkError = reply->error();
    reply->deleteLater();

    result.httpStatus = httpStatus;
    result.statusText = reason;
    result.endpoint = request.url().toString(QUrl::RemoveUserInfo);

    if (networkError != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
        if (networkError == QNetworkReply::OperationCanceledError) {
            result.timedOut = true;
            result.error = QString("AI request timed out after %1 ms").arg(runtimeConfig.timeoutMs);
        } else {
            result.error = errorText.isEmpty()
                ? QString("HTTP %1 %2").arg(httpStatus).arg(reason)
                : errorText;
        }
        return result;
    }

    result.answer = AiAnalysisOrchestrator::extractCompletionText(responsePayload).trimmed();
    result.providerReason = AiAnalysisOrchestrator::extractFinishReason(responsePayload);

    QJsonArray toolCalls;
    bool finalFlag = true;
    QString toolReason;
    if (AiAnalysisOrchestrator::parseToolRequest(result.answer, &toolCalls, &finalFlag, &toolReason) && !toolCalls.isEmpty() && !finalFlag) {
        QStringList notes;
        for (const QJsonValue& callValue : toolCalls) {
            const QJsonObject callObj = callValue.toObject();
            const QString toolName = callObj.value("tool_name").toString().trimmed();
            const QJsonObject args = callObj.value("arguments").toObject();
            QString toolError;
            const QJsonObject toolResult = executeToolOnPage(toolName, args, false, &toolError);
            const QJsonObject envelope = AiAnalysisOrchestrator::normalizeToolEnvelope(
                toolName,
                args,
                toolResult,
                toolError,
                args.value("reason").toString().trimmed(),
                false);
            notes << QString::fromUtf8(QJsonDocument(envelope).toJson(QJsonDocument::Compact));
        }
        result.toolTrace = notes;
        result.answer = result.answer.isEmpty()
            ? QString("Tool request issued. Review returned tool notes and retry with a narrower question.")
            : result.answer;
    }

    result.ok = true;
    return result;
}

QByteArray LocalAiChatServer::parseBodyForPath(const QByteArray& request,
                                               QByteArray* method,
                                               QByteArray* path,
                                               QByteArray* query) const
{
    const int firstLineEnd = request.indexOf("\r\n");
    const QByteArray firstLine = firstLineEnd > 0 ? request.left(firstLineEnd) : QByteArray();
    const QList<QByteArray> parts = firstLine.split(' ');
    if (method) {
        *method = parts.size() > 0 ? parts.at(0) : QByteArrayLiteral("GET");
    }
    if (path) {
        QByteArray rawPath = parts.size() > 1 ? parts.at(1) : QByteArrayLiteral("/");
        const int queryIndex = rawPath.indexOf('?');
        if (queryIndex >= 0) {
            if (query) {
                *query = rawPath.mid(queryIndex + 1);
            }
            rawPath = rawPath.left(queryIndex);
        } else if (query) {
            query->clear();
        }
        *path = rawPath.isEmpty() ? QByteArrayLiteral("/") : rawPath;
    }
    const int headerEnd = request.indexOf("\r\n\r\n");
    return headerEnd >= 0 ? request.mid(headerEnd + 4) : QByteArray();
}

QString LocalAiChatServer::createChatJob(const QJsonObject& requestJson,
                                         const AiRuntimeConfig& runtimeConfig,
                                         const QJsonObject& contextSnapshot,
                                         const QString& question)
{
    const QString jobId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    ChatJob job;
    job.id = jobId;
    job.question = question;
    job.createdAt = QDateTime::currentDateTimeUtc();
    job.updatedAt = job.createdAt;

    {
        QMutexLocker locker(&m_chatJobsMutex);
        m_chatJobs.insert(jobId, job);
    }

    QFuture<void> future = QtConcurrent::run([this, jobId, requestJson, runtimeConfig, contextSnapshot]() {
        ChatResult chat = runChatPipeline(requestJson, runtimeConfig, contextSnapshot);

        if (m_page && m_page->m_isShuttingDown) {
            QMutexLocker locker(&m_chatJobsMutex);
            auto it = m_chatJobs.find(jobId);
            if (it != m_chatJobs.end()) {
                it->result = chat;
                it->done = true;
                it->updatedAt = QDateTime::currentDateTimeUtc();
            }
            return;
        }

        if (m_page && chat.ok) {
            invokeOnPageBlocking(m_page, [this, &chat]() {
                m_page->appendAiChatMessage("assistant", chat.answer.isEmpty() ? QStringLiteral("(empty)") : chat.answer, true);
            });
        } else if (m_page && !chat.ok) {
            invokeOnPageBlocking(m_page, [this, &chat]() {
                m_page->appendAiChatMessage("assistant", chat.error.isEmpty() ? QStringLiteral("AI request failed") : chat.error, true);
            });
        }

        QMutexLocker locker(&m_chatJobsMutex);
        auto it = m_chatJobs.find(jobId);
        if (it != m_chatJobs.end()) {
            it->result = chat;
            it->done = true;
            it->updatedAt = QDateTime::currentDateTimeUtc();
        }
    });

    {
        QMutexLocker locker(&m_chatJobsMutex);
        auto it = m_chatJobs.find(jobId);
        if (it != m_chatJobs.end()) {
            it->future = future;
        }
    }
    return jobId;
}

QJsonObject LocalAiChatServer::chatJobStatus(const QString& jobId) const
{
    QMutexLocker locker(&m_chatJobsMutex);
    const auto it = m_chatJobs.constFind(jobId);
    if (it == m_chatJobs.constEnd()) {
        return QJsonObject{{"ok", false}, {"error", "job not found"}};
    }

    QJsonObject response;
    response["ok"] = true;
    response["job_id"] = it->id;
    response["pending"] = !it->done;
    response["created_at"] = it->createdAt.toString(Qt::ISODateWithMs);
    response["updated_at"] = it->updatedAt.toString(Qt::ISODateWithMs);
    if (it->done) {
        const ChatResult& chat = it->result;
        response["chat_ok"] = chat.ok;
        response["http_status"] = chat.httpStatus;
        response["status_text"] = chat.statusText;
        response["answer"] = chat.answer;
        response["error"] = chat.error;
        response["provider_reason"] = chat.providerReason;
        response["endpoint"] = chat.endpoint;
        response["timed_out"] = chat.timedOut;
        response["tool_trace"] = chat.toolTrace.isEmpty() ? QJsonArray() : QJsonArray::fromStringList(chat.toolTrace);
    }
    return response;
}

QByteArray LocalAiChatServer::buildHtmlPage() const
{
    return buildIndexPage(m_port).toUtf8();
}

QByteArray LocalAiChatServer::buildResponse(int statusCode,
                                            const QByteArray& statusText,
                                            const QByteArray& body,
                                            const QByteArray& contentType)
{
    QByteArray header;
    header += "HTTP/1.1 " + QByteArray::number(statusCode) + " " + statusText + "\r\n";
    header += "Content-Type: " + contentType + "; charset=utf-8\r\n";
    header += "Cache-Control: no-cache, no-store, must-revalidate\r\n";
    header += "Pragma: no-cache\r\n";
    header += "Expires: 0\r\n";
    header += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    header += "Connection: close\r\n\r\n";
    return header + body;
}

QByteArray LocalAiChatServer::routeRequest(const QByteArray& method,
                                           const QByteArray& path,
                                           const QByteArray& body,
                                           const QByteArray& query,
                                           int* statusCode,
                                           QByteArray* statusText)
{
    if (method == "GET" && (path == "/" || path == "/index.html")) {
        *statusCode = 200;
        *statusText = "OK";
        return buildHtmlPage();
    }
    if (method == "GET" && path == "/health") {
        *statusCode = 200;
        *statusText = "OK";
        return QByteArrayLiteral("ok");
    }
    if (method == "GET" && path == "/api/context") {
        *statusCode = 200;
        *statusText = "OK";
        QJsonObject response;
        const QJsonObject context = m_page ? invokeOnPageBlocking(m_page, [this]() {
            return m_page->cachedAiContextSnapshot(false);
        }) : QJsonObject();
        response["context"] = context;
        response["chat_preview"] = m_page ? invokeOnPageBlocking(m_page, [this]() {
            return m_page->cachedAiContextPreviewText();
        }) : QString();
        response["server"] = QJsonObject{{"running", true}, {"port", int(m_port)}, {"base_url", baseUrl().toString()}};
        return QJsonDocument(response).toJson(QJsonDocument::Compact);
    }
    if (method == "GET" && path == "/api/messages") {
        *statusCode = 200;
        *statusText = "OK";
        QJsonArray jsonMessages;
        if (m_page) {
            const QVariantList chatMessages = invokeOnPageBlocking(m_page, [this]() {
                return m_page->m_aiState.chatMessages;
            });
            for (const QVariant& value : chatMessages) {
                jsonMessages.append(QJsonObject::fromVariantMap(value.toMap()));
            }
        }
        QJsonObject response;
        response["messages"] = jsonMessages;
        return QJsonDocument(response).toJson(QJsonDocument::Compact);
    }
    if (method == "GET" && path == "/api/conversations") {
        *statusCode = 200;
        *statusText = "OK";
        QJsonArray conversations;
        if (m_page) {
            const QVariantList saved = invokeOnPageBlocking(m_page, [this]() {
                return m_page->m_aiState.conversations;
            });
            for (const QVariant& value : saved) {
                conversations.append(QJsonObject::fromVariantMap(value.toMap()));
            }
        }
        QJsonObject response;
        response["conversations"] = conversations;
        response["active_conversation_id"] = m_page ? invokeOnPageBlocking(m_page, [this]() {
            return m_page->m_aiState.activeConversationId;
        }) : QString();
        return QJsonDocument(response).toJson(QJsonDocument::Compact);
    }
    if (method == "GET" && path == "/api/chat/status") {
        *statusCode = 200;
        *statusText = "OK";
        QUrlQuery queryParams(QString::fromUtf8(query));
        const QString jobId = queryParams.queryItemValue("job_id");
        if (jobId.isEmpty()) {
            *statusCode = 400;
            *statusText = "Bad Request";
            return QByteArrayLiteral("{\"ok\":false,\"error\":\"job_id is required\"}");
        }
        const QJsonObject response = chatJobStatus(jobId);
        if (!response.value("ok").toBool()) {
            *statusCode = 404;
            *statusText = "Not Found";
        }
        return QJsonDocument(response).toJson(QJsonDocument::Compact);
    }
    if (method == "POST" && path == "/api/conversations/new") {
        const QJsonObject req = QJsonDocument::fromJson(body).object();
        const QString title = req.value("title").toString();
        if (m_page) {
            invokeOnPageBlocking(m_page, [this, title]() {
                m_page->onAiCreateConversation(title);
            });
        }
        *statusCode = 200;
        *statusText = "OK";
        return QByteArrayLiteral("{\"ok\":true}");
    }
    if (method == "POST" && path == "/api/conversations/select") {
        const QJsonObject req = QJsonDocument::fromJson(body).object();
        const QString conversationId = req.value("conversation_id").toString();
        if (conversationId.isEmpty()) {
            *statusCode = 400;
            *statusText = "Bad Request";
            return QByteArrayLiteral("{\"error\":\"conversation_id is required\"}");
        }
        if (m_page) {
            invokeOnPageBlocking(m_page, [this, conversationId]() {
                for (int row = 0; m_page && m_page->m_aiConversationList && row < m_page->m_aiConversationList->count(); ++row) {
                    const QString rowId = m_page->m_aiConversationList->item(row)->data(Qt::UserRole).toString();
                    if (rowId == conversationId) {
                        m_page->onAiSelectConversation(row);
                        break;
                    }
                }
            });
        }
        *statusCode = 200;
        *statusText = "OK";
        return QByteArrayLiteral("{\"ok\":true}");
    }
    if (method == "POST" && path == "/api/conversations/rename") {
        const QJsonObject req = QJsonDocument::fromJson(body).object();
        const QString conversationId = req.value("conversation_id").toString();
        const QString title = req.value("title").toString();
        if (conversationId.isEmpty() || title.trimmed().isEmpty()) {
            *statusCode = 400;
            *statusText = "Bad Request";
            return QByteArrayLiteral("{\"error\":\"conversation_id and title are required\"}");
        }
        if (m_page) {
            invokeOnPageBlocking(m_page, [this, conversationId, title]() {
                m_page->onAiRenameConversation(conversationId, title);
            });
        }
        *statusCode = 200;
        *statusText = "OK";
        return QByteArrayLiteral("{\"ok\":true}");
    }
    if (method == "POST" && path == "/api/conversations/delete") {
        const QJsonObject req = QJsonDocument::fromJson(body).object();
        const QString conversationId = req.value("conversation_id").toString();
        if (conversationId.isEmpty()) {
            *statusCode = 400;
            *statusText = "Bad Request";
            return QByteArrayLiteral("{\"error\":\"conversation_id is required\"}");
        }
        if (m_page) {
            invokeOnPageBlocking(m_page, [this, conversationId]() {
                if (!m_page || !m_page->m_aiConversationList) {
                    return;
                }
                for (int row = 0; row < m_page->m_aiConversationList->count(); ++row) {
                    const QString rowId = m_page->m_aiConversationList->item(row)->data(Qt::UserRole).toString();
                    if (rowId == conversationId) {
                        m_page->m_aiConversationList->setCurrentRow(row);
                        m_page->onAiDeleteConversation();
                        break;
                    }
                }
            });
        }
        *statusCode = 200;
        *statusText = "OK";
        return QByteArrayLiteral("{\"ok\":true}");
    }
    if (method == "POST" && path == "/api/clear") {
        if (m_page) {
            invokeOnPageBlocking(m_page, [this]() {
                m_page->onAiClearChatHistory();
            });
        }
        *statusCode = 200;
        *statusText = "OK";
        return QByteArrayLiteral("{\"ok\":true}");
    }
    if (method == "POST" && path == "/api/chat") {
        const QJsonObject req = QJsonDocument::fromJson(body).object();
        const QString question = req.value("question").toString().trimmed();
        if (question.isEmpty() || question == "__clear__") {
            *statusCode = 400;
            *statusText = "Bad Request";
            return QByteArrayLiteral("{\"error\":\"question is required\"}");
        }

        AiRuntimeConfig runtimeConfig;
        QJsonObject contextSnapshot;
        if (!fetchRuntimeConfig(&runtimeConfig, &contextSnapshot)) {
            *statusCode = 400;
            *statusText = "Bad Request";
            return QByteArrayLiteral("{\"error\":\"AI provider config is incomplete\"}");
        }

        if (m_page) {
            QMetaObject::invokeMethod(m_page, [this, question]() {
                if (m_page && m_page->m_aiStatusLabel) {
                    m_page->m_aiStatusLabel->setText(QString("Web chat received: %1").arg(question.left(80)));
                }
            }, Qt::QueuedConnection);
        }

        if (m_page) {
            invokeOnPageBlocking(m_page, [this, question]() {
                m_page->appendAiChatMessage("user", question);
            });
        }

        const QString jobId = createChatJob(req, runtimeConfig, contextSnapshot, question);
        QJsonObject response;
        response["ok"] = true;
        response["pending"] = true;
        response["job_id"] = jobId;
        *statusCode = 202;
        *statusText = "Accepted";
        return QJsonDocument(response).toJson(QJsonDocument::Compact);
    }

    *statusCode = 404;
    *statusText = "Not Found";
    return QByteArrayLiteral("{\"error\":\"not found\"}");
}

void LocalAiChatServer::handleClient(QTcpSocket* socket)
{
    if (!socket) {
        return;
    }
    if (socket->thread() != m_server->thread()) {
        socket->moveToThread(m_server->thread());
    }
    socket->setParent(nullptr);
    QByteArray request;
    qsizetype expectedBytes = -1;
    QElapsedTimer timer;
    timer.start();
    bool requestTooLarge = false;
    while (timer.elapsed() < 3000) {
        if (!socket->bytesAvailable() && !socket->waitForReadyRead(100)) {
            if (!request.isEmpty() && expectedBytes >= 0 && request.size() >= expectedBytes) {
                break;
            }
            continue;
        }
        request += socket->readAll();
        if (request.size() > kMaxHttpRequestBytes) {
            requestTooLarge = true;
            break;
        }
        const int headerEnd = request.indexOf("\r\n\r\n");
        if (headerEnd >= 0) {
            if (expectedBytes < 0) {
                expectedBytes = headerEnd + 4;
                const QByteArray headers = request.left(headerEnd);
                const QList<QByteArray> lines = headers.split('\n');
                for (QByteArray line : lines) {
                    line = line.trimmed();
                    if (line.toLower().startsWith("content-length:")) {
                        bool ok = false;
                        const qlonglong bodyBytes = line.mid(int(strlen("Content-Length:"))).trimmed().toLongLong(&ok);
                        if (ok && bodyBytes > kMaxHttpRequestBytes) {
                            requestTooLarge = true;
                        } else if (ok && bodyBytes > 0) {
                            expectedBytes += static_cast<qsizetype>(bodyBytes);
                        }
                        break;
                    }
                }
            }
            if (requestTooLarge) {
                break;
            }
            if (request.size() >= expectedBytes) {
                break;
            }
        }
    }
    QByteArray method;
    QByteArray path;
    QByteArray query;
    const QByteArray body = parseBodyForPath(request, &method, &path, &query);

    int statusCode = 200;
    QByteArray statusText = "OK";
    QByteArray responseBody;
    if (requestTooLarge) {
        statusCode = 413;
        statusText = "Payload Too Large";
        responseBody = QByteArrayLiteral("{\"ok\":false,\"error\":\"request payload is too large\"}");
    } else {
        responseBody = routeRequest(method, path, body, query, &statusCode, &statusText);
    }
    const QByteArray contentType = (path.startsWith("/api/") || path == "/health")
        ? QByteArrayLiteral("application/json")
        : QByteArrayLiteral("text/html");
    socket->write(buildResponse(statusCode, statusText, responseBody, contentType));
    socket->flush();
    socket->disconnectFromHost();
    socket->deleteLater();
}

} // namespace nccs
