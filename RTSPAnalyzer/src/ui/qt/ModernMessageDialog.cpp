#include "ui/qt/ModernMessageDialog.h"
#include <QMessageBox>

namespace nccs {

bool ModernMessageDialog::showQuestion(QWidget* parent, const QString& title, const QString& message)
{
    return QMessageBox::question(parent, title, message, QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes;
}

void ModernMessageDialog::showError(QWidget* parent, const QString& title, const QString& message)
{
    QMessageBox::critical(parent, title, message);
}

void ModernMessageDialog::showWarning(QWidget* parent, const QString& title, const QString& message)
{
    QMessageBox::warning(parent, title, message);
}

void ModernMessageDialog::showInfo(QWidget* parent, const QString& title, const QString& message)
{
    QMessageBox::information(parent, title, message);
}

} // namespace nccs
