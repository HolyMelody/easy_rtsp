#pragma once

#include <QString>
#include <QWidget>

namespace nccs {

class ModernMessageDialog
{
public:
    static bool showQuestion(QWidget* parent, const QString& title, const QString& message);
    static void showError(QWidget* parent, const QString& title, const QString& message);
    static void showWarning(QWidget* parent, const QString& title, const QString& message);
    static void showInfo(QWidget* parent, const QString& title, const QString& message);
};

} // namespace nccs
