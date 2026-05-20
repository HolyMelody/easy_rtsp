# Device-Side Encoding Diagnostic Data Contract

## TL;DR
- This document defines the bounded diagnostic contract for AI context, UI previews, and summary fields.
- Semantic facts come first; raw wire data is evidence, not the primary presentation layer.
- Keepalive is background state unless a task explicitly needs control-plane analysis.

## Current Status
- This document is the source of truth for the AI context summary hierarchy and evidence priority.
- The active contract is intentionally compact.
- Detailed derivation, history, and fix narrative belong in the history companion.

## 1. Purpose
- Define what the client can realistically collect for device-side encoding diagnosis.
- Keep the contract bounded and directly usable by UI and AI context.

## 2. Diagnostic Principle
- Raw wire data is evidence.
- Normalized fields are facts.
- State transitions are conclusions.
- Root cause is an inference.

## 3. Evidence Priority
1. session state
2. signaling summary
3. SDP semantic summary
4. live SPS fingerprint summary
5. packet health summary
6. GOP / NALU summary
7. recent anomalies
8. bounded evidence excerpts

## 4. Summary Contract
The active AI/UI contract uses these fields:
- `session_summary`
- `signaling_summary`
- `sdp_summary`
- `sps_summary`
- `fingerprint_summary`
- `qos_network_summary`
- `packet_protocol_layer_summary`

Rules:
- Use semantic summaries first.
- Keep raw excerpts bounded and labeled.
- Treat state changes as events.
- Update this contract instead of expanding summary docs when semantics change.

## 5. Local Tool Contract
AI analysis uses a bounded local tool layer before any network or external reasoning step.

Tool invocation rules:
- Always start from the compact AI context snapshot.
- Request a local tool only when the summary is insufficient to explain the question.
- Every tool call must include a short `reason`.
- Tool outputs must remain bounded by window size, line count, or field count.
- Sensitive fields are opt-in and must stay redacted by default.
- Local tool results are evidence, not new primary state.

Available local tools:
- `deep_analysis_protocol_tree`
  - Input: `max_lines`, `include_sensitive`, `reason`
  - Output: discovered protocols and a bounded protocol-tree excerpt
- `signaling_window`
  - Input: `start_offset`, `limit`, `method`, `status_min`, `status_max`, `include_sensitive`, `reason`
  - Output: bounded RTSP signaling rows with optional headers/body excerpt
- `packet_window`
  - Input: `start_offset`, `limit`, `protocol`, `health_only`, `include_sensitive`, `reason`
  - Output: bounded packet/RTP rows with health and gap metadata
- `gop_nalu_window`
  - Input: `start_offset`, `limit`, `include_payload_excerpt`, `include_sensitive`, `reason`
  - Output: bounded GOP/NALU rows with compliance and fingerprint metadata
- `assessment_details`
  - Input: `max_deductions`, `max_matrix_rows`, `include_sensitive`, `reason`
  - Output: bounded deduction details and matrix rows
- `sdp_semantic_diff`
  - Input: `max_lines`, `include_sensitive`, `reason`
  - Output: raw SDP excerpt plus media semantics and warning hints
- `event_timeline`
  - Input: `max_events`, `include_sensitive`, `reason`
  - Output: bounded session event timeline and warnings

Trigger guidance:
- Use `signaling_window` when the RTSP handshake or status transitions need proof.
- Use `packet_window` when packet loss, disorder, or transport damage needs packet-level evidence.
- Use `gop_nalu_window` when the issue is codec, GOP, IDR, SPS/PPS/VPS, or NALU compliance related.
- Use `assessment_details` when the question is "why is the score/deduction this way?"
- Use `sdp_semantic_diff` when SDP text and live bitstream semantics must be compared.
- Use `deep_analysis_protocol_tree` when the user needs protocol nesting or deep tree navigation.
- Use `event_timeline` when the explanation needs recent state transitions or warning anchors.

Forward path:
- A future MCP wrapper can expose the same local tools without changing the bounded data contract.

## 6. Client-Collectable Facts
- RTSP signaling facts: method, status, latency, state transitions, keepalive, retry, timeout.
- SDP facts: media type, codec, payload type, clock rate, control URL, fmtp fields, warnings.
- Live bitstream facts: SPS/PPS/VPS fingerprint, change type, parsed resolution, profile, level, SDP match.
- Live fingerprint UI may show an SDP reference fingerprint when no in-stream SPS/PPS/VPS has been captured yet; keep that label distinct from the live in-stream fingerprint.
- Packet and transport facts: loss, disorder, sequence gaps, jitter, RTT, bitrate trend.
- Playback and decoder symptoms: first frame delay, freeze, GOP/IDR anomalies, black screen hints.

## 7. Inference Boundary
- The client can infer blocked setup, mismatch, reinit need, transport damage, or device-side encoding abnormality.
- The client cannot directly know encoder firmware logic, rate-control policy, or internal GOP policy.

