// RTSPAnalysisPage_Events.cpp - Event handling and styling
// Part of RTSPAnalysisPage decomposition (800-line rule compliance)
#include "RTSPAnalysisPage.h"
#include "ui/qt/AiChatDelegate.h"
#include <QClipboard>
#include <QCoreApplication>
#include <QDebug>
#include <QLayout>
#include <QListView>
#include <QResizeEvent>
#include <QTimer>

namespace nccs {

bool RTSPAnalysisPage::eventFilter(QObject* watched, QEvent* event)
{
    // Chat viewport resize → invalidate delegate's per-row layout cache so
    // wrapped markdown re-measures at the new width.
    if (m_aiChatListView && m_aiChatDelegate
        && watched == m_aiChatListView->viewport()
        && event->type() == QEvent::Resize) {
        const int width = m_aiChatListView->viewport()->width();
        const int cachedWidth = m_aiChatListView->property("aiViewportWidth").toInt();
        if (width != cachedWidth) {
            m_aiChatListView->setProperty("aiViewportWidth", width);
            m_aiChatDelegate->invalidateCache();
            m_aiChatListView->doItemsLayout();
        }
    }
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
    beginShutdown();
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

    // Pause all UI update timers to save CPU when minimized/hidden
    if (m_uiRefreshTimer) m_uiRefreshTimer->stop();
    if (m_naluBatchTimer) m_naluBatchTimer->stop();
    if (m_refreshCountdownTimer) m_refreshCountdownTimer->stop();
    if (m_periodicUpdateTimer) m_periodicUpdateTimer->stop();
    if (m_logFileTailer) m_logFileTailer->stop();

    // Pause video rendering
    if (m_videoWidget) m_videoWidget->setPreviewSuspended(true);
}

void RTSPAnalysisPage::exitSilentMode()
{
    m_silentMode = false;
    qDebug() << "[PERF][SILENT] exit silent mode";

    // Resume all UI update timers
    if (m_uiRefreshTimer) m_uiRefreshTimer->start(100);
    if (m_naluBatchTimer) m_naluBatchTimer->start(200);
    if (m_refreshCountdownTimer) m_refreshCountdownTimer->start(200);
    if (m_periodicUpdateTimer) m_periodicUpdateTimer->start(2000);
    if (m_logFileTailer) m_logFileTailer->start(500);

    // Resume video rendering
    if (m_videoWidget) m_videoWidget->setPreviewSuspended(false);
}

void RTSPAnalysisPage::applyModernStyle()
{
    this->setStyleSheet(R"(
        /* 1. Global & Base window elements */
        QWidget {
            color: #1F2937;
            font-family: "Segoe UI", -apple-system, BlinkMacSystemFont, "Microsoft YaHei", sans-serif;
        }

        /* Group cards styling (Fluent/Apple HIG card layout) */
        QGroupBox {
            font-weight: 700;
            border: 1px solid #E5E7EB;
            border-radius: 12px;
            margin-top: 16px;
            padding-top: 18px;
            background-color: #FFFFFF;
            color: #111827;
            font-size: 13px;
        }
        
        QGroupBox::title {
            subcontrol-origin: margin;
            subcontrol-position: top left;
            padding: 0 12px;
            color: #4B5563;
            font-size: 13px;
        }
        
        /* Premium Tab System (Transparent background, accent underline) */
        QTabWidget::pane {
            border: 1px solid #E5E7EB;
            border-radius: 12px;
            background-color: #FFFFFF;
        }
        
        QTabBar::tab {
            background-color: transparent;
            color: #6B7280;
            padding: 10px 20px;
            border: none;
            font-size: 13px;
            font-weight: 600;
            margin-right: 4px;
        }
        
        QTabBar::tab:selected {
            color: #2563EB;
            border-bottom: 2.5px solid #2563EB;
            font-weight: 700;
        }
        
        QTabBar::tab:hover:!selected {
            color: #374151;
            border-bottom: 2.5px solid #E5E7EB;
        }

        /* Sleek modern style for QTabBar scroll buttons */
        QTabBar QToolButton {
            background-color: #F3F4F6;
            border: 1px solid #E5E7EB;
            border-radius: 4px;
            margin: 2px;
        }

        QTabBar QToolButton:hover {
            background-color: #E5E7EB;
        }
        
        /* Fine splitter lines */
        QSplitter::handle {
            background-color: #E5E7EB;
            width: 1px;
            height: 1px;
        }
        
        QSplitter::handle:hover {
            background-color: #3B82F6;
        }
        
        QLabel {
            color: #374151;
            font-size: 13px;
        }

        /* 2. Control Panel Header styling (Fluent Acrylic concept) */
        QWidget#controlPanel {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
                                        stop:0 #FFFFFF, stop:0.55 #F7FAFF, stop:1 #F3F7FD);
            border-bottom: 1px solid #D9E5F6;
        }

        QLabel#controlCaption {
            color: #52607A;
            font-size: 11px;
            font-weight: 700;
            letter-spacing: 0.8px;
            text-transform: uppercase;
        }

        /* Form Controls (Rounded inputs, vibrant transitions) */
        QLineEdit {
            min-height: 24px;
            padding: 8px 12px;
            border: 1.5px solid #E5E7EB;
            border-radius: 8px;
            background: #FFFFFF;
            color: #1F2937;
            font-size: 13px;
            selection-background-color: #EFF6FF;
            selection-color: #1D4ED8;
        }

