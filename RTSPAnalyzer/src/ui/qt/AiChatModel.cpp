#include "AiChatModel.h"

namespace nccs {

namespace {
constexpr const char* kThinkingSentinel = "AI is thinking...";
} // namespace

AiChatModel::AiChatModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int AiChatModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return m_messages.size();
}

QVariant AiChatModel::data(const QModelIndex& idx, int role) const
{
    if (!idx.isValid()) {
        return QVariant();
    }
    const int row = idx.row();
    if (row < 0 || row >= m_messages.size()) {
        return QVariant();
    }

    const QVariantMap msg = m_messages.at(row).toMap();

    switch (role) {
    case RoleType:
        return msg.value(QStringLiteral("role")).toString();
    case RoleContent:
        return msg.value(QStringLiteral("content")).toString();
    case RoleTimestamp:
        return msg.value(QStringLiteral("timestamp")).toString();
    case RoleMetadata:
        return msg.value(QStringLiteral("metadata")).toMap();
    case RoleIsThinking:
        return msg.value(QStringLiteral("content")).toString()
            == QLatin1String(kThinkingSentinel);
    case Qt::DisplayRole:
        // Fallback: plain text content, useful for default item views.
        return msg.value(QStringLiteral("content")).toString();
    default:
        break;
    }

    return QVariant();
}

QHash<int, QByteArray> AiChatModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(RoleType,       "role");
    roles.insert(RoleContent,    "content");
    roles.insert(RoleTimestamp,  "timestamp");
    roles.insert(RoleMetadata,   "metadata");
    roles.insert(RoleIsThinking, "isThinking");
    return roles;
}

void AiChatModel::setMessages(const QVariantList& messages)
{
    beginResetModel();
    m_messages = messages;
    endResetModel();
}

void AiChatModel::appendMessage(const QVariantMap& message)
{
    const int row = m_messages.size();
    beginInsertRows(QModelIndex(), row, row);
    m_messages.append(message);
    endInsertRows();
}

void AiChatModel::removeAt(int row)
{
    if (row < 0 || row >= m_messages.size()) {
        return;
    }
    beginRemoveRows(QModelIndex(), row, row);
    m_messages.removeAt(row);
    endRemoveRows();
}

void AiChatModel::clear()
{
    if (m_messages.isEmpty()) {
        return;
    }
    beginResetModel();
    m_messages.clear();
    endResetModel();
}

QVariantList AiChatModel::toVariantList() const
{
    return m_messages;
}

} // namespace nccs
