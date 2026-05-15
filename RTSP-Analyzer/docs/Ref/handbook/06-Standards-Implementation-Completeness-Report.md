# RTSP / SDP / RTP / H.264 / H.265 Standards Implementation Completeness Report

Last updated: 2026-05-13

## Scope

This report maps the current `RTSPAnalyzer` implementation against the main standards that matter to the product:
- RTSP control-plane compliance
- SDP session-description completeness
- RTP transport observability
- H.264 payload / parameter-set handling
- H.265 / HEVC payload / parameter-set handling

The goal is not only to say "supported" or "unsupported", but to show:
- which standard clause is being checked
- where the code implements or inspects it
- what runtime evidence is collected
- where the current implementation is still partial

## Primary Standards

### RTSP

- RFC 2326 Section 10.1 `OPTIONS`
- RFC 2326 Section 10.2 `DESCRIBE`
- RFC 2326 Section 10.4 `SETUP`
- RFC 2326 Section 10.5 `PLAY`
- RFC 2326 Section 10.7 `TEARDOWN`
- RFC 2326 Section 12.17 `CSeq`
- RFC 2326 Section 12.37 `Session`
- RFC 2326 Section 12.39 `Transport`
- RFC 2326 Appendix C.1.1 `Control URL`

### SDP

- RFC 4566 session-description grammar
- RFC 4566 Sections 5.1-5.4 `v=`, `o=`, `s=`
- RFC 4566 connection-field rule: a `c=` field must be present at session-level or in every media description
- RFC 4566 `t=` timing field
- RFC 4566 `m=` media descriptions

### RTP

- RFC 3550 sequence/loss/jitter observation
- RFC 3550 interarrival jitter algorithm

### H.264

- RFC 6184 `a=rtpmap:<pt> H264/90000`
- RFC 6184 `sprop-parameter-sets`
- RFC 6184 fallback to in-band parameter-set transport when out-of-band negotiation is not used

### H.265 / HEVC

- RFC 7798 `a=rtpmap:<pt> H265/90000`
- RFC 7798 `sprop-vps`, `sprop-sps`, `sprop-pps`
- RFC 7798 rule that decoders must be prepared to use the advertised parameter sets, otherwise parameter sets must be transported in-band

## Evidence Model

The current implementation collects evidence from four places:

1. RTSP signaling records
   - source: `RTSPAnalyzerThread`
   - objects: `SignalingRecord`
   - evidence: method, status code, headers, body, latency

2. SDP parse result
   - source: `SDPParser`
   - objects: `SDPInfo`, `SDPMediaDesc`
   - evidence: session-level lines, media-level transport, payload type, codec, clock rate, control URL, FMTP parameters

3. RTP / QoS samples
   - source: `RTSPAnalyzerThread` and probe summary
   - objects: `RTPStats`, `ProbeSummary`
   - evidence: packet count, loss, disorder, jitter, bitrate, RTT-related timing fields

4. NALU / GOP history
   - source: `NALUParser`, GOP logic, frame callbacks
   - objects: `NALUInfo`, `GOPMetrics`
   - evidence: SPS/PPS/VPS presence, IDR cadence, timing smoothness, compliance error flags

## Standards Matrix

