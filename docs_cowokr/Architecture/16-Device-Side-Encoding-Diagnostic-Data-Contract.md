# Device-Side Encoding Diagnostic Data Contract

## TL;DR
- This document defines what the RTSP-Analyzer client can realistically collect to diagnose device-side encoding issues.
- The client can usually obtain signaling, SDP declarations, live SPS/PPS/VPS fingerprints, packet health, GOP cadence, and playback symptoms.
- The client cannot directly inspect encoder internals such as rate-control policy, reference-frame planning, or firmware logic.
- AI Analysis should consume bounded semantic facts, not raw packet dumps, and should clearly separate observed facts from inferred causes.

## Current Status
- The signaling / SDP / live SPS contract is now being treated as a diagnostic fact source, not just a UI display layer.
- Keepalive traffic is folded into background state by default.
- SDP translation and AI Context now receive bounded summaries that can support device-side encoding diagnosis.
- The remaining work is to widen the evidence surface for edge cases such as codec switching, reinit events, and abnormal scene transitions.

## 1. Purpose

The device-side encoding problem usually shows up in the client first:

- video does not start
- first frame is delayed
- playback freezes after a scene change
- decoder restarts unexpectedly
- resolution, profile, or level do not match the SDP declaration
- SPS / PPS changes across the session
- black screen or broken image appears even though the RTSP session is established

The client cannot see the encoder firmware directly, but it can still collect enough evidence to narrow the fault domain.
This document defines the evidence boundary that the client can obtain with practical effort.

## 2. Diagnostic Principle

The right contract is:

- raw wire data is evidence
- normalized fields are facts
- state transitions are conclusions
- root cause is an inference

That means the client should not present only:

- `waiting`
- `GET_PARAMETER`
- raw SDP text
- SPS hash

Instead, the client should expose:

- what happened
- when it happened
- whether it changed
- whether it matches SDP
- whether it likely affected decoding or playback

## 3. Client-Collectable Data

This section lists the data that the client can usually obtain by its own effort.

### 3.1 RTSP Signaling Facts

The client can collect:

- request method
- response status code
- response status text
- CSeq / request-response pairing
- round-trip latency
- direction
- occurrence count
- state transition before and after the event
- keepalive frequency
- abnormal retry or timeout patterns

This is enough to tell whether the stream is stuck in:

- `waiting_for_describe_response`
- `waiting_for_setup_response`
- `waiting_for_play_response`
- `waiting_for_first_rtp`
- `keepalive`
- `error`

What this helps diagnose:

- server never returns SDP
- SETUP/PLAY is accepted but RTP never arrives
- keepalive is active but media is not progressing
- the session entered an error path after a specific control exchange

### 3.2 SDP Declaration Facts

The client can collect:

- media type
- codec name
- payload type
- clock rate
- control URL
- profile-level-id
- sprop-parameter-sets
- sprop-sps / sprop-pps / sprop-vps if present
- other fmtp attributes
- SDP warnings
- session name and connection address

This is enough to detect:

- declared codec mismatch
- missing parameter sets
- unsupported or suspicious profile / level combination
- stream control URL anomalies
- SDP change across reconnect or renegotiation

### 3.3 Live Bitstream Facts

The client can collect from received RTP payloads:

- SPS / PPS / VPS payload fingerprint
- fingerprint change type: `new`, `stable`, `changed`, `unknown`
- parsed SPS resolution
- parsed SPS profile and level
- observed keyframe cadence
- observed NALU type sequence
- timestamp of appearance
- best-effort match to SDP declaration

This is the strongest client-side evidence for device-side encoding diagnosis.
It can answer:

- what the device actually sent
- whether the bitstream matches the SDP promise
- whether the stream changed during runtime
- whether the change likely forced decoder reinitialization

### 3.4 Packet and Transport Facts

The client can collect:

- packet loss
- packet disorder
- sequence gaps
- jitter
- RTT
- bitrate trend
- decode/demux packet loss
- corrupt packet count
- recent packet issues

This is useful for separating:

- encoder-side quality problems
- transport-side packet damage
- decoder-side fallout from a bad transport path

### 3.5 Playback and Decoder Symptoms

