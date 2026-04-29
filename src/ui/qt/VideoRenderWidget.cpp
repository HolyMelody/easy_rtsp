#include "ui/qt/VideoRenderWidget.h"
#include "application/controllers/RTSPPlayerController.h"
#include "infrastructure/logging/FileLogger.h"
#include <QLabel>
#include <QVBoxLayout>
#include <QPixmap>
#include <thread>
#include <iostream>

namespace nccs {

VideoRenderWidget::VideoRenderWidget(QWidget* parent, int index)
    : QWidget(parent)
    , m_index(index)
    , m_videoContainer(nullptr)
    , m_player(nullptr)
    , m_updateTimer(nullptr)
{
    LOG_INFO(std::string("VideoRenderWidget constructor called, index: ") + std::to_string(index));
    
    try {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        
        m_videoContainer = new QLabel(this);
        m_videoContainer->setAlignment(Qt::AlignCenter);
        m_videoContainer->setText(QString("视频播放 %1\n等待播放...").arg(index));
        m_videoContainer->setStyleSheet("background-color: #000000; color: #FFFFFF; font-size: 14px;");
        m_videoContainer->setScaledContents(true);
        
        layout->addWidget(m_videoContainer);
        
        // Don't initialize player here - do it lazily when play is called
        // This avoids potential FFmpeg initialization issues during UI construction
        
        // Setup update timer
        m_updateTimer = new QTimer(this);
        connect(m_updateTimer, &QTimer::timeout, this, &VideoRenderWidget::updateFrame);
        m_updateTimer->start(66); // ~15 FPS - reduce UI load
        
        // Connect frame signal to slot
        connect(this, &VideoRenderWidget::frameReceived, this, &VideoRenderWidget::handleFrameReceived);
        
        LOG_INFO("VideoRenderWidget constructor completed successfully");
    } catch (const std::exception& e) {
        LOG_ERROR(std::string("Exception in VideoRenderWidget constructor: ") + e.what());
        m_videoContainer->setText(QString("初始化错误: %1").arg(e.what()));
    } catch (...) {
        LOG_ERROR("Unknown exception in VideoRenderWidget constructor");
        m_videoContainer->setText("未知初始化错误");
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
        // Lazy initialization - create player only when needed
        if (!m_player) {
            LOG_INFO("Creating RTSPPlayerController...");
            m_player = new RTSPPlayerController();
            LOG_INFO("Initializing RTSPPlayerController...");
            if (!m_player->initialize()) {
                LOG_ERROR("RTSPPlayerController initialization failed");
                m_videoContainer->setText("播放器初始化失败");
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
        // Stop/play can block (join read thread, RTSP connect). Run them off the UI thread.
        RTSPPlayerController* player = m_player;
        std::string urlStr = url.toStdString();
        std::thread([player, urlStr]() {
            if (!player) return;
            player->stop();
            player->play(urlStr);
        }).detach();
        m_videoContainer->setText(QString("正在连接: %1").arg(url));
        LOG_INFO("Playback started");
    } catch (const std::exception& e) {
        LOG_ERROR(std::string("Exception in play: ") + e.what());
        m_videoContainer->setText(QString("播放错误: %1").arg(e.what()));
    } catch (...) {
        LOG_ERROR("Unknown exception in play");
        m_videoContainer->setText("未知播放错误");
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
    m_videoContainer->setText(QString("视频播放 %1\n已停止").arg(m_index));
    m_currentFrame = QImage();
}

void VideoRenderWidget::setSizePolicy(QSizePolicy::Policy horizontal, QSizePolicy::Policy vertical)
{
    QWidget::setSizePolicy(horizontal, vertical);
}

void VideoRenderWidget::handleFrameReceived(const QByteArray& frameData, int width, int height, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize)
{
    try {
        if (!frameData.isEmpty() && width > 0 && height > 0) {
            if (isAudio) return;
            
            // Only process frames if the UI is ready to draw to avoid queue buildup
            static qint64 lastDraw = 0;
            qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - lastDraw < 30) return; // Cap at ~33 FPS
            lastDraw = now;

            QImage newFrame(reinterpret_cast<const unsigned char*>(frameData.constData()), 
                           width, height, QImage::Format_RGB888);
            if (!newFrame.isNull()) {
                m_currentFrame = newFrame.copy(); 
                // Must copy because frameData goes out of scope and QImage would reference freed memory
                m_currentFrame = newFrame.copy(); // Safe copy with proper stride handling
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "[VideoRenderWidget] Exception in handleFrameReceived: " << e.what() << std::endl;
    } catch (...) {
        std::cerr << "[VideoRenderWidget] Unknown exception in handleFrameReceived" << std::endl;
    }
}

void VideoRenderWidget::updateFrame()
{
    if (!m_currentFrame.isNull()) {
        // Use FastTransformation instead of SmoothTransformation for real-time video
        // SmoothTransformation is too expensive for 30fps on the UI thread
        QPixmap pixmap = QPixmap::fromImage(m_currentFrame);
        m_videoContainer->setPixmap(pixmap.scaled(m_videoContainer->size(), Qt::KeepAspectRatio, Qt::FastTransformation));
    }
}

void VideoRenderWidget::onStatusChanged(const std::string& status)
{
    if (m_currentFrame.isNull()) {
        m_videoContainer->setText(QString::fromStdString(status));
    }
}

void VideoRenderWidget::onErrorOccurred(const std::string& error)
{
    m_videoContainer->setText(QString("错误: %1").arg(QString::fromStdString(error)));
}

} // namespace nccs
