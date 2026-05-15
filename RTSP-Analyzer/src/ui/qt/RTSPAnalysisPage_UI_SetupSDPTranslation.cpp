#include "RTSPAnalysisPage.h"
#include <QHBoxLayout>
#include <QGroupBox>
#include <QVBoxLayout>
#include <QTextEdit>
#include <QFont>
#include <QDebug>

namespace nccs {

void RTSPAnalysisPage::setupSDPTranslationView()
{
    qDebug() << "[RTSPAnalysisPage] Setting up SDP translation view";
    m_sdpTranslationWidget = new QWidget(this);
    auto* mainLayout = new QHBoxLayout(m_sdpTranslationWidget);
    mainLayout->setContentsMargins(10, 10, 10, 10);
    mainLayout->setSpacing(15);

    // Left Panel: Original SDP Translation
    auto* leftGroup = new QGroupBox("SDP Session Declaration", m_sdpTranslationWidget);
    auto* leftLayout = new QVBoxLayout(leftGroup);
    m_sdpTranslationText = new QTextEdit(leftGroup);
    m_sdpTranslationText->setReadOnly(true);
    m_sdpTranslationText->setFont(QFont("Consolas", 10));
    m_sdpTranslationText->setStyleSheet(
        "QTextEdit { background-color: #FFFFFF; color: #1A1A1A; border: 1px solid #E5E5E5; border-radius: 4px; padding: 5px; }"
    );
    leftLayout->addWidget(m_sdpTranslationText);
    mainLayout->addWidget(leftGroup, 3);

    // Right Panel: Live SPS Fingerprint
    auto* rightGroup = new QGroupBox("Live SPS Fingerprint (from Bitstream)", m_sdpTranslationWidget);
    auto* rightLayout = new QVBoxLayout(rightGroup);
    m_liveFingerprintText = new QTextEdit(rightGroup);
    m_liveFingerprintText->setReadOnly(true);
    m_liveFingerprintText->setFont(QFont("Consolas", 10));
    m_liveFingerprintText->setStyleSheet(
        "QTextEdit { background-color: #F8F9FA; color: #0066CC; border: 1px solid #E5E5E5; border-radius: 4px; padding: 5px; }"
    );
    m_liveFingerprintText->setPlaceholderText("Waiting for in-stream SPS NALUs...");
    rightLayout->addWidget(m_liveFingerprintText);
    mainLayout->addWidget(rightGroup, 2);
}

} // namespace nccs