The client can collect:

- first frame arrival time
- render start delay
- freeze / stall symptoms
- GOP interval anomalies
- IDR gap anomalies
- decode health hints
- black screen / no picture / frame starvation side effects
- metadata availability

This data does not prove encoder internals, but it helps locate the visible symptom boundary.

### 3.6 Optional Probe Truth

If the local probe or backend link is enabled, the client can also collect:

- probe summary
- packet index details
- deeper packet truth source
- shadow packet evidence

This is auxiliary evidence, not the primary contract.

## 4. What the Client Can Infer

With the data above, the client can usually infer:

- the session is blocked before media starts
- the SDP declaration does not match live SPS
- the live SPS changed after playback began
- the stream probably needs decoder reinit
- the stream is likely transport-damaged rather than device-broken
- the stream is likely device-side encoding abnormal rather than transport-only

These are still inferences, not direct device visibility.
AI output should mark them as:

- observed
- likely
- suspected
- unsupported

## 5. What the Client Cannot Directly Know

The client generally cannot know directly:

- encoder firmware logic
- rate-control policy
- scene-adaptive bitrate decisions
- reference-frame planning
- B-frame policy
- internal GOP generation policy
- why the encoder chose a specific SPS field
- whether the device rebooted internally unless visible in the protocol

So the client should never claim:

- "the encoder definitely has a bug"

It should claim:

- "the observed SDP / SPS / playback evidence is consistent with an encoder-side mismatch"

## 6. Evidence Hierarchy for AI Analysis

AI Analysis should consume the data in this order:

1. session state
2. signaling summary
3. SDP semantic summary
4. live SPS fingerprint summary
5. packet health summary
6. GOP / NALU summary
7. recent anomalies
8. bounded evidence excerpts

The AI should prefer:

- current state
- change type
- match or mismatch
- evidence timestamp
- bounded history window

It should not prefer:

- raw packet payload blobs
- unbounded logs
- duplicated raw text

## 7. Device-Side Problem Patterns the Client Can Support

The client can provide strong evidence for these device-side patterns:

- SDP says H.264 High Profile, but live SPS shows a different profile
- SDP declares one resolution, live SPS reports another
- SPS changes during the session and decoder behavior changes after that
- keyframe cadence becomes abnormal after a device scene change
- RTP starts flowing, but decode never stabilizes
- keepalive is healthy while media remains stuck
- packet health is acceptable, but decode still fails

These patterns are enough to guide follow-up development.

## 8. Data Fields Recommended for Future Development

### 8.1 Signaling Fact Fields

- `event_id`
- `timestamp_ms`
- `method`
- `status_code`
- `status_text`
- `latency_ms`
- `state_before`
- `state_after`
- `is_keepalive`
- `is_retry`
- `is_timeout`

### 8.2 SDP Fact Fields

- `sdp_id`
- `timestamp_ms`
- `media_type`
- `codec_name`
- `payload_type`
- `clock_rate`
- `profile_level_id`
- `resolution`
- `control_url`
- `fmtp_fields`
- `diff_from_previous`
- `impact_flags`

### 8.3 Live SPS Fact Fields

- `fingerprint_id`
- `timestamp_ms`
- `raw_fingerprint`
- `change_type`
- `matched_sdp_id`
- `width`
- `height`
- `profile`
- `level`
- `decoder_action`
- `impact_flags`

### 8.4 AI Context Fields

- `session_summary`
- `signaling_summary`
- `sdp_summary`
- `sps_summary`
- `fingerprint_summary`
- `qos_network_summary`
- `gop_video_diagnostics`
- `packet_protocol_layer_summary`
- `event_timeline`

## 9. Development Guidance

For later implementation work, the priority order should be:

1. normalize the state machine
2. separate keepalive from business signaling
3. normalize SDP declaration into semantic facts
4. summarize live SPS and compare against SDP
5. attach decoder-impact hints
6. feed bounded facts into AI Context
7. keep raw data available only as evidence, not as the main presentation layer

If a future task adds a new diagnostic UI or AI field, it should answer one question:

"Can the client really collect this, or is it only an inference?"

If it is only an inference, the UI and AI contract should mark it as such.
