#include "AudioStreamDecoder.h"
#include <QDebug>
#include <cstring>

// FFmpeg includes - use include paths as configured in CMakeLists.txt
extern "C" {
#include "libavcodec/avcodec.h"
#include "libavutil/mem.h"
#include "libavutil/frame.h"
#include "libavutil/samplefmt.h"
}

namespace nccs {

// ============================================================================
// Public Constructor/Destructor
// ============================================================================

AudioStreamDecoder::AudioStreamDecoder()
    : m_codecContext(nullptr)
    , m_frame(av_frame_alloc())
    , m_packet(av_packet_alloc())
    , m_currentCodec(AudioCodec::PCMU)
    , m_isFirstFragment(true)
    , m_lastSeqNum(INVALID_SEQ_NUM)
    , m_hasSeqNum(false)
{
    m_streamInfo.codec = "Unknown";
    m_streamInfo.sampleRate = 0;
    m_streamInfo.channels = 0;
    m_streamInfo.bitrate = 0;
    m_streamInfo.packetsReceived = 0;
    m_streamInfo.packetsLost = 0;
}

AudioStreamDecoder::~AudioStreamDecoder()
{
    cleanupCodec();
    if (m_frame) {
        av_frame_free(&m_frame);
    }
    if (m_packet) {
        av_packet_free(&m_packet);
    }
}

// ============================================================================
// Public Interface
// ============================================================================

bool AudioStreamDecoder::addRtpPacket(const QByteArray& rtpPayload, int payloadType,
                                       quint32 rtpTimestamp, quint16 seqNum)
{
    // Update statistics
    m_streamInfo.packetsReceived++;
    m_streamInfo.lastSeqNum = seqNum;

    // Detect and track packet loss
    updateSequenceTracking(seqNum);

    // Identify codec from payload type
    AudioCodec codec = payloadTypeToCodec(payloadType);
    if (codec == m_currentCodec && m_codecContext == nullptr) {
        // First packet for this codec - initialize
        m_currentCodec = codec;
        switch (codec) {
            case AudioCodec::PCMU: m_streamInfo.codec = "PCMU"; break;
            case AudioCodec::PCMA: m_streamInfo.codec = "PCMA"; break;
            case AudioCodec::G722: m_streamInfo.codec = "G722"; break;
            case AudioCodec::L16_STEREO: m_streamInfo.codec = "L16-Stereo"; break;
            case AudioCodec::L16_MONO: m_streamInfo.codec = "L16-Mono"; break;
            case AudioCodec::AAC: m_streamInfo.codec = "AAC-LATM"; break;
            case AudioCodec::OPUS_PRIMARY:
            case AudioCodec::OPUS_ALT: m_streamInfo.codec = "Opus"; break;
        }
        m_streamInfo.payloadType = payloadType;

        // Try to extract audio parameters
        extractAudioParameters(rtpPayload, codec);

        // Initialize codec context
        if (!initializeCodec()) {
            m_streamInfo.packetsLost++;
            return false;
        }
    }

    // Skip if payload type doesn't match or not yet initialized
    if (codec != m_currentCodec) {
        m_streamInfo.packetsLost++;
        return false;
    }

    // Handle payload based on codec
    bool success = false;
    bool isMarker = false; // Note: Marker bit handling would require RTP header analysis

    if (rtpPayload.isEmpty()) {
        m_streamInfo.packetsLost++;
        return false;
    }

    // For most codecs, each RTP packet = one audio frame
    // For fragmented codecs (AAC-LATM), accumulate until marker
    if (codec == AudioCodec::AAC) {
        // AAC may be fragmented across RTP packets
        if (m_fragmentBuffer.size() + rtpPayload.size() > static_cast<int>(MAX_AAC_FRAGMENT_BUFFER)) {
            qWarning() << "AAC fragment buffer overflow, dropping buffered fragment";
            m_fragmentBuffer.clear();
        }
        m_fragmentBuffer.append(rtpPayload);

        // In real implementation, check RTP marker bit for frame boundary
        // For now, assume end-of-frame when we have enough data
        if (m_fragmentBuffer.size() > 0) {
            success = decodeFrame(m_fragmentBuffer);
            if (success) {
                m_fragmentBuffer.clear();
                m_isFirstFragment = true;
            } else if (m_fragmentBuffer.size() > static_cast<int>(MAX_AAC_FRAGMENT_BUFFER)) {
                qWarning() << "AAC fragment decode failed, dropping oversized fragment buffer";
                m_fragmentBuffer.clear();
            }
        }
    } else {
        // Non-fragmented codecs: decode immediately
        success = decodeFrame(rtpPayload);
    }

    if (!success) {
        m_streamInfo.packetsLost++;
    }

    return success;
}

AudioStreamInfo AudioStreamDecoder::getAudioStreamInfo() const
{
    return m_streamInfo;
}

QByteArray AudioStreamDecoder::getPcmBuffer() const
{
    return m_pcmBuffer;
}

void AudioStreamDecoder::clearPcmBuffer()
{
    m_pcmBuffer.clear();
}

void AudioStreamDecoder::reset()
{
    cleanupCodec();
    m_fragmentBuffer.clear();
    m_pcmBuffer.clear();
    m_isFirstFragment = true;
    m_lastSeqNum = INVALID_SEQ_NUM;
    m_hasSeqNum = false;

    // Reset statistics
    m_streamInfo.codec = "Unknown";
    m_streamInfo.payloadType = 0;
    m_streamInfo.sampleRate = 0;
    m_streamInfo.channels = 0;
    m_streamInfo.bitrate = 0;
    m_streamInfo.packetsReceived = 0;
    m_streamInfo.packetsLost = 0;
    m_streamInfo.lastSeqNum = 0;
}

// ============================================================================
// Private Helper Methods
// ============================================================================

AudioStreamDecoder::AudioCodec AudioStreamDecoder::payloadTypeToCodec(int payloadType)
{
    switch (payloadType) {
        case 0:   return AudioCodec::PCMU;
        case 8:   return AudioCodec::PCMA;
        case 9:   return AudioCodec::G722;
        case 10:  return AudioCodec::L16_STEREO;
        case 11:  return AudioCodec::L16_MONO;
        case 97:  return AudioCodec::AAC;
        case 111: return AudioCodec::OPUS_PRIMARY;
        case 120: return AudioCodec::OPUS_ALT;
        default:
            qWarning() << "Unsupported audio payload type:" << payloadType;
            return AudioCodec::PCMU;
    }
}

bool AudioStreamDecoder::initializeCodec()
{
    if (m_codecContext) {
        return true; // Already initialized
    }

    AVCodecID codecId;

    // Map internal codec enum to FFmpeg codec ID
    switch (m_currentCodec) {
        case AudioCodec::PCMU:
            codecId = AV_CODEC_ID_PCM_MULAW;
            m_streamInfo.codec = "PCMU";
            m_streamInfo.sampleRate = 8000;
            m_streamInfo.channels = 1;
            m_streamInfo.bitrate = 64;
            break;

        case AudioCodec::PCMA:
            codecId = AV_CODEC_ID_PCM_ALAW;
            m_streamInfo.codec = "PCMA";
            m_streamInfo.sampleRate = 8000;
            m_streamInfo.channels = 1;
            m_streamInfo.bitrate = 64;
            break;

        case AudioCodec::G722:
            codecId = AV_CODEC_ID_ADPCM_G722;
            m_streamInfo.codec = "G722";
            m_streamInfo.sampleRate = 16000;
            m_streamInfo.channels = 1;
            m_streamInfo.bitrate = 64;
            break;

        case AudioCodec::L16_STEREO:
            codecId = AV_CODEC_ID_PCM_S16BE;
            m_streamInfo.codec = "L16-Stereo";
            m_streamInfo.sampleRate = 44100; // Default, may be overridden
            m_streamInfo.channels = 2;
            m_streamInfo.bitrate = 1411; // 44.1kHz * 2ch * 16bit
            break;

        case AudioCodec::L16_MONO:
            codecId = AV_CODEC_ID_PCM_S16BE;
            m_streamInfo.codec = "L16-Mono";
            m_streamInfo.sampleRate = 44100;
            m_streamInfo.channels = 1;
            m_streamInfo.bitrate = 705;
            break;

        case AudioCodec::AAC:
            codecId = AV_CODEC_ID_AAC_LATM;
            m_streamInfo.codec = "AAC-LATM";
            // Sample rate and channels extracted from payload
            m_streamInfo.bitrate = 128; // Default, varies
            break;

        case AudioCodec::OPUS_PRIMARY:
        case AudioCodec::OPUS_ALT:
            codecId = AV_CODEC_ID_OPUS;
            m_streamInfo.codec = "Opus";
            m_streamInfo.sampleRate = 48000; // Opus standard
            m_streamInfo.channels = 2;
            m_streamInfo.bitrate = 128;
            break;

        default:
            qWarning() << "Unknown codec for initialization";
            return false;
    }

    // Get codec descriptor
    const AVCodec* codec = avcodec_find_decoder(codecId);
    if (!codec) {
        qWarning() << "FFmpeg codec not found for ID:" << codecId;
        return false;
    }

    // Create codec context
    m_codecContext = avcodec_alloc_context3(codec);
    if (!m_codecContext) {
        qWarning() << "Failed to allocate codec context";
        return false;
    }

    // Set codec parameters
    m_codecContext->codec_id = codecId;
    m_codecContext->codec_type = AVMEDIA_TYPE_AUDIO;
    m_codecContext->sample_rate = m_streamInfo.sampleRate;
    m_codecContext->ch_layout.nb_channels = m_streamInfo.channels;

    // Open codec
    int ret = avcodec_open2(m_codecContext, codec, nullptr);
    if (ret < 0) {
        qWarning() << "Failed to open codec:" << ret;
        avcodec_free_context(&m_codecContext);
        m_codecContext = nullptr;
        return false;
    }

    qDebug() << "Audio codec initialized:" << m_streamInfo.codec
             << "SR:" << m_streamInfo.sampleRate
             << "CH:" << m_streamInfo.channels;

    return true;
}

bool AudioStreamDecoder::extractAudioParameters(const QByteArray& payload, AudioCodec codec)
{
    // This is a simplified implementation
    // In production, would parse actual codec headers

    switch (codec) {
        case AudioCodec::AAC:
            // For AAC-LATM, first two bytes may contain config
            // Format: [config][data]
            if (payload.size() >= 2) {
                // Parse AudioMuxElement (simplified)
                m_streamInfo.sampleRate = 48000; // Common default
                m_streamInfo.channels = 2;
                return true;
            }
            break;

        case AudioCodec::OPUS_PRIMARY:
        case AudioCodec::OPUS_ALT:
            m_streamInfo.sampleRate = 48000;
            m_streamInfo.channels = 2;
            return true;

        case AudioCodec::L16_STEREO:
            m_streamInfo.channels = 2;
            return true;

        case AudioCodec::L16_MONO:
            m_streamInfo.channels = 1;
            return true;

        default:
            break;
    }

    return false;
}

bool AudioStreamDecoder::decodeFrame(const QByteArray& payload)
{
    if (!m_codecContext) {
        return false;
    }

    if (payload.isEmpty()) {
        return false;
    }

    // Prepare packet for FFmpeg
    m_packet->data = reinterpret_cast<uint8_t*>(const_cast<char*>(payload.constData()));
    m_packet->size = payload.size();

    // Send packet to decoder
    int ret = avcodec_send_packet(m_codecContext, m_packet);
    if (ret < 0) {
        qWarning() << "Error sending packet to decoder:" << ret;
        m_packet->data = nullptr;
        m_packet->size = 0;
        return false;
    }

    // Receive decoded frames
    bool hasFrame = false;
    while (true) {
        ret = avcodec_receive_frame(m_codecContext, m_frame);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break; // No more frames
        }
        if (ret < 0) {
            qWarning() << "Error receiving frame from decoder:" << ret;
            m_packet->data = nullptr;
            m_packet->size = 0;
            return false;
        }

        // Process successfully decoded frame
        if (processPcmFrame()) {
            hasFrame = true;
        }
    }