## 8. Recommended Fields
- `event_id`
- `timestamp_ms`
- `method`
- `status_code`
- `status_text`
- `latency_ms`
- `state_before`
- `state_after`
- `is_keepalive`
- `sdp_id`
- `media_type`
- `codec_name`
- `payload_type`
- `profile_level_id`
- `fingerprint_id`
- `change_type`
- `matched_sdp_id`
- `decoder_action`

## 9. Development Guidance
- Normalize the state machine first.
- Separate keepalive from business signaling.
- Summarize live SPS and compare against SDP.
- Feed bounded facts into AI context.
- Keep raw data as evidence, not as the main presentation layer.
- For GOP diagnosis, present the GOP as a selectable unit with a clear OK/WARN/FAIL verdict, and keep the legacy frame strip as a reversible fallback view.
- For GOP band view labels, use a sequential GOP index for the visual title and keep the representative frame number as secondary metadata.
- Keep `video_frame_no` as the monotonic frame identity for packet/health lookup and use a separate `gop_index` for GOP band grouping; do not reuse one field for both purposes.
- GOP band grouping should prefer explicit `gop_index` when present and fall back to IDR boundaries for older or partial histories.
- GOP overview widgets should consume page-owned GOP summary items; do not rebuild GOP summaries from raw NALU history inside paint code.
- Tab-local view overlays should remain separate from shared diagnostics; the AI consumer should treat `context_layers.shared` as authoritative and `context_layers.views` as secondary.
- Frame-expand mode must stay frame-first: preserve the legacy `I/P/B/SPS/PPS/VPS/SEI` labels and health ribbon, and do not surface GOP titles in the fallback path.
- GOP-expand mode should read as a continuous horizontal pipeline of consecutive GOP cards, with per-GOP stats and horizontal scrolling as the primary interaction.
- GOP pipeline scrolling should be visually smoothed, so the stream feels continuous instead of snapping between card positions.
- GOP cards should not expose raw `start -> end` frame notation in the label strip; use a stage label such as `LIVE` / `DONE` and a representative frame reference instead.
- Pre-IDR lead-in frames should stay outside the GOP counter until the first IDR establishes the first real GOP segment.
- Zooming a GOP stream should preserve the current view anchor and clamp to the content bounds so cards never disappear off the track.
- GOP follow mode should be driven by the widget's actual interaction state; any manual pan, wheel pan, or zoom interaction must clear live-edge follow so historical GOP cards can remain parked.
- Deep Diagnosis data should be fed by both live-batch and offline-complete TShark outputs so the packet table cannot stall on one signal path only.
- Deep Diagnosis packet data must enter the packet manager through one shared ingestion path for both single-packet and batch packet signals, then refresh the expert model after ingestion.
- Deep Diagnosis filter rebuilds should reuse the same packet-matching predicate for full scans and incremental batch updates so the model does not duplicate filter logic in multiple paths.
- Deep Diagnosis packet updates should avoid unconditional `layoutAboutToBeChanged` / `layoutChanged` churn; only fire layout refreshes when the visible packet set actually changes.
- Deep Diagnosis performance probes should stay lightweight and local to the hot path: record batch size, scanned rows, visible refresh counts, and paint/cache elapsed time without introducing a profiling framework.
- GOP overview rendering must consume page-owned GOP summaries and widget-owned frame caches; paint code should not rebuild GOP spans or query `PacketIndexManager` for each visible frame.
- GOP summary aggregation should append/update the page-owned summary cache during NALU ingestion; full summary rebuild is reserved for history-window compaction, cache mismatch, or legacy records without explicit `gop_index`.
- Deep Diagnosis tab-entry refresh is a low-frequency priming path only; live packet updates must not reintroduce `forceRefresh` / `doItemsLayout` / `viewport()->update` as a per-batch refresh chain.
- Shutdown-safe async callbacks must stop feeding UI state once teardown begins; late deferred startup work should early-return during close.
- Deep Diagnosis tab visibility must not change the packet ingestion cadence; hiding the tab should never reduce TShark flush frequency to zero.
- Diagnostic frame ingestion must not be throttled by the render loop; UI repaint can downsample, but GOP detection and keyframe classification must see every decoded frame.
- Frame-expand mode should allow a higher zoom ceiling for inspection, and IDR frames should receive stronger visual emphasis than dependent frames when zoomed in.
- Frame-expand mode should keep the frame number tag separate from the bottom health ribbon so the `#frame` marker never overlaps the `OK` / loss status text.

## Read Next
- [LESSONS_LEARNED](/D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/docs_cowokr/changelog/05-LESSONS_LEARNED.md)
- [TASK_NAVIGATION](/D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/docs_cowokr/Architecture/15-TASK_NAVIGATION.md)

## Acceptance
- Keep this file compact.
- Put long narrative in the history companion.

