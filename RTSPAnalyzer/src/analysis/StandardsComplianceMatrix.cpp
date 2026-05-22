#include "analysis/StandardsComplianceMatrix.h"

#include <algorithm>

namespace nccs {

namespace {

QString headerValue(const QMap<QString, QString>& headers, const QString& name)
{
    const QString lowered = name.toLower();
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        if (it.key().toLower() == lowered) {
            return it.value();
        }
    }
    return {};
}

bool hasHeader(const QMap<QString, QString>& headers, const QString& name)
{
    return !headerValue(headers, name).isEmpty();
}

bool hasMethod(const QVector<SignalingRecord>& records, const QString& method)
{
    return std::any_of(records.begin(), records.end(), [&](const SignalingRecord& record) {
        return record.method.compare(method, Qt::CaseInsensitive) == 0;
    });
}

bool hasKeepAlive(const QVector<SignalingRecord>& records)
{
    return std::any_of(records.begin(), records.end(), [](const SignalingRecord& record) {
        return record.method.compare("GET_PARAMETER", Qt::CaseInsensitive) == 0 ||
               record.method.compare("OPTIONS", Qt::CaseInsensitive) == 0;
    });
}

bool hasValidStatusCodes(const QVector<SignalingRecord>& records)
{
    return std::all_of(records.begin(), records.end(), [](const SignalingRecord& record) {
        return record.statusCode == 0 || (record.statusCode >= 100 && record.statusCode < 600);
    });
}

bool hasMonotonicCSeq(const QVector<SignalingRecord>& records)
{
    int last = -1;
    for (const auto& record : records) {
        const QString value = headerValue(record.headers, "CSeq");
        if (value.isEmpty()) {
            continue;
        }
        bool ok = false;
        const int current = value.toInt(&ok);
        if (!ok) {
            return false;
        }
        if (last >= 0 && current < last) {
            return false;
        }
        last = current;
    }
    return true;
}

bool allRecordsHaveHeader(const QVector<SignalingRecord>& records, const QString& name)
{
    bool foundAny = false;
    for (const auto& record : records) {
        if (record.method.isEmpty() && record.statusCode == 0) {
            continue;
        }
        foundAny = true;
        if (!hasHeader(record.headers, name)) {
            return false;
        }
    }
    return foundAny;
}

const SDPMediaDesc* firstMediaByType(const SDPInfo& sdpInfo, const QString& mediaType)
{
    for (const auto& media : sdpInfo.mediaStreams) {
        if (media.mediaType.compare(mediaType, Qt::CaseInsensitive) == 0) {
            return &media;
        }
    }
    return nullptr;
}

QString joinedMissing(const QStringList& values)
{
    return values.isEmpty() ? QString("none") : values.join(", ");
}

bool hasAllMandatorySdpLines(const SDPInfo& sdpInfo, QString* evidence)
{
    bool hasVersion = false;
    bool hasOrigin = false;
    bool hasSessionName = false;
    bool hasConnection = false;
    bool hasTiming = false;
    bool hasMedia = false;

    for (const auto& line : sdpInfo.rawLines) {
        hasVersion |= line.startsWith("v=");
        hasOrigin |= line.startsWith("o=");
        hasSessionName |= line.startsWith("s=");
        hasConnection |= line.startsWith("c=");
        hasTiming |= line.startsWith("t=");
        hasMedia |= line.startsWith("m=");
    }

    QStringList missing;
    if (!hasVersion) missing << "v=";
    if (!hasOrigin) missing << "o=";
    if (!hasSessionName) missing << "s=";
    if (!hasConnection) missing << "c=";
    if (!hasTiming) missing << "t=";
    if (!hasMedia) missing << "m=";

    if (evidence) {
        *evidence = missing.isEmpty()
            ? QString("All mandatory SDP lines present (%1 raw lines)").arg(sdpInfo.rawLines.size())
            : QString("Missing mandatory SDP lines: %1").arg(joinedMissing(missing));
    }
    return missing.isEmpty();
}

QString formatTransportEvidence(const QVector<RTPStats>& samples)
{
    if (samples.isEmpty()) {
        return "No RTP samples collected yet";
    }

    const RTPStats& last = samples.last();
    const double lossRate = (last.totalPackets + last.lostPackets) > 0
        ? (static_cast<double>(last.lostPackets) * 100.0 / static_cast<double>(last.totalPackets + last.lostPackets))
        : 0.0;

    return QString("packets=%1, loss=%2%%, jitter=%3 ms, bitrate=%4 kbps")
        .arg(last.totalPackets)
        .arg(QString::number(lossRate, 'f', 2))
        .arg(QString::number(last.jitterMs, 'f', 2))
        .arg(QString::number(last.bitrateKbps, 'f', 1));
}

QString parameterSetEvidence(const SDPMediaDesc* media, const QVector<NALUInfo>& history, bool hevc)
{
    int spsCount = 0;
    int ppsCount = 0;
    int vpsCount = 0;
    int idrCount = 0;
    for (const auto& nalu : history) {
        if (nalu.type == NALUType::SPS) ++spsCount;
        if (nalu.type == NALUType::PPS) ++ppsCount;
        if (nalu.type == NALUType::VPS) ++vpsCount;
        if (nalu.type == NALUType::IDR) ++idrCount;
    }

    QStringList parts;
    if (media) {
        if (hevc) {
            parts << QString("SDP sprop-vps=%1").arg(media->attributes.contains("sprop-vps") ? "yes" : "no");
            parts << QString("sprop-sps=%1").arg(media->attributes.contains("sprop-sps") ? "yes" : "no");
            parts << QString("sprop-pps=%1").arg(media->attributes.contains("sprop-pps") ? "yes" : "no");
        } else {
            parts << QString("SDP sprop-parameter-sets=%1").arg(media->spropParameterSets.isEmpty() ? "no" : "yes");
            parts << QString("profile-level-id=%1").arg(media->profileLevelId.isEmpty() ? "missing" : media->profileLevelId);
        }
    }
    parts << QString("in-band VPS/SPS/PPS=%1/%2/%3").arg(vpsCount).arg(spsCount).arg(ppsCount);
    parts << QString("IDR frames=%1").arg(idrCount);
    return parts.join(", ");
}

void addRow(QVector<ComplianceMatrixRow>& rows,
            const QString& dimension,
            const QString& checkpoint,
            const QString& standard,
            const QString& evidence,
            double score,
            bool failed)
{
    rows.push_back({dimension, checkpoint, standard, evidence, score, failed});
}

} // namespace