| Domain | Standard Clause | Current Implementation | Runtime Evidence | Status |
|---|---|---|---|---|
| RTSP | RFC 2326 10.1 OPTIONS | detected in `ComplianceScorer` and compliance matrix builder | signaling method trace | Implemented |
| RTSP | RFC 2326 10.2 DESCRIBE | detected and tied to SDP evidence | method trace, `Content-Type`, SDP body, parsed media count | Implemented |
| RTSP | RFC 2326 10.4 SETUP | detected and validated with `Transport` header | SETUP method, Transport header capture | Implemented |
| RTSP | RFC 2326 10.5 PLAY | detected in signaling trace | PLAY request/response | Implemented |
| RTSP | RFC 2326 10.7 TEARDOWN | detected when present, treated as recommended if absent | TEARDOWN trace | Partial |
| RTSP | RFC 2326 12.17 CSeq | completeness and monotonicity checked | per-record header extraction | Implemented |
| RTSP | RFC 2326 12.37 Session | session header presence checked | per-record header extraction | Implemented |
| RTSP | RFC 2326 12.39 Transport | SETUP transport evidence checked | header capture and matrix evidence | Implemented |
| SDP | RFC 4566 mandatory structure | `v/o/s/c/t/m` presence checked | raw SDP lines, parser output | Implemented |
| SDP | RFC 4566 per-media transport and rtpmap | transport profile and clock rate checked | `SDPMediaDesc.transport`, `codec`, `clockRate` | Implemented |
| SDP | RTSP Appendix C.1.1 control URL | `a=control` captured and checked | `SDPMediaDesc.controlUrl` | Implemented |
| RTP | RFC 3550 jitter/loss observation | analyzer and matrix inspect loss/jitter samples | `RTPStats`, `ProbeSummary` | Implemented |
| H.264 | RFC 6184 `H264/90000` | video clock-rate and codec mapping checked | SDP media description | Implemented |
| H.264 | RFC 6184 `sprop-parameter-sets` | SDP FMTP parser extracts and matrix validates | SDP fmtp attributes | Implemented |
| H.264 | RFC 6184 in-band fallback | NALU history inspected for SPS/PPS | `NALUInfo` history | Implemented |
| H.265 | RFC 7798 `H265/90000` | video clock-rate and codec mapping checked | SDP media description | Implemented |
| H.265 | RFC 7798 `sprop-vps/sps/pps` | FMTP parser extracts and matrix validates | SDP attributes map | Implemented |
| H.265 | RFC 7798 in-band fallback | NALU history inspected for VPS/SPS/PPS | `NALUInfo` history | Implemented |

## Clause-by-Clause Mapping

### 1. RTSP method/state completeness

#### RFC 2326 Section 10.1 OPTIONS

Source:
- RFC 2326 lists `OPTIONS` under method definitions and uses it as a capability query.

Implementation:
- checked in `src/analysis/ComplianceScorer.cpp`
- surfaced in `src/analysis/StandardsComplianceMatrix.cpp`

Evidence:
- `SignalingRecord.method == "OPTIONS"`

Current assessment:
- implemented as an observed-method check
- not yet validated against `Public` header completeness

#### RFC 2326 Section 10.2 DESCRIBE

Source:
- RFC 2326 Section 10.2 defines `DESCRIBE` as the presentation-description retrieval method.

Implementation:
- method presence checked in `ComplianceScorer`
- SDP evidence linked in standards matrix

Evidence:
- `DESCRIBE` seen in signaling
- `Content-Type: application/sdp` or non-empty response body
- `SDPInfo.mediaStreams`

Current assessment:
- implemented
- highly persuasive when both signaling and parsed SDP are present

#### RFC 2326 Section 10.4 SETUP and Section 12.39 Transport

Source:
- RFC 2326 Section 10.4 defines `SETUP`
- RFC 2326 Section 12.39 defines `Transport`

Implementation:
- SETUP presence checked
- `Transport` header checked on SETUP path

Evidence:
- `SignalingRecord.method == "SETUP"`
- `headers["Transport"]`

Current assessment:
- implemented
- strong evidence because it uses concrete control-plane headers

#### RFC 2326 Section 10.5 PLAY

Implementation:
- PLAY observed in `SignalingRecord.method`

Evidence:
- request/response trace

Current assessment:
- implemented

#### RFC 2326 Section 12.17 CSeq

Source:
- RFC 2326 Section 12.17 defines `CSeq`

Implementation:
- header presence checked
- monotonic progression checked in standards matrix

Evidence:
- per-message `CSeq` header extraction

Current assessment:
- implemented
- this is stronger than the earlier version because it now checks ordering, not only existence

#### RFC 2326 Section 12.37 Session

Implementation:
- session header presence is checked across signaling

Evidence:
- `headers["Session"]`

Current assessment:
- implemented

### 2. SDP structure completeness

#### RFC 4566 session-description grammar

Source:
- RFC 4566 shows the session-description skeleton, including `v=`, `o=`, `s=`, `c=`, `t=`, and `m=`
- the RFC explicitly notes `s=` must appear once and the connection field must be present at session-level or in every media description

Implementation:
- `SDPParser` parses raw lines and media descriptions
- standards matrix verifies mandatory lines and per-media attributes

