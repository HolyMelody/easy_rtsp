#pragma once

#include <QStyledItemDelegate>
#include <QPainter>

namespace nccs {

class ColorHintDelegate : public QStyledItemDelegate {
public:
    explicit ColorHintDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        // If selected, use standard selection highlight (white text on blue)
        if (option.state & QStyle::State_Selected) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }

        // Not selected: check for color hint in UserRole
        QVariant colorHint = index.data(Qt::UserRole);
        if (colorHint.isValid() && colorHint.canConvert<QColor>()) {
            QColor color = colorHint.value<QColor>();
            QStyleOptionViewItem opt = option;
            opt.palette.setColor(QPalette::Text, color);
            opt.palette.setColor(QPalette::WindowText, color);
            QStyledItemDelegate::paint(painter, opt, index);
            return;
        }

        QStyledItemDelegate::paint(painter, option, index);
    }
};

} // namespace nccs
