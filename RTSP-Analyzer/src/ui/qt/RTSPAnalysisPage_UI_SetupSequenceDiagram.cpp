#include "RTSPAnalysisPage.h"
#include <QVBoxLayout>
#include <QDebug>
#include "ui/qt/SequenceDiagramWidget.h"

namespace nccs {

void RTSPAnalysisPage::setupSequenceDiagramArea()
{
    qDebug() << "[RTSPAnalysisPage] Setting up sequence diagram area (NativeFlowWidget)";
    m_sequenceDiagramWidget = new QWidget(m_analysisTabs);
    m_sequenceDiagramWidget->hide();
    auto* layout = new QVBoxLayout(m_sequenceDiagramWidget);
    layout->setContentsMargins(0, 0, 0, 0);

    m_nativeFlowWidget = nullptr;
    auto* seq = new SequenceDiagramWidget(m_sequenceDiagramWidget);
    layout->addWidget(seq);
    connect(seq, &SequenceDiagramWidget::recordSelected, this, &RTSPAnalysisPage::onSignalingRecordSelected);

    qDebug() << "[RTSPAnalysisPage] Sequence diagram area setup complete";
}

} // namespace nccs