Evidence:
- `SDPInfo.rawLines`
- `SDPMediaDesc`

Current assessment:
- implemented for the major structural fields
- not yet a full grammar validator for every optional attribute

#### RTSP Appendix C.1.1 control URL

Source:
- RFC 2326 Appendix C.1.1 defines control URL use in RTSP session descriptions

Implementation:
- `SDPParser::parseControlAttribute`
- standards matrix checks `controlUrl`

Evidence:
- `SDPMediaDesc.controlUrl`

Current assessment:
- implemented

### 3. RTP transport evidence

#### RFC 3550 jitter/loss observation

Source:
- RFC 3550 defines interarrival jitter estimation and RTP/RTCP transport observability

Implementation:
- `RTSPAnalyzerThread` updates `RTPStats`
- standards matrix reports packet count, loss, jitter, bitrate

Evidence:
- `RTPStats.totalPackets`
- `RTPStats.lostPackets`
- `RTPStats.jitterMs`
- `ProbeSummary`

Current assessment:
- implemented
- RTCP-specific richness is still lighter than a dedicated RTCP report decoder dashboard

### 4. H.264 / AVC payload completeness

#### RFC 6184 `H264/90000`

Source:
- SDP examples in RFC 6184 use `a=rtpmap:<pt> H264/90000`

Implementation:
- parser stores codec and clock rate
- matrix validates video clock-rate expectations

Evidence:
- `SDPMediaDesc.codec`
- `SDPMediaDesc.clockRate`

Current assessment:
- implemented

#### RFC 6184 `sprop-parameter-sets`

Source:
- RFC 6184 uses `sprop-parameter-sets` in SDP examples and negotiation text

Implementation:
- `SDPParser::parseFmtpAttribute`
- matrix validates either SDP parameter sets or in-band SPS/PPS

Evidence:
- `SDPMediaDesc.spropParameterSets`
- `NALUInfo` history for SPS/PPS

Current assessment:
- implemented
- persuasive because it combines out-of-band and in-band proof

### 5. H.265 / HEVC payload completeness

#### RFC 7798 `sprop-vps`, `sprop-sps`, `sprop-pps`

Source:
- RFC 7798 states the answerer must be prepared to use `sprop-vps`, `sprop-sps`, and `sprop-pps`; otherwise parameter sets must be transported in-band

Implementation:
- `SDPParser::parseFmtpAttribute` stores `sprop-vps/sps/pps`
- matrix validates either SDP triplet or in-band VPS/SPS/PPS

Evidence:
- `SDPMediaDesc.attributes["sprop-vps"]`
- `SDPMediaDesc.attributes["sprop-sps"]`
- `SDPMediaDesc.attributes["sprop-pps"]`
- `NALUInfo` history

Current assessment:
- implemented

## What Is Still Partial

The implementation is significantly more complete than before, but it is not yet a full standards conformance lab.

Current partial areas:
- RTSP `Public` header capability enumeration is not checked yet
- RTSP authentication flows are not scored deeply by scheme
- SDP does not yet validate every registered media-level attribute
- RTP compliance is evidence-oriented, not a full RTCP statistics explainer
- codec compliance does not yet cross-check every FMTP field against every profile-level rule
- audio payload standards are only lightly covered compared with video

## What Makes The Current Assessment Convincing

The assessment is now defensible because each matrix row is backed by observable runtime evidence:
- live signaling records
- parsed SDP fields
- concrete headers such as `CSeq`, `Session`, `Transport`
- RTP/QoS metrics
- in-band NALU history for SPS/PPS/VPS

This is substantially stronger than a UI-only or score-only summary because each claim can be traced back to a concrete data source in the current session.

## Source References

- RFC 2326: RTSP, method and header definitions
  https://www.rfc-editor.org/rfc/rfc2326
- RFC 4566: SDP, session-description grammar
  https://www.rfc-editor.org/rfc/rfc4566
- RFC 3550: RTP, jitter and transport observation
  https://www.rfc-editor.org/rfc/rfc3550
- RFC 6184: RTP payload format for H.264
  https://www.rfc-editor.org/rfc/rfc6184
- RFC 7798: RTP payload format for HEVC
  https://www.rfc-editor.org/rfc/rfc7798