    m_packet->data = nullptr;
    m_packet->size = 0;

    return hasFrame;
}

bool AudioStreamDecoder::processPcmFrame()
{
    if (!m_frame || !m_codecContext) {
        return false;
    }

    // Calculate PCM data size
    int samples = m_frame->nb_samples;
    int channels = m_frame->ch_layout.nb_channels;

    if (samples <= 0 || channels <= 0) {
        return false;
    }

    // Check buffer overflow
    size_t frameSize = samples * channels * sizeof(int16_t);
    if (frameSize > MAX_PCM_BUFFER) {
        qWarning() << "PCM frame too large, dropping frame";
        return false;
    }
    if (m_pcmBuffer.size() + frameSize > MAX_PCM_BUFFER) {
        const int overflow = static_cast<int>(m_pcmBuffer.size() + frameSize - MAX_PCM_BUFFER);
        if (overflow > 0 && overflow < m_pcmBuffer.size()) {
            m_pcmBuffer.remove(0, overflow);
        } else {
            m_pcmBuffer.clear();
        }
    }

    // Copy PCM data from frame
    // Assuming frame data is already in 16-bit signed format (S16)
    if (m_frame->format == AV_SAMPLE_FMT_S16 ||
        m_frame->format == AV_SAMPLE_FMT_S16P) {

        int linesize = m_frame->linesize[0];

        if (m_frame->format == AV_SAMPLE_FMT_S16P) {
            // Planar format - need to interleave channels
            for (int s = 0; s < samples; ++s) {
                for (int c = 0; c < channels; ++c) {
                    const int16_t* data = reinterpret_cast<const int16_t*>(m_frame->extended_data[c]);
                    int16_t sample = data[s];
                    m_pcmBuffer.append(reinterpret_cast<const char*>(&sample), sizeof(int16_t));
                }
            }
        } else if (m_frame->format == AV_SAMPLE_FMT_S16) {
            // Already interleaved
            const uint8_t* srcData = m_frame->data[0];
            m_pcmBuffer.append(reinterpret_cast<const char*>(srcData), frameSize);
        }

        return true;
    }

    // Unsupported sample format
    qWarning() << "Unsupported sample format:" << m_frame->format;
    return false;
}

void AudioStreamDecoder::updateSequenceTracking(quint16 seqNum)
{
    if (!m_hasSeqNum) {
        m_lastSeqNum = seqNum;
        m_hasSeqNum = true;
        return;
    }

    quint16 expected = m_lastSeqNum + 1;
    if (seqNum != expected) {
        // Packet loss detected
        int lost = (seqNum - expected) & 0xFFFF;
        if (lost > 0 && lost < 5000) { // Sanity check
            m_streamInfo.packetsLost += lost;
        }
    }

    m_lastSeqNum = seqNum;
}

bool AudioStreamDecoder::isFrameBoundary(bool marker) const
{
    return marker;
}

void AudioStreamDecoder::cleanupCodec()
{
    if (m_codecContext) {
        avcodec_free_context(&m_codecContext);
        m_codecContext = nullptr;
    }
}

bool AudioStreamDecoder::convertToPcmFormat()
{
    // In current implementation, we already ensure S16 format
    // This method is for future sample rate conversion or other transformations
    return true;
}

} // namespace nccs