        QLineEdit:hover {
            border-color: #CBD5E1;
        }

        QLineEdit:focus {
            border-color: #3B82F6;
            background: #FFFFFF;
        }

        QComboBox {
            min-height: 24px;
            padding: 6px 12px;
            border: 1.5px solid #E5E7EB;
            border-radius: 8px;
            background: #FFFFFF;
            color: #1F2937;
            font-size: 13px;
        }

        QComboBox:hover {
            border-color: #CBD5E1;
        }

        QComboBox:focus {
            border-color: #3B82F6;
        }

        QComboBox::drop-down {
            border: none;
            width: 24px;
        }

        /* Rounded buttons (Minimalist Apple/Material blend) */
        QPushButton {
            min-width: 80px;
            padding: 8px 16px;
            border-radius: 8px;
            border: 1.5px solid #E5E7EB;
            background: #FFFFFF;
            color: #374151;
            font-weight: 600;
            font-size: 13px;
        }

        QPushButton:hover {
            background: #F9FAFB;
            border-color: #D1D5DB;
            color: #111827;
        }

        QPushButton:pressed {
            background: #F3F4F6;
            border-color: #CBD5E1;
        }

        /* Accent start/stop button styling */
        QPushButton#playButton {
            min-width: 100px;
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #2563EB, stop:1 #0F5BD7);
            border: 1px solid #1D4ED8;
            color: #FFFFFF;
        }

        QPushButton#playButton:hover {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #3B82F6, stop:1 #2563EB);
            border-color: #2563EB;
        }

        QPushButton#playButton:pressed {
            background: #1E40AF;
            border-color: #1D4ED8;
        }

        QPushButton#pauseButton {
            min-width: 70px;
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #EF4444, stop:1 #D92D20);
            border: 1px solid #DC2626;
            color: #FFFFFF;
        }

        QPushButton#pauseButton:hover {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #F87171, stop:1 #EF4444);
            border-color: #EF4444;
        }

        QPushButton#pauseButton:pressed {
            background: #B91C1C;
            border-color: #DC2626;
        }

        /* Dynamic Status Badge */
        QLabel#statusBadge {
            padding: 6px 14px;
            border-radius: 14px;
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #EFF6FF, stop:1 #DBEAFE);
            color: #1D4ED8;
            font-weight: 700;
            border: 1px solid #DBEAFE;
            font-size: 12px;
        }

        /* 3. Metric Pills styling */
        QFrame#metricPill {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #FFFFFF, stop:1 #F8FAFC);
            border: 1px solid #D9E2EF;
            border-radius: 14px;
        }

        QFrame#metricPill:hover {
            border-color: #BFDBFE;
            background: #FFFFFF;
        }

        QFrame#metricPill[role="status"] {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #F8FBFF, stop:1 #EEF5FF);
            border-color: #C7DAF7;
        }

        QLabel#metricKey {
            color: #64748B;
            font-size: 11px;
            font-weight: 700;
            letter-spacing: 0.6px;
        }

        QLabel#metricValue {
            color: #111827;
            font-size: 14px;
            font-weight: 800;
        }
        
        /* 4. Elegant Clean Tables (no vertical grids, beautiful striping) */
        QTableWidget {
            background-color: #FFFFFF;
            border: 1px solid #E5E7EB;
            border-radius: 8px;
            gridline-color: #F3F4F6;
            selection-background-color: #EFF6FF;
            selection-color: #1D4ED8;
        }
        
        QTableWidget::item {
            padding: 8px;
            color: #374151;
            font-size: 12px;
        }
        
        QTableWidget::item:selected {
            background-color: #EFF6FF;
            color: #1D4ED8;
            font-weight: 600;
        }
        
        QHeaderView::section {
            background-color: #F9FAFB;
            color: #4B5563;
            padding: 8px 12px;
            border: none;
            border-bottom: 1px solid #E5E7EB;
            font-weight: 700;
            font-size: 12px;
        }
        
        QTableWidget::item:alternate {
            background-color: #FAFAFA;
        }
        
        QTextEdit, QTextBrowser {
            background-color: #FFFFFF;
            border: 1px solid #E5E7EB;
            border-radius: 8px;
            padding: 10px;
            color: #1F2937;
            font-size: 13px;
        }

        QTextEdit:focus, QTextBrowser:focus {
            border-color: #3B82F6;
        }
        
        /* 5. Custom macOS/Fluent overlay scrollbars */
        QScrollBar:vertical {
            border: none;
            background-color: #F3F4F6;
            width: 8px;
            border-radius: 4px;
            margin: 2px;
        }
        
        QScrollBar::handle:vertical {
            background-color: #D1D5DB;
            border-radius: 4px;
            min-height: 20px;
        }
        
        QScrollBar::handle:vertical:hover {
            background-color: #9CA3AF;
        }
        
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            border: none;
            background: none;
            height: 0px;
        }
        
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
            background: none;
        }
        
        QScrollBar:horizontal {
            border: none;
            background-color: #F3F4F6;
            height: 8px;
            border-radius: 4px;
            margin: 2px;
        }
        
        QScrollBar::handle:horizontal {
            background-color: #D1D5DB;
            border-radius: 4px;
            min-width: 20px;
        }
        
        QScrollBar::handle:horizontal:hover {
            background-color: #9CA3AF;
        }
        
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
            border: none;
            background: none;
            width: 0px;
        }
        
        QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
            background: none;
        }
    )");
}

} // namespace nccs
