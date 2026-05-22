#include "ui/qt/VideoRenderWidget.h"
#include "application/controllers/RTSPPlayerController.h"
#include "infrastructure/logging/FileLogger.h"
#include <QLabel>
#include <QVBoxLayout>
#include <QPixmap>
#include <QResizeEvent>
#include <QDebug>
#include <thread>
#include <iostream>

namespace nccs {

VideoRenderWidget::VideoRenderWidget(QWidget* parent, int index)
    : QWidget(parent)
    , m_index(index)
    , m_videoContainer(nullptr)
    , m_metadataLabel(nullptr)
    , m_player(nullptr)
    , m_updateTimer(nullptr)
{
    LOG_INFO(std::string("VideoRenderWidget constructor called, index: ") + std::to_string(index));
    
    try {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        
        m_videoContainer = new QLabel(this);
        m_videoContainer->setAlignment(Qt::AlignCenter);
        m_videoContainer->setText(QString("Video Channel %1\nWaiting for playback...").arg(index));
        m_videoContainer->setStyleSheet("background-color: #F8FAFC; color: #0F172A; font-size: 14px;");
        m_videoContainer->setScaledContents(true);
        
        layout->addWidget(m_videoContainer);

        // Metadata overlay label
        m_metadataLabel = new QLabel(this);
        m_metadataLabel->setStyleSheet("background-color: rgba(255, 255, 255, 230); color: #0F172A; padding: 5px; border: 1px solid #D0D7E2; border-radius: 3px; font-family: 'Consolas'; font-size: 11px;");
        m_metadataLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_metadataLabel->setText("SPS Metadata: Waiting...");
        m_metadataLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_metadataLabel->hide(); // Hide initially
        
        // Don't initialize player here - do it lazily when play is called
        // This avoids potential FFmpeg initialization issues during UI construction
        
        // Setup update timer
        m_updateTimer = new QTimer(this);
        connect(m_updateTimer, &QTimer::timeout, this, &VideoRenderWidget::updateFrame);
        m_updateTimer->start(33); // Poll cheaply; repaint only when a fresh frame arrives.
        
        // Connect frame signal to slot
        connect(this, &VideoRenderWidget::frameReceived, this, &VideoRenderWidget::handleFrameReceived);
        connect(this, &VideoRenderWidget::metadataReceived, this, &VideoRenderWidget::handleMetadataReceived);
        
        LOG_INFO("VideoRenderWidget constructor completed successfully");
    } catch (const std::exception& e) {
        LOG_ERROR(std::string("Exception in VideoRenderWidget constructor: ") + e.what());
        m_videoContainer->setText(QString("Initialization error: %1").arg(e.what()));
    } catch (...) {
        LOG_ERROR("Unknown exception in VideoRenderWidget constructor");
        m_videoContainer->setText("Unknown initialization error");
    }
}

VideoRenderWidget::~VideoRenderWidget()
{
    LOG_INFO("VideoRenderWidget destructor called");
    
    try {
        if (m_player) {
            LOG_INFO("Stopping player...");
            m_player->stop();
            LOG_INFO("Cleaning up player...");
            m_player->cleanup();
            LOG_INFO("Deleting player...");
            delete m_player;
            m_player = nullptr;
        }
        
        if (m_updateTimer) {
            m_updateTimer->stop();
            delete m_updateTimer;
            m_updateTimer = nullptr;
        }
    } catch (...) {
        // Ignore destructor exceptions
    }
}

void VideoRenderWidget::play(const QString& url)
{
    LOG_INFO(std::string("VideoRenderWidget::play() called with URL: ") + url.toStdString());
    
    try {
        resetMetadataOverlay();

        // Lazy initialization - create player only when needed
        if (!m_player) {
            LOG_INFO("Creating RTSPPlayerController...");
            m_player = new RTSPPlayerController();
            LOG_INFO("Initializing RTSPPlayerController...");
            if (!m_player->initialize()) {
                LOG_ERROR("RTSPPlayerController initialization failed");
                m_videoContainer->setText("Player initialization failed");
                return;
            }
            LOG_INFO("RTSPPlayerController initialized successfully");
            
            // Setup callbacks - use Qt signal for thread-safe frame delivery
            m_player->setVideoFrameCallback([this](int channelId, const char* data, int rgbSize, int width, int height, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize) {
                try {
                    if (data && rgbSize > 0 && width > 0 && height > 0) {
                        // Copy data to QByteArray for safe cross-thread delivery
                        QByteArray frameData;
                        frameData.resize(rgbSize);
                        memcpy(frameData.data(), data, rgbSize);
                        emit frameReceived(frameData, width, height, pts, isAudio, isKeyFrame, pictType, bitstreamSize);
                    }
                } catch (...) {
                    // Ignore frame callback errors
                }
            });

            m_player->setMetadataCallback([this](int channelId, const StreamMetadata& metadata) {
                emit metadataReceived(channelId, metadata);
            });
            
            m_player->setSdpInfoCallback([this](int channelId, const SDPInfo& sdpInfo) {
                emit sdpInfoReceived(channelId, sdpInfo);
            });
            
            m_player->setStatusCallback([this](const std::string& status) {
                onStatusChanged(status);
            });
            
            m_player->setErrorCallback([this](const std::string& error) {
                onErrorOccurred(error);
            });
        }
        
        LOG_INFO("Stopping existing playback...");
        LOG_INFO("Starting new playback...");
        
        // 同步调用，后端play()内部处理线程启动
        m_player->stop();
        m_player->play(url.toStdString());
        
    m_videoContainer->setText(QString("Connecting: %1").arg(url));
        LOG_INFO("Playback started");
    } catch (const std::exception& e) {
        LOG_ERROR(std::string("Exception in play: ") + e.what());
        m_videoContainer->setText(QString("Playback error: %1").arg(e.what()));
    } catch (...) {
        LOG_ERROR("Unknown exception in play");
        m_videoContainer->setText("Unknown playback error");
    }
}

void VideoRenderWidget::stop()
{
    try {
        if (m_player) {
            m_player->stop();
        }
    } catch (...) {
        // Ignore stop exceptions
    }
    resetMetadataOverlay();
    m_videoContainer->setText(QString("Video Channel %1\nStopped").arg(m_index));
    m_currentFrame = QImage();
}

void VideoRenderWidget::setPreviewSuspended(bool suspended)
{
    if (m_previewSuspended == suspended) {
        return;
    }
    m_previewSuspended = suspended;
    if (m_updateTimer) {
        suspended ? m_updateTimer->stop() : m_updateTimer->start(33);
    }
    if (suspended) {
        m_currentFrame = QImage();
        m_frameDirty = false;
        m_lastRenderSize = QSize();
        if (m_videoContainer) {
            m_videoContainer->clear();
            m_videoContainer->setText("Video preview suspended in immersive mode.\nDiagnostics continue running.");
        }
    }
}

void VideoRenderWidget::setSizePolicy(QSizePolicy::Policy horizontal, QSizePolicy::Policy vertical)
{
    QWidget::setSizePolicy(horizontal, vertical);
}

void VideoRenderWidget::handleFrameReceived(const QByteArray& frameData, int width, int height, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize)
{
    try {
        if (!frameData.isEmpty() && width > 0 && height > 0) {
            // Audio frames don't update the video display
            if (isAudio) return;
            if (m_previewSuspended || !isVisible()) {
                return;
            }
            static int uiFrameCount = 0;
            uiFrameCount++;
            if (uiFrameCount <= 5 || uiFrameCount % 100 == 0) {
                qDebug() << "[VideoRenderWidget] frame #" << uiFrameCount
                         << width << "x" << height << "key=" << isKeyFrame;
            }
            // Create QImage from data - avoid full copy for performance
            QImage newFrame(reinterpret_cast<const unsigned char*>(frameData.constData()), 
                           width, height, QImage::Format_RGB888);
            if (!newFrame.isNull()) {
                // Must copy because frameData goes out of scope and QImage would reference freed memory
                m_currentFrame = newFrame.copy(); // Safe copy with proper stride handling
                m_frameDirty = true;
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "[VideoRenderWidget] Exception in handleFrameReceived: " << e.what() << std::endl;
    } catch (...) {
        std::cerr << "[VideoRenderWidget] Unknown exception in handleFrameReceived" << std::endl;
    }
}

void VideoRenderWidget::handleMetadataReceived(int channelId, const nccs::StreamMetadata& metadata)
{
    if (channelId != m_index) return;
    if (!m_metadataLabel) return;

    if (metadata.codec.trimmed().isEmpty() && metadata.width <= 0 && metadata.height <= 0) {
        resetMetadataOverlay();
        return;
    }
    
    QString text = QString("<b>[Live SPS Stats]</b><br/>"
                           "Codec: %1<br/>"
                           "Profile: %2<br/>"
                           "Level: %3<br/>"
                           "Resolution: %4x%5<br/>"
                           "Ref Frames: %6")
            .arg(metadata.codec)
            .arg(metadata.profile)
            .arg(QString::number(metadata.level / 10.0, 'f', 1))
            .arg(metadata.width)
            .arg(metadata.height)
            .arg(metadata.extra.value("max_num_ref_frames", "N/A"));
    
    m_metadataLabel->setText(text);
    m_metadataLabel->show();
    positionMetadataOverlay();
}

void VideoRenderWidget::updateFrame()
{
    if (m_previewSuspended || !isVisible()) {
        return;
    }
    if (!m_currentFrame.isNull()) {
        const QSize targetSize = m_videoContainer ? m_videoContainer->size() : QSize();
        if (!m_frameDirty && targetSize == m_lastRenderSize) {
            return;
        }
        // Use FastTransformation instead of SmoothTransformation for real-time video
        // SmoothTransformation is too expensive for 30fps on the UI thread
        QPixmap pixmap = QPixmap::fromImage(m_currentFrame);
        m_videoContainer->setPixmap(pixmap.scaled(targetSize, Qt::KeepAspectRatio, Qt::FastTransformation));
        m_lastRenderSize = targetSize;
        m_frameDirty = false;
    }
}

void VideoRenderWidget::onStatusChanged(const std::string& status)
{
    const QString text = QString::fromStdString(status);
    qDebug() << "[VideoRenderWidget] status:" << text;
    emit playbackStatusText(text);
    if (m_currentFrame.isNull()) {
        m_videoContainer->setText(text);
    }
}

void VideoRenderWidget::onErrorOccurred(const std::string& error)
{
    const QString text = QString::fromStdString(error);
    qDebug() << "[VideoRenderWidget] error:" << text;
    emit playbackErrorText(text);
    resetMetadataOverlay();
    m_videoContainer->setText(QString("Error: %1").arg(text));
}

void VideoRenderWidget::resetMetadataOverlay()
{
    if (!m_metadataLabel) {
        return;
    }

    m_metadataLabel->hide();
    m_metadataLabel->clear();
}

void VideoRenderWidget::positionMetadataOverlay()
{
    if (!m_metadataLabel || !m_metadataLabel->isVisible()) {
        return;
    }

    m_metadataLabel->adjustSize();
    m_metadataLabel->raise();
    m_metadataLabel->move(10, 10);
}

void VideoRenderWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    m_frameDirty = true;
    positionMetadataOverlay();
}

} // namespace nccs