QVector<ComplianceMatrixRow> buildComplianceMatrix(const ComplianceMatrixContext& ctx)
{
    QVector<ComplianceMatrixRow> rows;
    const auto& records = ctx.signalingRecords;
    const auto& sdpInfo = ctx.sdpInfo;
    const auto* videoMedia = firstMediaByType(sdpInfo, "video");
    const auto* audioMedia = firstMediaByType(sdpInfo, "audio");

    const bool optionsSeen = hasMethod(records, "OPTIONS");
    const bool describeSeen = hasMethod(records, "DESCRIBE");
    const bool setupSeen = hasMethod(records, "SETUP");
    const bool playSeen = hasMethod(records, "PLAY");
    const bool teardownSeen = hasMethod(records, "TEARDOWN");
    const bool keepAliveSeen = hasKeepAlive(records);
    const bool cseqComplete = allRecordsHaveHeader(records, "CSeq");
    const bool cseqMonotonic = hasMonotonicCSeq(records);
    const bool statusCodesValid = hasValidStatusCodes(records);

    bool hasSessionHeader = false;
    bool hasTransportHeader = false;
    bool hasDescribeSdp = false;
    for (const auto& record : records) {
        hasSessionHeader |= hasHeader(record.headers, "Session");
        if (record.method.compare("SETUP", Qt::CaseInsensitive) == 0 || hasHeader(record.headers, "Transport")) {
            hasTransportHeader |= hasHeader(record.headers, "Transport");
        }
        const QString contentType = headerValue(record.headers, "Content-Type");
        if (contentType.contains("application/sdp", Qt::CaseInsensitive) || !record.rawBody.isEmpty()) {
            hasDescribeSdp = true;
        }
    }

    addRow(rows, "Signaling", "OPTIONS handshake", "RFC 2326 Section 10.1",
           optionsSeen ? "OPTIONS observed in signaling trace" : "OPTIONS not observed in captured session",
           optionsSeen ? 100.0 : 0.0, !optionsSeen);
    addRow(rows, "Signaling", "DESCRIBE request", "RFC 2326 Section 10.2",
           describeSeen ? "DESCRIBE observed and SDP negotiation path entered" : "DESCRIBE not observed",
           describeSeen ? 100.0 : 0.0, !describeSeen);
    addRow(rows, "Signaling", "DESCRIBE returns SDP", "RFC 2326 Section 10.2 + RFC 4566",
           hasDescribeSdp ? QString("SDP body/Content-Type detected, media streams=%1").arg(sdpInfo.mediaStreams.size())
                          : "No SDP body or application/sdp response detected",
           hasDescribeSdp ? ctx.compliance.sdpStandard : 0.0, !hasDescribeSdp);
    addRow(rows, "Signaling", "SETUP transport negotiation", "RFC 2326 Section 10.4 + Section 12.39",
           setupSeen ? (hasTransportHeader ? "SETUP observed with Transport header evidence"
                                           : "SETUP observed but Transport header was not captured")
                     : "SETUP not observed",
           (setupSeen && hasTransportHeader) ? 100.0 : 0.0, !(setupSeen && hasTransportHeader));
    addRow(rows, "Signaling", "PLAY transition", "RFC 2326 Section 10.5",
           playSeen ? "PLAY observed; media session transitioned to playback" : "PLAY not observed",
           playSeen ? 100.0 : 0.0, !playSeen);
    addRow(rows, "Signaling", "Session identifier continuity", "RFC 2326 Section 12.37",
           hasSessionHeader ? "Session header captured on RTSP exchange" : "Session header not captured",
           hasSessionHeader ? 100.0 : 0.0, !hasSessionHeader);
    addRow(rows, "Signaling", "CSeq header completeness", "RFC 2326 Section 12.17",
           cseqComplete ? "All captured RTSP messages contain CSeq" : "At least one captured message is missing CSeq",
           cseqComplete ? 100.0 : 0.0, !cseqComplete);
    addRow(rows, "Signaling", "CSeq monotonic progression", "RFC 2326 Section 12.17",
           cseqMonotonic ? "Observed CSeq values are monotonic" : "Observed CSeq values are non-monotonic",
           cseqMonotonic ? 100.0 : 0.0, !cseqMonotonic);
    addRow(rows, "Signaling", "RTSP status code validity", "RFC 2326 Section 11",
           statusCodesValid ? "All response codes are in the 1xx-5xx range" : "Invalid RTSP response code detected",
           statusCodesValid ? 100.0 : 0.0, !statusCodesValid);
    addRow(rows, "Signaling", "Session close or keep-alive", "RFC 2326 Sections 10.7/10.8",
           teardownSeen ? "TEARDOWN observed"
                        : (keepAliveSeen ? "Keep-alive traffic observed (OPTIONS/GET_PARAMETER)" : "Neither TEARDOWN nor keep-alive traffic was observed"),
           (teardownSeen || keepAliveSeen || !playSeen) ? 100.0 : 30.0,
           !(teardownSeen || keepAliveSeen || !playSeen));

    QString sdpEvidence;
    const bool sdpMandatory = hasAllMandatorySdpLines(sdpInfo, &sdpEvidence);
    addRow(rows, "SDP", "Mandatory session lines", "RFC 4566 Sections 5.1-5.14",
           sdpEvidence, sdpMandatory ? 100.0 : 0.0, !sdpMandatory);

    bool controlComplete = !sdpInfo.mediaStreams.isEmpty();
    bool rtpmapComplete = !sdpInfo.mediaStreams.isEmpty();
    bool transportProfileComplete = !sdpInfo.mediaStreams.isEmpty();
    QStringList controlMissing;
    QStringList rtpmapMissing;
    QStringList transportMissing;
    for (const auto& media : sdpInfo.mediaStreams) {
        if (media.controlUrl.isEmpty()) {
            controlComplete = false;
            controlMissing << media.mediaType;
        }
        if (media.codec.isEmpty() || media.clockRate <= 0) {
            rtpmapComplete = false;
            rtpmapMissing << media.mediaType;
        }
        if (!media.transport.startsWith("RTP/AVP", Qt::CaseInsensitive) &&
            !media.transport.startsWith("RTP/SAVP", Qt::CaseInsensitive) &&
            !media.transport.startsWith("RTP/AVPF", Qt::CaseInsensitive) &&
            !media.transport.startsWith("RTP/SAVPF", Qt::CaseInsensitive)) {
            transportProfileComplete = false;
            transportMissing << QString("%1(%2)").arg(media.mediaType, media.transport);
        }
    }

    addRow(rows, "SDP", "Per-media control attribute", "RTSP Appendix C.1.1 / common a=control usage",
           controlComplete ? "Every media description exposes a control URL"
                           : QString("Missing a=control on media types: %1").arg(joinedMissing(controlMissing)),
           controlComplete ? 100.0 : 0.0, !controlComplete);
    addRow(rows, "SDP", "RTPMAP and clock declaration", "RFC 4566 Section 6 / payload format mapping",
           rtpmapComplete ? "All media descriptions expose codec and clock rate"
                          : QString("Missing codec or clock rate on media types: %1").arg(joinedMissing(rtpmapMissing)),
           rtpmapComplete ? 100.0 : 0.0, !rtpmapComplete);
    addRow(rows, "SDP", "Transport profile declaration", "RFC 4566 media description / RTP profile",
           transportProfileComplete ? "Media transport profiles are RTP-compatible"
                                    : QString("Unexpected media transport profiles: %1").arg(joinedMissing(transportMissing)),
           transportProfileComplete ? 100.0 : 0.0, !transportProfileComplete);

    if (videoMedia) {
        const bool videoClockOk = videoMedia->clockRate == 90000;
        addRow(rows, "SDP", "Video RTP clock rate", "RFC 6184 / RFC 7798 payload clocking",
               QString("video codec=%1, payload=%2, clock=%3")
                   .arg(videoMedia->codec.isEmpty() ? QString("unknown") : videoMedia->codec)
                   .arg(videoMedia->payloadType)
                   .arg(videoMedia->clockRate),
               videoClockOk ? 100.0 : 0.0, !videoClockOk);
    }

    if (audioMedia) {
        const bool audioMapOk = !audioMedia->codec.isEmpty() && audioMedia->clockRate > 0;
        addRow(rows, "Audio", "Audio payload mapping", "RFC 4566 / RTP payload mapping",
               QString("audio codec=%1, payload=%2, clock=%3")
                   .arg(audioMedia->codec.isEmpty() ? QString("unknown") : audioMedia->codec)
                   .arg(audioMedia->payloadType)
                   .arg(audioMedia->clockRate),
               audioMapOk ? 100.0 : 0.0, !audioMapOk);
    }

    if (videoMedia && videoMedia->codec.compare("H264", Qt::CaseInsensitive) == 0) {
        const bool sdpParams = !videoMedia->spropParameterSets.isEmpty();
        bool inBandSps = false;
        bool inBandPps = false;
        for (const auto& nalu : ctx.gopHistory) {
            inBandSps |= nalu.type == NALUType::SPS;
            inBandPps |= nalu.type == NALUType::PPS;
        }
        const bool pass = sdpParams || (inBandSps && inBandPps);
        addRow(rows, "Codec", "H.264 parameter-set carriage", "RFC 6184 (sprop-parameter-sets / in-band SPS PPS)",
               parameterSetEvidence(videoMedia, ctx.gopHistory, false),
               pass ? ctx.codec.naluCompliance : 0.0, !pass);
    }

    if (videoMedia && (videoMedia->codec.compare("H265", Qt::CaseInsensitive) == 0 ||
                       videoMedia->codec.compare("HEVC", Qt::CaseInsensitive) == 0)) {
        const bool sdpVps = videoMedia->attributes.contains("sprop-vps");
        const bool sdpSps = videoMedia->attributes.contains("sprop-sps");
        const bool sdpPps = videoMedia->attributes.contains("sprop-pps");
        bool inBandVps = false;
        bool inBandSps = false;
        bool inBandPps = false;
        for (const auto& nalu : ctx.gopHistory) {
            inBandVps |= nalu.type == NALUType::VPS;
            inBandSps |= nalu.type == NALUType::SPS;
            inBandPps |= nalu.type == NALUType::PPS;
        }
        const bool pass = (sdpVps && sdpSps && sdpPps) || (inBandVps && inBandSps && inBandPps);
        addRow(rows, "Codec", "H.265 parameter-set carriage", "RFC 7798 (sprop-vps / sprop-sps / sprop-pps or in-band VPS SPS PPS)",
               parameterSetEvidence(videoMedia, ctx.gopHistory, true),
               pass ? ctx.codec.naluCompliance : 0.0, !pass);
    }

    addRow(rows, "Codec", "GOP and keyframe stability", "Decoder interoperability / keyframe cadence",
           QString("gopStability=%1, avgGop=%2 ms, timing=%3")
               .arg(QString::number(ctx.gopMetrics.gopStability, 'f', 1))
               .arg(QString::number(ctx.gopMetrics.avgGopLengthMs, 'f', 1))
               .arg(QString::number(ctx.gopMetrics.timingScore, 'f', 1)),
           ctx.codec.overallScore,
           ctx.gopMetrics.gopStability < 60.0 || ctx.gopMetrics.timingScore < 60.0);
    addRow(rows, "Codec", "NALU compliance history", "In-band NALU inspection",
           QString("naluCompliance=%1, missingParamSets=%2, mode=%3")
               .arg(QString::number(ctx.codec.naluCompliance, 'f', 1))
               .arg(ctx.codec.missingSpsPpsCount)
               .arg(static_cast<int>(ctx.codec.transmissionMode)),
           ctx.codec.naluCompliance,
           ctx.codec.naluCompliance < 60.0);

    const bool transportHealthy = ctx.transport.packetLossRate <= 3.0 && ctx.transport.jitterMs <= 50.0;
    addRow(rows, "Transport", "RTP loss and jitter envelope", "RFC 3550 sequence/jitter observation",
           formatTransportEvidence(ctx.qosSamples),
           ctx.transport.overallScore, !transportHealthy);

    const bool rttObserved = std::any_of(ctx.qosSamples.begin(), ctx.qosSamples.end(), [](const RTPStats& stats) {
        return stats.rttMs > 0.0 || stats.lastNTPTimestampMs > 0;
    });
    addRow(rows, "Transport", "RTCP / RTT observability", "RFC 3550 RTCP timing feedback",
           rttObserved ? "RTT or RTCP timing evidence observed in QoS samples"
                       : "No RTT / RTCP timing evidence observed yet",
           rttObserved ? 100.0 : 20.0, !rttObserved);

    addRow(rows, "Transport", "Protocol anomaly register", "Analyzer anomaly rules + transport heuristics",
           ctx.anomalies.isEmpty()
               ? "No active protocol anomalies recorded"
               : QString("%1 anomaly records captured").arg(ctx.anomalies.size()),
           ctx.compliance.rtpCompliance,
           !ctx.anomalies.isEmpty());

    return rows;
}

} // namespace nccs
