// RTSPAnalysisPage_Events.cpp - Event handling and styling
// Part of RTSPAnalysisPage decomposition (800-line rule compliance)
#include "RTSPAnalysisPage.h"
#include <QClipboard>
#include <QCoreApplication>
#include <QDebug>
#include <QLayout>
#include <QTimer>

namespace nccs {

bool RTSPAnalysisPage::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
        if (watched == m_aiQuestionInput
            && (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter)
            && !(keyEvent->modifiers() & Qt::ShiftModifier)) {
            onAiRunAnalysis();
            return true;
        }
        if (keyEvent->modifiers() & Qt::ControlModifier) {
            if (watched == m_packetTableView && keyEvent->key() == Qt::Key_C) {
                QModelIndexList rows = m_packetTableView->selectionModel()->selectedRows();
                if (rows.isEmpty()) return false;
                std::sort(rows.begin(), rows.end());
                QStringList text; text << "No.\tTime\tSource\tDestination\tProtocol\tLength\tInfo";
                for (const auto& idx : rows) text << m_expertModel->getRowText(idx.row());
                QGuiApplication::clipboard()->setText(text.join("\n"));
                return true;
            }
            if (watched == m_protocolTree && keyEvent->key() == Qt::Key_C) {
                QList<QTreeWidgetItem*> selected = m_protocolTree->selectedItems();
                if (selected.isEmpty()) return false;

                auto treeItemDepth = [](QTreeWidgetItem* item) -> int {
                    int d = 0; while (item && item->parent()) { ++d; item = item->parent(); } return d;
                };
                auto itemTextLine = [&](QTreeWidgetItem* item) -> QString {
                    return QString(treeItemDepth(item) * 2, ' ') + item->text(0);
                };

                QStringList lines;
                for (auto* it : selected) {
                    if (it) lines << itemTextLine(it);
                }
                QGuiApplication::clipboard()->setText(lines.join("\n"));
                return true;
            }
            QTableWidget* table = qobject_cast<QTableWidget*>(watched);
            if (table && keyEvent->key() == Qt::Key_C) {
                auto items = table->selectedItems(); if (items.isEmpty()) return false;
                QMap<int, QStringList> data; for (auto* it : items) data[it->row()].append(it->text());
                QStringList lines; for (int r : data.keys()) lines << data[r].join("\t");
                QGuiApplication::clipboard()->setText(lines.join("\n"));
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void RTSPAnalysisPage::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::WindowStateChange) {
        bool minimized = windowState() & Qt::WindowMinimized;
        if (minimized && !m_silentMode) {
            enterSilentMode();
        } else if (!minimized && m_silentMode) {
            exitSilentMode();
        }
    }
    QWidget::changeEvent(event);
}

void RTSPAnalysisPage::closeEvent(QCloseEvent* event)
{
    m_isShuttingDown = true;
    setProperty("closing", true);

    if (m_probeReconnectTimer) {
        m_probeReconnectTimer->stop();
    }
    if (m_analyzer) {
        m_analyzer->stopAnalysis();
        if (m_analyzer->isRunning() && !m_analyzer->wait(5000)) {
            qWarning() << "[RTSPAnalysisPage] Analyzer did not stop before close timeout.";
        }
    }
    if (m_tshark && m_tshark->isRunning()) {
        m_tshark->stopCapture();
    }
    if (m_probeClient && m_probeClient->isConnected()) {
        m_probeClient->sendStopCapture();
    }
    if (m_probeClient) {
        m_probeClient->disconnectFromProbe();
    }
    if (m_videoWidget) {
        m_videoWidget->stop();
    }
    if (m_probeClient) {
        disconnect(m_probeClient, nullptr, this, nullptr);
    }
    if (m_tshark) {
        disconnect(m_tshark, nullptr, this, nullptr);
    }
    m_isAnalyzing = false;

    event->accept();
    QWidget::closeEvent(event);
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}

void RTSPAnalysisPage::hideEvent(QHideEvent* event)
{
    if (!m_silentMode && qApp->property("expert.silent.enabled").toBool()) {
        enterSilentMode();
    }
    QWidget::hideEvent(event);
}

void RTSPAnalysisPage::showEvent(QShowEvent* event)
{
    if (m_silentMode) {
        exitSilentMode();
    }
    QWidget::showEvent(event);

    auto stabilizeControlPanel = [this]() {
        if (!m_controlPanel) {
            return;
        }

        m_controlPanel->ensurePolished();
        if (auto* panelLayout = m_controlPanel->layout()) {
            panelLayout->invalidate();
            panelLayout->activate();
        }

        const int targetHeight = qMax(m_controlPanel->minimumSizeHint().height(),
                                      m_controlPanel->sizeHint().height());
        if (targetHeight > 0) {
            m_controlPanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
            m_controlPanel->setMinimumHeight(targetHeight);
        }

        m_controlPanel->updateGeometry();
        if (layout()) {
            layout()->activate();
        }
    };

    stabilizeControlPanel();
    QTimer::singleShot(0, this, stabilizeControlPanel);
    QTimer::singleShot(50, this, stabilizeControlPanel);
}

void RTSPAnalysisPage::enterSilentMode()
{
    m_silentMode = true;
    qDebug() << "[PERF][SILENT] enter silent mode";
}

void RTSPAnalysisPage::exitSilentMode()
{
    m_silentMode = false;
    qDebug() << "[PERF][SILENT] exit silent mode";
}

void RTSPAnalysisPage::applyModernStyle()
{
    this->setStyleSheet(R"(
        QWidget {
            background-color: #F5F5F7;
            font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif;
        }
        
        QGroupBox {
            font-weight: 600;
            border: 1px solid #E5E5E5;
            border-radius: 12px;
            margin-top: 12px;
            padding-top: 16px;
            background-color: #FFFFFF;
            color: #1D1D1F;
            font-size: 14px;
        }
        
        QGroupBox::title {
            subcontrol-origin: margin;
            subcontrol-position: top left;
            padding: 0 12px;
            color: #1D1D1F;
            font-size: 14px;
        }
        
        QTabWidget::pane {
            border: 1px solid #E5E5E5;
            border-radius: 12px;
            background-color: #FFFFFF;
        }
        
        QTabBar::tab {
            background-color: #F5F5F7;
            color: #86868B;
            padding: 12px 20px;
            border-top-left-radius: 8px;
            border-top-right-radius: 8px;
            margin-right: 4px;
            font-size: 13px;
            font-weight: 500;
        }
        
        QTabBar::tab:selected {
            background-color: #FFFFFF;
            color: #007AFF;
            border-bottom: 2px solid #007AFF;
        }
        
        QTabBar::tab:hover:!selected {
            background-color: #E8E8ED;
            color: #1D1D1F;
        }
        
        QSplitter::handle {
            background-color: #E5E5E5;
            width: 1px;
        }
        
        QSplitter::handle:hover {
            background-color: #007AFF;
            width: 2px;
        }
        
        QLabel {
            color: #1D1D1F;
            font-size: 13px;
        }

        QWidget#controlPanel {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                                        stop:0 #F7F8FB, stop:1 #EEF3FA);
            border-bottom: 1px solid #D9E2EF;
        }

        QLabel#controlCaption {
            color: #5B6472;
            font-size: 12px;
            font-weight: 700;
            letter-spacing: 0.3px;
            text-transform: uppercase;
        }

