#pragma once

#include "AudioVideoSyncModels.h"
#include <QByteArray>
#include <QVector>
#include <QMap>
#include <memory>

// Forward declarations for FFmpeg
struct AVCodecContext;
struct AVFrame;
struct AVPacket;

namespace nccs {

/**
 * @class AudioStreamDecoder
 *
 * @brief Decodes audio streams from RTP packets using FFmpeg.
 *
 * Supports multiple audio codecs:
 * - AAC (payload type 97, RFC 3640 with LATM framing)
 * - Opus (payload type 111, 120, RFC 7587)
 * - PCMU/G.711µ-law (payload type 0)
 * - PCMA/G.711A-law (payload type 8)
 * - L16/PCM (payload type 96/10)
 *
 * Architecture:
 * - Lazy initialization: AVCodecContext created on first valid packet
 * - Fragment accumulation: Handles fragmented RTP packets (e.g., AAC-LATM)
 * - Frame-level decoding: Triggers on marker bit detection
 * - Thread-unsafe: Caller must ensure single-threaded access
 *
 * Performance:
 * - Single packet processing: < 1ms (excluding actual decode)
 * - PCM buffer limit: 5MB (1 second of stereo 48kHz audio)
 * - Memory efficient: Minimal copying of audio data
 *
 * Error Handling:
 * - Invalid payload types silently skipped
 * - Decode failures counted in packetsLost
 * - Memory overflow detected and handled gracefully
 */
class AudioStreamDecoder {
public:
    // Codec identifiers matching RTP payload types
    enum class AudioCodec {
        PCMU = 0,           // G.711 µ-law
        G722 = 9,           // G.722
        L16_STEREO = 10,    // L16 stereo
        L16_MONO = 11,      // L16 mono
        PCMA = 8,           // G.711 A-law
        AAC = 97,           // AAC-LATM
        OPUS_PRIMARY = 111, // Opus (standard)
        OPUS_ALT = 120      // Opus (alternative)
    };

    AudioStreamDecoder();
    ~AudioStreamDecoder();

    // Non-copyable
    AudioStreamDecoder(const AudioStreamDecoder&) = delete;
    AudioStreamDecoder& operator=(const AudioStreamDecoder&) = delete;

    /**
     * @brief Add an RTP audio packet for decoding.
     *
     * Processes RTP payload based on payload type. Accumulates fragmented
     * packets and triggers decoding on marker bit (end of frame).
     *
     * @param rtpPayload RTP payload data (without RTP header)
     * @param payloadType RTP payload type (0, 8, 97, 111, 120, etc.)
     * @param rtpTimestamp RTP timestamp from RTP header
     * @param seqNum RTP sequence number for loss detection
     * @return true if decode succeeded or packet was buffered, false on critical error
     *
     * Thread safety: NOT thread-safe. Caller must synchronize access.
     */
    bool addRtpPacket(const QByteArray& rtpPayload, int payloadType,
                      quint32 rtpTimestamp, quint16 seqNum);

    /**
     * @brief Get current audio stream metadata and statistics.
     *
     * @return AudioStreamInfo with codec, sample rate, channels, and statistics.
     *         Returns default info if no valid packets received yet.
     */
    AudioStreamInfo getAudioStreamInfo() const;

    /**
     * @brief Get accumulated PCM audio data.
     *
     * Returns decoded PCM data in interleaved format (stereo: L, R, L, R, ...).
     * PCM samples are 16-bit signed integers (int16_t).
     *
     * @return QByteArray containing PCM data. Empty if no data available.
     */
    QByteArray getPcmBuffer() const;

    /**
     * @brief Clear PCM buffer without affecting stream state.
     *
     * Removes decoded audio data but keeps codec context and statistics.
     * Allows reusing the decoder for continuous streams.
     */
    void clearPcmBuffer();

    /**
     * @brief Reset decoder to initial state.
     *
     * Clears all buffers, codec context, and resets statistics.
     * Used when switching streams or reconnecting.
     */
    void reset();

private:
    // Constants
    static constexpr size_t MAX_PCM_BUFFER = 5 * 1024 * 1024;  // 5 MB
    static constexpr size_t MAX_RTP_FRAGMENT = 64 * 1024;      // 64 KB per fragment
    static constexpr size_t MAX_AAC_FRAGMENT_BUFFER = 64 * 1024;
    static constexpr quint16 INVALID_SEQ_NUM = static_cast<quint16>(-1);

    // FFmpeg codec context (lazily initialized)
    AVCodecContext* m_codecContext = nullptr;
    AVFrame* m_frame = nullptr;
    AVPacket* m_packet = nullptr;

    // Stream state
    AudioCodec m_currentCodec = AudioCodec::PCMU;
    AudioStreamInfo m_streamInfo;

    // Fragment accumulation (for fragmented payloads like AAC-LATM)
    QByteArray m_fragmentBuffer;
    bool m_isFirstFragment = true;

    // Decoded audio buffer
    QByteArray m_pcmBuffer;

    // Sequence tracking
    quint16 m_lastSeqNum = INVALID_SEQ_NUM;
    bool m_hasSeqNum = false;

    // Private helper methods

    /**
     * @brief Identify codec from payload type.
     * @return AudioCodec enum value
     */
    AudioCodec payloadTypeToCodec(int payloadType);

    /**
     * @brief Initialize FFmpeg codec context for given codec.
     *
     * Called lazily on first valid packet. Sets up decoder with
     * appropriate sample rate and channels.
     *
     * @return true if initialization succeeded, false on error
     */
    bool initializeCodec();

    /**
     * @brief Decode a complete audio frame.
     *
     * Feeds packet data to avcodec_send_packet and retrieves
     * decoded frames via avcodec_receive_frame.
     *
     * @param payload Frame payload data
     * @return true if decode succeeded
     */
    bool decodeFrame(const QByteArray& payload);

    /**
     * @brief Process decoded audio frame into PCM buffer.
     *
     * Converts AVFrame data to 16-bit PCM and appends to m_pcmBuffer.
     * Respects MAX_PCM_BUFFER limit.
     *
     * @return true if frame processed successfully
     */
    bool processPcmFrame();

    /**
     * @brief Extract audio parameters from payload for codec detection.
     *
     * For codecs like AAC, extracts sample rate and channels from
     * payload header or first packet.
     *
     * @param payload Payload data
     * @param codec Codec type
     * @return true if parameters extracted
     */
    bool extractAudioParameters(const QByteArray& payload, AudioCodec codec);

    /**
     * @brief Detect frame boundary from RTP marker bit.
     *
     * @param marker RTP marker bit value
     * @return true if this indicates end of frame
     */
    bool isFrameBoundary(bool marker) const;

    /**
     * @brief Update sequence number and detect packet loss.
     *
     * @param seqNum Current sequence number
     */
    void updateSequenceTracking(quint16 seqNum);

    /**
     * @brief Clean up FFmpeg resources.
     */
    void cleanupCodec();

    /**
     * @brief Copy and resample if needed to match expected format.
     *
     * Ensures output is always 16-bit signed PCM.
     *
     * @return true if conversion succeeded
     */
    bool convertToPcmFormat();
};

} // namespace nccs
