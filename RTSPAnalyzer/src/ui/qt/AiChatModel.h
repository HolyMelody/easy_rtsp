#pragma once

#include <QAbstractListModel>
#include <QVariantList>
#include <QVariantMap>
#include <QHash>
#include <QByteArray>

namespace nccs {

/**
 * @brief List model backing the AI chat transcript.
 *
 * Each row is a QVariantMap with the canonical message shape
 * documented in the project chat contract:
 *   - role        : QString ("user" | "assistant" | "system")
 *   - content     : QString (raw text, may contain markdown / newlines)
 *   - timestamp   : QString (ISO-8601)
 *   - metadata    : QVariantMap (optional; see card_type variants)
 *
 * Use the custom roles (RoleType .. RoleIsThinking) when binding
 * from a delegate or QML view.
 */
class AiChatModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        RoleType = Qt::UserRole + 1, // QString  "user" | "assistant" | "system"
        RoleContent,                 // QString
        RoleTimestamp,               // QString (ISO-8601)
        RoleMetadata,                // QVariantMap
        RoleIsThinking               // bool (content == "AI is thinking...")
    };

    explicit AiChatModel(QObject* parent = nullptr);

    // QAbstractListModel
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& idx, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Bulk / mutation API
    void setMessages(const QVariantList& messages);
    void appendMessage(const QVariantMap& message);
    void removeAt(int row);
    void clear();

    QVariantList toVariantList() const;

private:
    QVariantList m_messages;
};

} // namespace nccs
