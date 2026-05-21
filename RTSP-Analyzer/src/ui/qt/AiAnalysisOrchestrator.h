#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace nccs {

class AiAnalysisOrchestrator
{
public:
    struct ToolSuggestion {
        QString toolName;
        QString reason;
        int priority = 0;
    };

    static QString buildSystemPrompt();
    static QJsonObject buildToolCatalog(bool includeSensitive);
    static QVector<ToolSuggestion> suggestTools(const QString& question, const QJsonObject& contextSnapshot);
    static QString buildStrategyHint(const QString& question, const QJsonObject& contextSnapshot);
    static QString buildToolSelectionPrompt(const QString& question, const QJsonObject& contextSnapshot);
    static QString buildUserContent(const QString& question,
                                    const QJsonDocument& contextDoc,
                                    const QJsonObject& toolCatalog,
                                    const QStringList& priorToolNotes);
    static QJsonObject buildMessageBody(const QString& model,
                                        double temperature,
                                        const QString& systemPrompt,
                                        const QString& userContent);
    static QString extractCompletionText(const QByteArray& payload);
    static QString extractFinishReason(const QByteArray& payload);
    static bool responseLikelyTruncated(const QByteArray& payload, const QString& assistantText);
    static bool extractToolRequestFromPayload(const QByteArray& payload,
                                              QJsonArray* toolCalls,
                                              bool* finalFlag,
                                              QString* reason = nullptr);
    static bool parseToolRequest(const QString& assistantText,
                                 QJsonArray* toolCalls,
                                 bool* finalFlag,
                                 QString* reason = nullptr);
    static QJsonObject normalizeToolEnvelope(const QString& toolName,
                                             const QJsonObject& arguments,
                                             const QJsonObject& result,
                                             const QString& error,
                                             const QString& reason,
                                             bool includeSensitive);
};

} // namespace nccs
