#include "RTSPAnalysisPage.h"
#include "ui/qt/UiTheme.h"
#include <QHBoxLayout>
#include <QGroupBox>
#include <QFrame>
#include <QVBoxLayout>
#include <QTextEdit>
#include <QFont>
#include <QDebug>

namespace nccs {

void RTSPAnalysisPage::setupSDPTranslationView()
{
    qDebug() << "[RTSPAnalysisPage] Setting up SDP translation view";
    m_sdpTranslationWidget = new QWidget(m_analysisTabs);
    m_sdpTranslationWidget->hide();
    auto* mainLayout = new QHBoxLayout(m_sdpTranslationWidget);
    mainLayout->setContentsMargins(18, 18, 18, 18);
    mainLayout->setSpacing(16);

    m_sdpTranslationWidget->setStyleSheet(
        "QWidget{background:#F8FAFC;}"
        "QFrame#aiSidebarCard,QFrame#aiResultPanel{background:#FFFFFF;border:1px solid #E2E8F0;border-radius:16px;}"
        "QLabel#aiCardTitle{color:#0F172A;font-size:14px;font-weight:800;}"
        "QLabel#aiCardHint{color:#64748B;font-size:12px;}"
    );

    // Left Panel: SDP semantic summary
    auto* leftGroup = new QFrame(m_sdpTranslationWidget);
    leftGroup->setObjectName("aiSidebarCard");
    auto* leftLayout = new QVBoxLayout(leftGroup);
    leftLayout->setContentsMargins(16, 16, 16, 16);
    leftLayout->setSpacing(10);
    auto* leftTitle = new QLabel("SDP Semantic Summary", leftGroup);
    leftTitle->setObjectName("aiCardTitle");
    auto* leftHint = new QLabel("Canonical SDP semantics rendered as a compact workbench view.", leftGroup);
    leftHint->setObjectName("aiCardHint");
    leftHint->setWordWrap(true);
    m_sdpTranslationText = new QTextEdit(leftGroup);
    m_sdpTranslationText->setReadOnly(true);
    m_sdpTranslationText->setObjectName("AiEvidence");
    m_sdpTranslationText->setFont(QFont("Consolas", 10));
    m_sdpTranslationText->setPlaceholderText("Waiting for SDP translation...");
    leftLayout->addWidget(leftTitle);
    leftLayout->addWidget(leftHint);
    leftLayout->addWidget(m_sdpTranslationText);
    mainLayout->addWidget(leftGroup, 3);

    // Right Panel: Live SPS Fingerprint
    auto* rightGroup = new QFrame(m_sdpTranslationWidget);
    rightGroup->setObjectName("aiResultPanel");
    auto* rightLayout = new QVBoxLayout(rightGroup);
    rightLayout->setContentsMargins(16, 16, 16, 16);
    rightLayout->setSpacing(10);
    auto* rightTitle = new QLabel("Live SPS Fingerprint", rightGroup);
    rightTitle->setObjectName("aiCardTitle");
    auto* rightHint = new QLabel("Stream-time fingerprint preview with the same bounded card language.", rightGroup);
    rightHint->setObjectName("aiCardHint");
    rightHint->setWordWrap(true);
    m_liveFingerprintText = new QTextEdit(rightGroup);
    m_liveFingerprintText->setReadOnly(true);
    m_liveFingerprintText->setObjectName("AiEvidence");
    m_liveFingerprintText->setFont(QFont("Consolas", 10));
    m_liveFingerprintText->setPlaceholderText("Waiting for in-stream SPS / PPS / VPS...");
    rightLayout->addWidget(rightTitle);
    rightLayout->addWidget(rightHint);
    rightLayout->addWidget(m_liveFingerprintText);
    mainLayout->addWidget(rightGroup, 2);
}

} // namespace nccs