        QLineEdit {
            min-height: 22px;
            padding: 9px 14px;
            border: 1px solid #CBD5E1;
            border-radius: 10px;
            background: #FFFFFF;
            color: #0F172A;
            selection-background-color: #1D4ED8;
        }

        QLineEdit:focus {
            border: 1px solid #2563EB;
            background: #FFFFFF;
        }

        QComboBox {
            min-height: 22px;
            padding: 8px 12px;
            border: 1px solid #CBD5E1;
            border-radius: 10px;
            background: #FFFFFF;
            color: #0F172A;
        }

        QComboBox::drop-down {
            border: none;
            width: 24px;
        }

        QPushButton {
            min-width: 96px;
            padding: 9px 16px;
            border-radius: 10px;
            border: 1px solid #CBD5E1;
            background: #FFFFFF;
            color: #0F172A;
            font-weight: 600;
        }

        QPushButton:hover {
            background: #F8FAFC;
            border-color: #94A3B8;
        }

        QPushButton#playButton {
            min-width: 112px;
            background: #1D4ED8;
            border: 1px solid #1D4ED8;
            color: #FFFFFF;
        }

        QPushButton#playButton:hover {
            background: #1E40AF;
            border-color: #1E40AF;
        }

        QPushButton#pauseButton {
            min-width: 72px;
            background: #E2E8F0;
            border: 1px solid #CBD5E1;
            color: #334155;
        }

        QLabel#statusBadge {
            padding: 7px 12px;
            border-radius: 999px;
            background: #E0F2FE;
            color: #075985;
            font-weight: 700;
        }

        QFrame#metricPill {
            background: rgba(255, 255, 255, 0.9);
            border: 1px solid #D6DEEA;
            border-radius: 10px;
        }

        QLabel#metricKey {
            color: #64748B;
            font-size: 11px;
            font-weight: 700;
        }

        QLabel#metricValue {
            color: #0F172A;
            font-size: 13px;
            font-weight: 700;
        }
        
        QTableWidget {
            background-color: #FFFFFF;
            border: 1px solid #E5E5E5;
            border-radius: 8px;
            gridline-color: #F5F5F7;
            selection-background-color: #007AFF;
            selection-color: #FFFFFF;
        }
        
        QTableWidget::item {
            padding: 8px;
            color: #1D1D1F;
        }
        
        QTableWidget::item:selected {
            background-color: #007AFF;
            color: #FFFFFF;
        }
        
        QHeaderView::section {
            background-color: #F5F5F7;
            color: #1D1D1F;
            padding: 10px 12px;
            border: none;
            border-bottom: 1px solid #E5E5E5;
            border-right: 1px solid #E5E5E5;
            font-weight: 600;
            font-size: 12px;
        }
        
        QTableWidget::item:alternate {
            background-color: #F9F9FA;
        }
        
        QTextEdit {
            background-color: #FFFFFF;
            border: 1px solid #E5E5E5;
            border-radius: 8px;
            padding: 12px;
            color: #1D1D1F;
            font-size: 13px;
        }
        
        QScrollBar:vertical {
            border: none;
            background-color: #F5F5F7;
            width: 10px;
            border-radius: 5px;
        }
        
        QScrollBar::handle:vertical {
            background-color: #C7C7CC;
            border-radius: 5px;
            min-height: 30px;
        }
        
        QScrollBar::handle:vertical:hover {
            background-color: #8E8E93;
        }
        
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            border: none;
            background: none;
        }
        
        QScrollBar:horizontal {
            border: none;
            background-color: #F5F5F7;
            height: 10px;
            border-radius: 5px;
        }
        
        QScrollBar::handle:horizontal {
            background-color: #C7C7CC;
            border-radius: 5px;
            min-width: 30px;
        }
        
        QScrollBar::handle:horizontal:hover {
            background-color: #8E8E93;
        }
        
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
            border: none;
            background: none;
        }
    )");
}

} // namespace nccs
