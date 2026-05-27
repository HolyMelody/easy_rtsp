#pragma once

#include <QWidget>
#include <QVBoxLayout>
#include <QImage>
#include <QTimer>
#include <QLabel>
#include <memory>
#include "analysis/RTSPDataModels.h"

namespace nccs {

class RTSPPlayerController;

class VideoRenderWidget : public QWidget
{
    Q_OBJECT

public:
    explicit VideoRenderWidget(QWidget* parent = nullptr, int index = 0);
    ~VideoRenderWidget() override;

    void play(const QString& url);
    void stop();
    void setPreviewSuspended(bool suspended);
    void setSizePolicy(QSizePolicy::Policy horizontal, QSizePolicy::Policy vertical);

    RTSPPlayerController* getPlayer() const { return m_player; }

private slots:
    void updateFrame();
    void onStatusChanged(const std::string& status);
    void onErrorOccurred(const std::string& error);
    void handleFrameReceived(const QByteArray& frameData, int width, int height, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize);
    void handleMetadataReceived(int channelId, const nccs::StreamMetadata& metadata);

signals:
    void frameReceived(const QByteArray& frameData, int width, int height, qint64 pts, bool isAudio, bool isKeyFrame, int pictType, int bitstreamSize);
    void audioFrameStatsReceived(qint64 pts, int bitstreamSize, int pcmSize, int sampleRate, int channels);
    void audioPcmReceived(int channelId, const QByteArray& pcmData, int sampleRate, int channels);
    void metadataReceived(int channelId, const nccs::StreamMetadata& metadata);
    void sdpInfoReceived(int channelId, const nccs::SDPInfo& sdpInfo);
    void playbackStatusText(const QString& text);
    void playbackErrorText(const QString& text);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    int m_index;
    QLabel* m_videoContainer;
    RTSPPlayerController* m_player;
    QImage m_currentFrame;
    QTimer* m_updateTimer;
    bool m_frameDirty = false;
    bool m_previewSuspended = false;
    QSize m_lastRenderSize;
};

} // namespace nccs
