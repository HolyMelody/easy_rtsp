#include "RTSPAnalysisPage.h"

#include <QAction>
#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSplitter>
#include <QTableView>
#include <QTextEdit>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <functional>

#include "ui/qt/ExpertTableModel.h"
#include "ui/qt/ProtocolPieWidget.h"
#include "ui/qt/UiTheme.h"

namespace nccs {

void RTSPAnalysisPage::setupDeepDiagnosisArea()
{
    m_deepDiagnosisWidget = new QWidget(this);
    auto* mainLayout = new QVBoxLayout(m_deepDiagnosisWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    auto* toolBar = new QWidget(m_deepDiagnosisWidget);
    toolBar->setMinimumHeight(48);
    toolBar->setMaximumHeight(56);
    toolBar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    toolBar->setStyleSheet(theme::deepToolbarStyle());
    auto* toolLayout = new QHBoxLayout(toolBar);
    toolLayout->setContentsMargins(15, 6, 15, 6);
    toolLayout->setSpacing(8);

    m_freezeBtn = new QPushButton("Freeze Window", toolBar);
    m_freezeBtn->setCheckable(true);
    m_freezeBtn->setMinimumWidth(88);
    m_freezeBtn->setMaximumWidth(120);
    m_freezeBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_freezeBtn->setStyleSheet(theme::deepToggleButtonStyle());

    m_autoScrollBtn = new QPushButton("Auto Scroll", toolBar);
    m_autoScrollBtn->setCheckable(true);
    m_autoScrollBtn->setChecked(true);
    m_autoScrollBtn->setMinimumWidth(88);
    m_autoScrollBtn->setMaximumWidth(120);
    m_autoScrollBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_autoScrollBtn->setStyleSheet(m_freezeBtn->styleSheet());

    m_packetCountLabel = new QLabel("Window: 0", toolBar);
    m_packetCountLabel->setStyleSheet(theme::metricLabelStyle("#0078d4"));
    m_packetCountLabel->setMinimumWidth(92);
    m_packetCountLabel->setMaximumWidth(130);

    m_totalGlobalCountLabel = new QLabel("Total: 0", toolBar);
    theme::applyMetricLabelStyle(m_totalGlobalCountLabel, "#2E7D32", "margin-left: 10px;");
    m_totalGlobalCountLabel->setMinimumWidth(88);
    m_totalGlobalCountLabel->setMaximumWidth(130);

    m_batchCountdownLabel = new QLabel("Refresh: -- ms", toolBar);
    m_batchCountdownLabel->setStyleSheet(theme::refreshLabelIdleStyle());
    m_batchCountdownLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    auto* exportBtn = new QPushButton("Export Markdown", toolBar);
    exportBtn->setStyleSheet(theme::deepExportButtonStyle());
    exportBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(exportBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onExportMarkdown);

    toolLayout->addWidget(m_freezeBtn);
    toolLayout->addWidget(m_autoScrollBtn);
    toolLayout->addWidget(m_packetCountLabel);
    toolLayout->addWidget(m_totalGlobalCountLabel);
    toolLayout->addWidget(m_batchCountdownLabel);
    toolLayout->addStretch();
    toolLayout->addWidget(exportBtn);
    mainLayout->addWidget(toolBar, 0);

    auto* mainHSplitter = new QSplitter(Qt::Horizontal, m_deepDiagnosisWidget);
    mainHSplitter->setChildrenCollapsible(false);

    auto* leftWidget = new QWidget(mainHSplitter);
    auto* leftLayout = new QVBoxLayout(leftWidget);
    leftLayout->setContentsMargins(0, 0, 0, 0);

    auto* filterBar = new QWidget(leftWidget);
    filterBar->setStyleSheet(theme::deepFilterBarStyle());
    auto* filterLayout = new QHBoxLayout(filterBar);
    filterLayout->setContentsMargins(10, 5, 10, 5);
    filterLayout->addWidget(new QLabel("Filter:", filterBar));

    m_filterSource = new QLineEdit(filterBar);
    m_filterSource->setPlaceholderText("Source IP...");
    m_filterSource->setFixedWidth(140);
    m_filterDest = new QLineEdit(filterBar);
    m_filterDest->setPlaceholderText("Destination IP...");
    m_filterDest->setFixedWidth(140);
    m_filterProtocol = new QLineEdit(filterBar);
    m_filterProtocol->setPlaceholderText("Protocol...");
    m_filterProtocol->setFixedWidth(140);

    filterLayout->addWidget(m_filterSource);
    filterLayout->addWidget(m_filterDest);
    filterLayout->addWidget(m_filterProtocol);
    filterLayout->addStretch();
    leftLayout->addWidget(filterBar);

    auto* vSplitter = new QSplitter(Qt::Vertical, leftWidget);
    vSplitter->setChildrenCollapsible(false);

    m_packetTableView = new QTableView(vSplitter);
    m_packetTableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_packetTableView->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_packetTableView->setAlternatingRowColors(true);
    m_packetTableView->installEventFilter(this);
    vSplitter->addWidget(m_packetTableView);

    m_protocolTree = new QTreeWidget(vSplitter);
    m_protocolTree->setHeaderLabel("Protocol Tree");
    m_protocolTree->setStyleSheet(theme::deepProtocolTreeStyle());
    m_protocolTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_protocolTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_protocolTree->installEventFilter(this);
    vSplitter->addWidget(m_protocolTree);

    m_hexView = new QTextEdit(vSplitter);
    m_hexView->setReadOnly(true);
    m_hexView->setFont(QFont("Consolas", 10));
    m_hexView->setPlaceholderText("HEX payload");
    vSplitter->addWidget(m_hexView);

    vSplitter->setStretchFactor(0, 3);
    vSplitter->setStretchFactor(1, 4);
    vSplitter->setStretchFactor(2, 2);
    leftLayout->addWidget(vSplitter, 1);
    mainHSplitter->addWidget(leftWidget);

    auto* rightWidget = new QWidget(mainHSplitter);
    rightWidget->setMinimumWidth(240);
    auto* rightLayout = new QVBoxLayout(rightWidget);
    m_protocolPieWidget = new ProtocolPieWidget(rightWidget);
    rightLayout->addWidget(new QLabel("Protocol Distribution", rightWidget), 0, Qt::AlignCenter);
    rightLayout->addWidget(m_protocolPieWidget, 1);
    mainHSplitter->addWidget(rightWidget);

    mainHSplitter->setStretchFactor(0, 4);
    mainHSplitter->setStretchFactor(1, 1);
    mainLayout->addWidget(mainHSplitter, 1);

    auto onFilterChanged = [this]() {
        if (!m_expertModel || !m_packetTableView) {
            return;
        }

        m_expertModel->setFilter(m_filterSource->text(), m_filterDest->text(), m_filterProtocol->text());
        m_packetTableView->viewport()->update();

        QMap<QString, double> stats;
        const int rowCount = m_expertModel->rowCount();
        const int startRow = qMax(0, rowCount - 5000);
        for (int i = startRow; i < rowCount; ++i) {
            const QString protocol = m_expertModel->data(m_expertModel->index(i, 4)).toString();
            if (!protocol.isEmpty()) {
                stats[protocol] = stats.value(protocol, 0.0) + 1.0;
            }
        }
        if (m_protocolPieWidget) {
            m_protocolPieWidget->setData(stats);
        }
    };

    connect(m_filterSource, &QLineEdit::textChanged, this, onFilterChanged);
    connect(m_filterDest, &QLineEdit::textChanged, this, onFilterChanged);
    connect(m_filterProtocol, &QLineEdit::textChanged, this, onFilterChanged);

    auto treeItemDepth = [](QTreeWidgetItem* item) -> int {
        int depth = 0;
        while (item && item->parent()) {
            ++depth;
            item = item->parent();
        }
        return depth;
    };

    auto itemTextLine = [&](QTreeWidgetItem* item) -> QString {
        return QString(treeItemDepth(item) * 2, ' ') + item->text(0);
    };

    auto copySelected = [this, itemTextLine]() {
        if (!m_protocolTree) {
            return;
        }
        QStringList lines;
        const QList<QTreeWidgetItem*> selected = m_protocolTree->selectedItems();
        for (auto* item : selected) {
            if (item) {
                lines << itemTextLine(item);
            }
        }
        if (!lines.isEmpty()) {
            QGuiApplication::clipboard()->setText(lines.join("\n"));
        }
    };

    auto copyAll = [this, itemTextLine]() {
        if (!m_protocolTree) {
            return;
        }

        QStringList lines;
        std::function<void(QTreeWidgetItem*)> walk = [&](QTreeWidgetItem* item) {
            if (!item) {
                return;
            }
            lines << itemTextLine(item);
            for (int i = 0; i < item->childCount(); ++i) {
                walk(item->child(i));
            }
        };

        for (int i = 0; i < m_protocolTree->topLevelItemCount(); ++i) {
            walk(m_protocolTree->topLevelItem(i));
        }

        if (!lines.isEmpty()) {
            QGuiApplication::clipboard()->setText(lines.join("\n"));
        }
    };

    connect(m_protocolTree, &QWidget::customContextMenuRequested, this, [this, copySelected, copyAll](const QPoint& pos) {
        QMenu menu(m_protocolTree);
        QAction* copyAction = menu.addAction("Copy Selected");
        QAction* copyAllAction = menu.addAction("Copy Entire Tree");
        connect(copyAction, &QAction::triggered, copySelected);
        connect(copyAllAction, &QAction::triggered, copyAll);
        menu.exec(m_protocolTree->mapToGlobal(pos));
    });
}

} // namespace nccs
