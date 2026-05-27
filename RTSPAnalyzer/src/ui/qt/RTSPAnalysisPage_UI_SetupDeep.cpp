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
    m_deepDiagnosisWidget = new QWidget(m_analysisTabs);
    m_deepDiagnosisWidget->hide();
    auto* mainLayout = new QVBoxLayout(m_deepDiagnosisWidget);
    mainLayout->setContentsMargins(18, 18, 18, 18);
    mainLayout->setSpacing(16);

    m_deepDiagnosisWidget->setStyleSheet(
        "QWidget{background:#F8FAFC;}"
        "QFrame#deepToolbarCard,QFrame#deepPanelCard{background:#FFFFFF;border:1px solid #E2E8F0;border-radius:16px;}"
        "QLabel#deepCardTitle{color:#0F172A;font-size:14px;font-weight:800;}"
        "QLabel#deepCardHint{color:#64748B;font-size:12px;}"
        "QLabel#aiSectionKicker{color:#2563EB;font-size:11px;font-weight:800;letter-spacing:1px;text-transform:uppercase;}"
        "QLabel#deepMetricLabel{color:#475569;font-size:12px;font-weight:700;}"
    );

    auto* toolBar = new QFrame(m_deepDiagnosisWidget);
    toolBar->setObjectName("deepToolbarCard");
    toolBar->setMinimumHeight(64);
    toolBar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* toolLayout = new QHBoxLayout(toolBar);
    toolLayout->setContentsMargins(16, 12, 16, 12);
    toolLayout->setSpacing(10);
    auto* toolbarText = new QVBoxLayout();
    toolbarText->setSpacing(2);
    auto* toolbarKicker = new QLabel("DEEP DIAGNOSIS", toolBar);
    toolbarKicker->setObjectName("aiSectionKicker");
    auto* toolbarTitle = new QLabel("Deep Diagnosis", toolBar);
    toolbarTitle->setObjectName("deepCardTitle");
    auto* toolbarHint = new QLabel("Precision filters, bounded packet windows, and exportable diagnosis state.", toolBar);
    toolbarHint->setObjectName("deepCardHint");
    toolbarHint->setWordWrap(true);
    toolbarText->addWidget(toolbarKicker);
    toolbarText->addWidget(toolbarTitle);
    toolbarText->addWidget(toolbarHint);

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
    m_packetCountLabel->setObjectName("deepMetricLabel");
    m_packetCountLabel->setStyleSheet(theme::metricLabelStyle("#0078d4"));
    m_packetCountLabel->setMinimumWidth(92);
    m_packetCountLabel->setMaximumWidth(130);

    m_totalGlobalCountLabel = new QLabel("Total: 0", toolBar);
    m_totalGlobalCountLabel->setObjectName("deepMetricLabel");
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

    toolLayout->addLayout(toolbarText, 0);
    toolLayout->addStretch();
    toolLayout->addWidget(m_freezeBtn);
    toolLayout->addWidget(m_autoScrollBtn);
    toolLayout->addWidget(m_packetCountLabel);
    toolLayout->addWidget(m_totalGlobalCountLabel);
    toolLayout->addWidget(m_batchCountdownLabel);
    toolLayout->addWidget(exportBtn);
    mainLayout->addWidget(toolBar, 0);

    auto* mainHSplitter = new QSplitter(Qt::Horizontal, m_deepDiagnosisWidget);
    mainHSplitter->setChildrenCollapsible(false);

    auto* leftWidget = new QFrame(mainHSplitter);
    leftWidget->setObjectName("deepPanelCard");
    auto* leftLayout = new QVBoxLayout(leftWidget);
    leftLayout->setContentsMargins(16, 16, 16, 16);
    leftLayout->setSpacing(12);

    auto* filterBar = new QFrame(leftWidget);
    filterBar->setObjectName("deepToolbarCard");
    auto* filterLayout = new QHBoxLayout(filterBar);
    filterLayout->setContentsMargins(14, 10, 14, 10);
    filterLayout->setSpacing(10);
    auto* filterLabel = new QLabel("Filter:", filterBar);
    filterLabel->setObjectName("deepCardTitle");
    filterLayout->addWidget(filterLabel);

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
    m_packetTableView->setObjectName("ModernTable");
    m_packetTableView->installEventFilter(this);
    vSplitter->addWidget(m_packetTableView);

    auto* treeCard = new QFrame(vSplitter);
    treeCard->setObjectName("deepPanelCard");
    auto* treeLayout = new QVBoxLayout(treeCard);
    treeLayout->setContentsMargins(12, 12, 12, 12);
    treeLayout->setSpacing(8);
    m_protocolTree = new QTreeWidget(treeCard);
    m_protocolTree->setHeaderLabel("Protocol Tree");
    m_protocolTree->setStyleSheet(theme::deepProtocolTreeStyle());
    m_protocolTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_protocolTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_protocolTree->installEventFilter(this);
    auto* treeTitle = new QLabel("Protocol Tree", treeCard);
    treeTitle->setObjectName("deepCardTitle");
    treeLayout->addWidget(treeTitle);
    treeLayout->addWidget(m_protocolTree, 1);
    vSplitter->addWidget(treeCard);

    auto* hexCard = new QFrame(vSplitter);
    hexCard->setObjectName("deepPanelCard");
    auto* hexLayout = new QVBoxLayout(hexCard);
    hexLayout->setContentsMargins(12, 12, 12, 12);
    hexLayout->setSpacing(8);
    m_hexView = new QTextEdit(hexCard);
    m_hexView->setReadOnly(true);
    m_hexView->setFont(QFont("Consolas", 10));
    m_hexView->setPlaceholderText("HEX payload");
    auto* hexTitle = new QLabel("Hex Payload", hexCard);
    hexTitle->setObjectName("deepCardTitle");
    hexLayout->addWidget(hexTitle);
    hexLayout->addWidget(m_hexView, 1);
    vSplitter->addWidget(hexCard);

    vSplitter->setStretchFactor(0, 3);
    vSplitter->setStretchFactor(1, 4);
    vSplitter->setStretchFactor(2, 2);
    leftLayout->addWidget(vSplitter, 1);
    mainHSplitter->addWidget(leftWidget);

    auto* rightWidget = new QFrame(mainHSplitter);
    rightWidget->setObjectName("deepPanelCard");
    rightWidget->setMinimumWidth(240);
    auto* rightLayout = new QVBoxLayout(rightWidget);
    rightLayout->setContentsMargins(16, 16, 16, 16);
    rightLayout->setSpacing(10);
    m_protocolPieWidget = new ProtocolPieWidget(rightWidget);
    auto* pieTitle = new QLabel("Protocol Distribution", rightWidget);
    pieTitle->setObjectName("deepCardTitle");
    auto* pieHint = new QLabel("Quick scan of transport mix for the active window.", rightWidget);
    pieHint->setObjectName("deepCardHint");
    pieHint->setWordWrap(true);
    rightLayout->addWidget(pieTitle);
    rightLayout->addWidget(pieHint);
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

        const QMap<QString, double> stats = buildProtocolDistribution(
            5000,
            m_filterSource ? m_filterSource->text() : QString(),
            m_filterDest ? m_filterDest->text() : QString(),
            m_filterProtocol ? m_filterProtocol->text() : QString());
        if (m_protocolPieWidget) {
            m_protocolPieWidget->setData(stats);
        }
    };

    // Debounce filter: 300ms delay avoids full table scan on every keystroke
    m_filterDebounceTimer = new QTimer(this);
    m_filterDebounceTimer->setSingleShot(true);
    m_filterDebounceTimer->setInterval(300);
    connect(m_filterDebounceTimer, &QTimer::timeout, this, onFilterChanged);

    auto debounceFilter = [this]() { m_filterDebounceTimer->start(); };
    connect(m_filterSource, &QLineEdit::textChanged, this, debounceFilter);
    connect(m_filterDest, &QLineEdit::textChanged, this, debounceFilter);
    connect(m_filterProtocol, &QLineEdit::textChanged, this, debounceFilter);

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
