#include "AiAnalysisOrchestrator.h"

#include <QJsonParseError>

namespace nccs {

namespace {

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

QJsonObject buildToolSchema(const QString& type, const QJsonObject& extras = QJsonObject())
{
    QJsonObject schema;
    schema["type"] = type;
    for (auto it = extras.begin(); it != extras.end(); ++it) {
        schema[it.key()] = it.value();
    }
    return schema;
}

} // namespace

QString AiAnalysisOrchestrator::buildSystemPrompt()
{
    return
        "You are an RTSP diagnostics assistant. Use local diagnostic context first. "
        "If you need more detail, return JSON only in the form "
        "{\"tool_calls\":[{\"tool_name\":\"...\",\"arguments\":{...}}],\"final\":false,\"reason\":\"...\"}. "
        "After tool results are provided, you must return a final answer and must not stop at tool_calls-only output. "
        "Your final answer must be natural user-facing text in the user's language; do not expose tool protocol JSON in final output. "
        "When enough evidence is available, return a direct explanation and practical actions. "
        "Reply in the same language as the latest user message. "
        "Prefer a clear, natural style that matches the user's intent; be concise only when it improves readability. "
        "If the answer is long, keep structure compact and avoid repeating evidence blocks. "
        "If the answer still cannot fit, end the partial response with exactly: [CONTINUE]";
}


QJsonObject AiAnalysisOrchestrator::buildToolCatalog(bool includeSensitive)
{
    QJsonArray tools;
    auto addTool = [&tools](const QString& name,
                            const QString& description,
                            const QJsonObject& argumentsSchema,
                            const QStringList& whenToUse) {
        QJsonObject tool;
        tool["name"] = name;
        tool["description"] = description;
        tool["arguments_schema"] = argumentsSchema;
        tool["when_to_use"] = QJsonArray::fromStringList(whenToUse);
        tools.append(tool);
    };

    addTool("deep_analysis_protocol_tree",
            "Return a bounded protocol tree excerpt and discovered protocol list.",
            QJsonObject{
                {"max_lines", buildToolSchema("integer", {{"default", 80}, {"minimum", 1}, {"maximum", 200}})},
                {"include_sensitive", buildToolSchema("boolean", {{"default", false}})},
                {"reason", buildToolSchema("string", {{"required", true}})}
            },
            {"Need the protocol tree path", "Need to inspect transport/protocol nesting", "Need a bounded deep-analysis excerpt"});

    addTool("raw_evidence_bundle",
            "Return a bounded cross-linked raw evidence bundle that ties packet, NALU, event, signaling, and SDP windows together.",
            QJsonObject{
                {"packet_limit", buildToolSchema("integer", {{"default", 24}, {"minimum", 1}, {"maximum", 120}})},
                {"nalu_limit", buildToolSchema("integer", {{"default", 24}, {"minimum", 1}, {"maximum", 120}})},
                {"event_limit", buildToolSchema("integer", {{"default", 24}, {"minimum", 1}, {"maximum", 120}})},
                {"include_sensitive", buildToolSchema("boolean", {{"default", false}})},
                {"reason", buildToolSchema("string", {{"required", true}})}
            },
            {"Need a cross-linked raw evidence bundle", "Need packet/NALU/event correlation", "Need evidence windows without dumping all raw data"});

    addTool("signaling_window",
            "Return a bounded signaling window with optional method/status filters.",
            QJsonObject{
                {"start_offset", buildToolSchema("integer", {{"default", -40}, {"minimum", -2000}, {"maximum", 0}})},
                {"limit", buildToolSchema("integer", {{"default", 40}, {"minimum", 1}, {"maximum", 200}})},
                {"method", buildToolSchema("string", {{"default", ""}})},
                {"status_min", buildToolSchema("integer", {{"default", 0}, {"minimum", 0}, {"maximum", 999}})},
                {"status_max", buildToolSchema("integer", {{"default", 999}, {"minimum", 0}, {"maximum", 999}})},
                {"include_sensitive", buildToolSchema("boolean", {{"default", false}})},
                {"reason", buildToolSchema("string", {{"required", true}})}
            },
            {"Need the raw signaling sequence", "Need method/status timing detail", "Need to inspect RTSP negotiation issues"});

    addTool("packet_window",
            "Return a bounded packet/RTP summary window with optional filters.",
            QJsonObject{
                {"start_offset", buildToolSchema("integer", {{"default", -30}, {"minimum", -5000}, {"maximum", 0}})},
                {"limit", buildToolSchema("integer", {{"default", 30}, {"minimum", 1}, {"maximum", 120}})},
                {"protocol", buildToolSchema("string", {{"default", ""}})},
                {"health_only", buildToolSchema("boolean", {{"default", false}})},
                {"include_sensitive", buildToolSchema("boolean", {{"default", false}})},
                {"reason", buildToolSchema("string", {{"required", true}})}
            },
            {"Need packet-level transport evidence", "Need recent RTP/packet gaps", "Need loss/disorder/critical packet detail"});

    addTool("gop_nalu_window",
            "Return a bounded GOP/NALU sequence with compliance flags and optional payload excerpts.",
            QJsonObject{
                {"start_offset", buildToolSchema("integer", {{"default", -40}, {"minimum", -5000}, {"maximum", 0}})},
                {"limit", buildToolSchema("integer", {{"default", 40}, {"minimum", 1}, {"maximum", 120}})},
                {"include_payload_excerpt", buildToolSchema("boolean", {{"default", false}})},
                {"include_sensitive", buildToolSchema("boolean", {{"default", false}})},
                {"reason", buildToolSchema("string", {{"required", true}})}
            },
            {"Need raw GOP/NALU detail", "Need IDR/SPS/PPS/NALU drift evidence", "Need to inspect codec abnormality"});

    addTool("diagnostic_event_window",
            "Return a bounded diagnostic event window filtered by category, severity, and elapsed time.",
            QJsonObject{
                {"category", buildToolSchema("string", {{"default", "all"}, {"enum", QJsonArray{"rtp", "rtsp", "sdp", "gop", "nalu", "decoder", "probe", "all"}}})},
                {"severity", buildToolSchema("string", {{"default", "all"}, {"enum", QJsonArray{"info", "warning", "error", "critical", "all"}}})},
                {"start_ms", buildToolSchema("integer", {{"default", 0}, {"minimum", 0}})},
                {"end_ms", buildToolSchema("integer", {{"default", 0}, {"minimum", 0}})},
                {"limit", buildToolSchema("integer", {{"default", 80}, {"minimum", 1}, {"maximum", 120}})},
                {"include_raw", buildToolSchema("boolean", {{"default", false}})},
                {"include_sensitive", buildToolSchema("boolean", {{"default", false}})},
                {"reason", buildToolSchema("string", {{"required", true}})}
            },
            {"Need filtered abnormal events", "Need category/severity timeline evidence", "Need anchors before drilling into packet or NALU windows"});

    addTool("assessment_details",
            "Return bounded assessment deductions, matrix rows, and source references.",
            QJsonObject{
                {"max_deductions", buildToolSchema("integer", {{"default", 24}, {"minimum", 1}, {"maximum", 64}})},
                {"max_matrix_rows", buildToolSchema("integer", {{"default", 12}, {"minimum", 1}, {"maximum", 32}})},
                {"include_sensitive", buildToolSchema("boolean", {{"default", false}})},
                {"reason", buildToolSchema("string", {{"required", true}})}
            },
            {"Need the deduction logic behind a score", "Need ownership/source_path detail", "Need to explain why the score moved"});

    addTool("sdp_semantic_diff",
            "Return SDP raw excerpt plus semantic fields and warning-focused diff hints.",
            QJsonObject{
                {"max_lines", buildToolSchema("integer", {{"default", 80}, {"minimum", 1}, {"maximum", 160}})},
                {"include_sensitive", buildToolSchema("boolean", {{"default", false}})},
                {"reason", buildToolSchema("string", {{"required", true}})}
            },
            {"Need SDP raw text", "Need SDP semantic mismatch hints", "Need to compare declared media against live fingerprint"});

    addTool("event_timeline",
            "Return the bounded AI event timeline and warnings.",
            QJsonObject{
                {"max_events", buildToolSchema("integer", {{"default", 20}, {"minimum", 1}, {"maximum", 100}})},
                {"include_sensitive", buildToolSchema("boolean", {{"default", false}})},
                {"reason", buildToolSchema("string", {{"required", true}})}
            },
            {"Need recent state transitions", "Need warnings around the session", "Need to anchor deductions to events"});

    addTool("audio_video_sync_status",
            "Return audio stream metadata, current sync metrics, and historical sync samples.",
            QJsonObject{
                {"sample_limit", buildToolSchema("integer", {{"default", 100}, {"minimum", 10}, {"maximum", 500}})},
                {"include_waveform_stats", buildToolSchema("boolean", {{"default", true}})},
                {"reason", buildToolSchema("string", {{"required", true}})}
            },
            {"Diagnose audio/video sync issues",
             "Check if audio is delayed or ahead of video",
             "Analyze buffer underrun/overflow conditions",
             "Investigate audio dropout or discontinuity"});

    QJsonObject catalog;
    catalog["mode"] = "local_tool_catalog.v1";
    catalog["include_sensitive"] = includeSensitive;
    catalog["bounded"] = true;
    catalog["tools"] = tools;
    return catalog;
}

QVector<AiAnalysisOrchestrator::ToolSuggestion> AiAnalysisOrchestrator::suggestTools(const QString& question, const QJsonObject& contextSnapshot)
{
    Q_UNUSED(contextSnapshot);
    const QString q = question.toLower();
    QVector<ToolSuggestion> suggestions;
    auto push = [&suggestions](const QString& tool, const QString& reason, int priority) {
        suggestions.push_back({tool, reason, priority});
    };

    if (q.contains("sdp") || q.contains("declared") || q.contains("profile") || q.contains("fmtp")) {
        push("sdp_semantic_diff", "Question points to SDP declaration or semantic mismatch", 90);
    }
    if (q.contains("signaling") || q.contains("handshake") || q.contains("setup") || q.contains("describe") || q.contains("play")) {
        push("signaling_window", "Question needs RTSP negotiation evidence", 85);
    }
    if (q.contains("packet") || q.contains("loss") || q.contains("jitter") || q.contains("rtt") || q.contains("transport")) {
        push("packet_window", "Question needs packet/RTP transport evidence", 80);
    }
    if (q.contains("gop") || q.contains("nalu") || q.contains("idr") || q.contains("sps") || q.contains("pps") ||
        q.contains("codec") || q.contains("stability") || q.contains("unstability") || q.contains("unstable")) {
        push("gop_nalu_window", "Question needs video bitstream or GOP stability evidence", 96);
    }
    if (q.contains("diagnostic") || q.contains("abnormal") || q.contains("critical") || q.contains("severity")) {
        push("diagnostic_event_window", "Question needs filtered diagnostic event evidence", 89);
    }
    if (q.contains("raw") || q.contains("evidence") || q.contains("forensic")) {
        push("raw_evidence_bundle", "Question needs correlated raw evidence windows", 95);
    }
    if (q.contains("score") || q.contains("deduction") || q.contains("assessment") || q.contains("why")) {
        push("assessment_details", "Question asks for deterministic deduction reasoning", 92);
    }
    if (q.contains("timeline") || q.contains("warning") || q.contains("event")) {
        push("event_timeline", "Question needs recent state transitions", 70);
    }
    if (q.contains("tree") || q.contains("protocol")) {
        push("deep_analysis_protocol_tree", "Question needs the protocol tree path", 65);
    }
    if (q.contains("audio") || q.contains("sync") || q.contains("desync") ||
        q.contains("delay") || q.contains("lip") || q.contains("async")) {
        push("audio_video_sync_status", "Question involves audio/video synchronization", 88);
    }
    return suggestions;
}

QString AiAnalysisOrchestrator::buildStrategyHint(const QString& question, const QJsonObject& contextSnapshot)
{
    const QJsonObject layers = contextSnapshot.value("context_layers").toObject();
    const bool hasSharedLayer = layers.contains("shared");
    const bool hasViewLayer = layers.contains("views");
    const QVector<ToolSuggestion> suggestions = suggestTools(question, contextSnapshot);
    if (suggestions.isEmpty()) {
        return hasSharedLayer && hasViewLayer
            ? "Start from the shared diagnostics layer and only consult view overlays when the issue is tab-scoped."
            : "Start from the compact AI context and only expand if the summary cannot explain the issue.";
    }
    return QString("Likely tools: %1").arg(suggestions.first().toolName);
}

QString AiAnalysisOrchestrator::buildToolSelectionPrompt(const QString& question, const QJsonObject& contextSnapshot)
{
    const QJsonObject layers = contextSnapshot.value("context_layers").toObject();
    const QJsonObject sharedLayer = layers.value("shared").toObject();
    const QJsonObject viewLayer = layers.value("views").toObject();
    const QVector<ToolSuggestion> suggestions = suggestTools(question, contextSnapshot);
    if (suggestions.isEmpty()) {
        if (!sharedLayer.isEmpty() || !viewLayer.isEmpty()) {
            return "No obvious local tool is required. Use the shared diagnostics layer first, then consult view overlays only for tab-local state.";
        }
        return "No obvious local tool is required. Answer from the compact AI context first, and expand only if needed.";
    }

    QStringList lines;
    lines << "Local expansion candidates:";
    if (!sharedLayer.isEmpty() || !viewLayer.isEmpty()) {
        lines << "Context layering: shared diagnostics are authoritative; view overlays are secondary and tab-scoped.";
    }
    const QString q = question.toLower();
    const bool gopFocused = q.contains("gop") || q.contains("nalu") || q.contains("idr") || q.contains("sps") ||
                            q.contains("pps") || q.contains("codec") || q.contains("stability") ||
                            q.contains("unstable") || q.contains("instability");
    if (gopFocused) {
        lines << "For GOP/bitstream questions, start with gop_nalu_window.";
        lines << "Use diagnostic_event_window only if the user explicitly asks for event timeline, abnormal events, or severity evidence.";
        lines << "Do not answer with tool_calls only after the tool result is available; produce a final answer from the returned evidence.";
    }
    const bool audioSyncFocused = q.contains("audio") || q.contains("sync") || q.contains("desync") ||
                                  q.contains("delay") || q.contains("lip") || q.contains("async");
    if (audioSyncFocused) {
        lines << "For audio/video sync questions, use audio_video_sync_status first to get current metrics and historical trend.";
        lines << "Then correlate with gop_nalu_window (video side) if needed.";
    }
    for (const ToolSuggestion& suggestion : suggestions) {
        lines << QString("- %1: %2").arg(suggestion.toolName, suggestion.reason);
    }
    lines << "Use at most one or two tools first. Keep every call bounded and include a short reason.";
    return lines.join("\n");
}

namespace {

// Drop low-priority optional fields from the context JSON until the compact serialized
// form fits within the byte budget. Keeps the JSON syntactically valid (no mid-string cuts).
QJsonObject pruneContextToBudget(QJsonObject root, int budgetBytes)
{
    static const QStringList kDroppableInOrder = {
        QStringLiteral("raw_evidence_index"),
        QStringLiteral("event_timeline"),
        QStringLiteral("packet_protocol_layer_summary"),
        QStringLiteral("deep_analysis_summary"),
        QStringLiteral("anomaly_snapshots"),
        QStringLiteral("gop_video_diagnostics"),
        QStringLiteral("signaling_shadow_log"),
        QStringLiteral("context_layers"),
    };

    auto sizeOf = [&]() {
        return QJsonDocument(root).toJson(QJsonDocument::Compact).size();
    };

    QStringList dropped;
    for (const QString& key : kDroppableInOrder) {
        if (sizeOf() <= budgetBytes) break;
        if (root.contains(key)) {
            root.remove(key);
            dropped << key;
        }
    }

    if (!dropped.isEmpty()) {
        QJsonObject pruneNote;
        pruneNote["reason"] = "context exceeded byte budget";
        pruneNote["budget_bytes"] = budgetBytes;
        pruneNote["dropped_fields"] = QJsonArray::fromStringList(dropped);
        pruneNote["hint"] = "call raw_evidence_bundle / packet_window / signaling_window / gop_nalu_window / diagnostic_event_window to fetch dropped detail";
        root["pruned_for_budget"] = pruneNote;
    }
    return root;
}

} // namespace

bool AiAnalysisOrchestrator::isReasoningModel(const QString& model)
{
    const QString m = model.toLower();
    return m.contains("reasoner")
        || m.contains("flash")
        || m.contains("r1")
        || m.contains("thinking")
        || m.contains("o1")
        || m.contains("o3")
        || m.contains("o4");
}

QString AiAnalysisOrchestrator::buildUserContent(const QString& question,
                                                 const QJsonDocument& contextDoc,
                                                 const QJsonObject& toolCatalog,
                                                 const QStringList& priorToolNotes,
                                                 const BudgetConfig& budget)
{
    QString userContent = question;

    QJsonObject contextObj = contextDoc.object();
    contextObj = pruneContextToBudget(contextObj, budget.contextBudget);
    const QByteArray contextBytes = QJsonDocument(contextObj).toJson(QJsonDocument::Compact);
    userContent += "\n\nDiagnostic context JSON:\n";
    userContent += QString::fromUtf8(contextBytes);

    const QByteArray catalogBytes = QJsonDocument(toolCatalog).toJson(QJsonDocument::Compact);
    userContent += "\n\nLocal tool catalog JSON:\n";
    if (catalogBytes.size() <= budget.toolCatalogBudget) {
        userContent += QString::fromUtf8(catalogBytes);
    } else {
        userContent += QString::fromUtf8(catalogBytes.left(budget.toolCatalogBudget));
        userContent += "\n/* tool catalog truncated; full set still callable via tool_calls */";
    }

    if (!priorToolNotes.isEmpty()) {
        const QString joined = priorToolNotes.join("\n\n");
        userContent += "\n\nPrior local tool results:\n";
        if (joined.size() <= budget.priorNotesBudget) {
            userContent += joined;
        } else {
            userContent += joined.right(budget.priorNotesBudget);
            userContent += "\n/* older tool results trimmed; recent results preserved */";
        }
    }
    return userContent;
}

QJsonObject AiAnalysisOrchestrator::buildMessageBody(const QString& model,
                                                     double temperature,
                                                     const QString& systemPrompt,
                                                     const QString& userContent,
                                                     int maxTokens)
{
    QJsonArray messages;
    messages.append(QJsonObject{{"role", "system"}, {"content", systemPrompt}});
    messages.append(QJsonObject{{"role", "user"}, {"content", userContent}});

    QJsonObject body;
    body["model"] = model;
    body["messages"] = messages;

    const bool reasoning = isReasoningModel(model);
    // Reasoning models burn the budget on hidden chain-of-thought; double the ceiling so
    // the visible `content` field is not starved.
    const int effectiveMax = reasoning ? qMax(maxTokens, 32768) : qMax(1024, maxTokens);
    body["max_tokens"] = effectiveMax;
    if (!reasoning) {
        body["temperature"] = temperature;
    }
    return body;
}

QString AiAnalysisOrchestrator::extractCompletionText(const QByteArray& payload)
{
    const QJsonDocument doc = QJsonDocument::fromJson(payload);
    const QJsonObject root = doc.object();
    QString text;

    const QJsonArray choices = root.value("choices").toArray();
    if (!choices.isEmpty()) {
        const QJsonObject firstChoice = choices.first().toObject();
        const QJsonObject message = firstChoice.value("message").toObject();
        const QJsonValue contentValue = message.value("content");
        if (contentValue.isString()) {
            text = contentValue.toString().trimmed();
        } else if (contentValue.isArray()) {
            QStringList parts;
            const QJsonArray contentArray = contentValue.toArray();
            for (const QJsonValue& item : contentArray) {
                const QJsonObject obj = item.toObject();
                const QString part = obj.value("text").toString().trimmed();
                if (!part.isEmpty()) {
                    parts << part;
                }
            }
            text = parts.join("\n").trimmed();
        }
        if (text.isEmpty()) {
            text = firstChoice.value("text").toString().trimmed();
        }
    }

    if (text.isEmpty()) {
        text = root.value("output_text").toString().trimmed();
    }
    if (text.isEmpty()) {
        const QJsonArray output = root.value("output").toArray();
        QStringList parts;
        for (const QJsonValue& outputItem : output) {
            const QJsonObject outputObj = outputItem.toObject();
            const QJsonArray content = outputObj.value("content").toArray();
            for (const QJsonValue& contentItem : content) {
                const QJsonObject contentObj = contentItem.toObject();
                const QString part = contentObj.value("text").toString().trimmed();
                if (!part.isEmpty()) {
                    parts << part;
                }
            }
        }
        text = parts.join("\n").trimmed();
    }

    if (text.isEmpty()) {
        text = QString::fromUtf8(payload).left(8000);
    }
    return text;
}

QString AiAnalysisOrchestrator::extractFinishReason(const QByteArray& payload)
{
    const QJsonDocument doc = QJsonDocument::fromJson(payload);
    const QJsonObject root = doc.object();
    const QJsonArray choices = root.value("choices").toArray();
    if (!choices.isEmpty()) {
        return choices.first().toObject().value("finish_reason").toString().trimmed();
    }
    return root.value("finish_reason").toString().trimmed();
}

bool AiAnalysisOrchestrator::responseLikelyTruncated(const QByteArray& payload, const QString& assistantText)
{
    const QString finishReason = extractFinishReason(payload).toLower();
    if (finishReason == "length" || finishReason == "max_tokens") {
        return true;
    }

    const QString trimmed = assistantText.trimmed();
    if (trimmed.endsWith("[CONTINUE]")) {
        return true;
    }
    if (trimmed.isEmpty()) {
        return false;
    }

    const QChar tail = trimmed.back();
    if (tail.isLetterOrNumber() || tail == ',' || tail == ':' || tail == ';' || tail == '-') {
        return true;
    }
    return false;
}

bool AiAnalysisOrchestrator::extractToolRequestFromPayload(const QByteArray& payload,
                                                            QJsonArray* toolCalls,
                                                            bool* finalFlag,
                                                            QString* reason)
{
    const QString text = extractCompletionText(payload);
    return parseToolRequest(text, toolCalls, finalFlag, reason);
}

bool AiAnalysisOrchestrator::parseToolRequest(const QString& assistantText,
                                              QJsonArray* toolCalls,
                                              bool* finalFlag,
                                              QString* reason)
{
    bool ok = false;
    const QJsonObject obj = extractJsonObjectFromText(assistantText, &ok);
    if (!ok) {
        if (toolCalls) {
            *toolCalls = QJsonArray();
        }
        if (finalFlag) {
            *finalFlag = true;
        }
        if (reason) {
            reason->clear();
        }
        return false;
    }
    if (toolCalls) {
        *toolCalls = obj.value("tool_calls").toArray();
    }
    if (finalFlag) {
        *finalFlag = obj.value("final").toBool(true);
    }
    if (reason) {
        *reason = obj.value("reason").toString().trimmed();
    }
    return true;
}

QJsonObject AiAnalysisOrchestrator::normalizeToolEnvelope(const QString& toolName,
                                                           const QJsonObject& arguments,
                                                           const QJsonObject& result,
                                                           const QString& error,
                                                           const QString& reason,
                                                           bool includeSensitive)
{
    QJsonObject envelope;
    envelope["tool_name"] = toolName;
    envelope["arguments"] = arguments;
    envelope["reason"] = reason.left(300);
    envelope["include_sensitive"] = includeSensitive;
    envelope["status"] = error.isEmpty() ? "ok" : "error";
    if (!error.isEmpty()) {
        envelope["error"] = error;
    } else {
        envelope["result"] = result;
    }
    return envelope;
}

} // namespace nccs
