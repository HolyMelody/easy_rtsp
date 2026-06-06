# Device-Side Encoding Diagnostic Data Contract

## TL;DR
- This document defines the bounded diagnostic contract for AI context, UI previews, and summary fields.
- Semantic facts come first; raw wire data is evidence, not the primary presentation layer.
- Keepalive is background state unless a task explicitly needs control-plane analysis.

## Current Status
- This document is the source of truth for the AI context summary hierarchy and evidence priority.
- The active contract is intentionally compact.
- Detailed derivation, history, and fix narrative belong in the history companion.
- `AnalysisSessionStore` is the session data boundary for packet windows, protocol distribution, GOP summary, NALU summary, RTP stream inventory, and event summaries. UI tabs should query this store or a narrow adapter instead of scanning `RTSPAnalysisPage` widget state.
- GOP summary aggregation has a single owner: `AnalysisSessionStore`. Page code may retain temporary NALU lists for legacy scoring/export paths, but must not maintain a second GOP summary cache or rebuild GOP summary items before rendering.
- QoS samples, NALU/GOP history, and anomaly snapshots are store-owned SSOT data. `RTSPAnalysisPage` should write these streams into `AnalysisSessionStore` and route assessment/export/AI evidence reads back through the store.
- When page code merges repeated SDP updates into session state, normalize `SDPInfo.mediaStreams` to a unique set before the result flows into audio derivation, evidence snapshots, or downstream stream-health cards. Duplicate media entries must be collapsed at the merge boundary, not in each renderer.
- Forensic Timeline is a UI-only consumer of `AnalysisSessionStore::diagnosticEvents()`. It renders bounded session events through the tab dirty/visible refresh boundary and does not add AI tools, probe protocol fields, or RTP inventory logic.
- Audio Analysis now has one primary visualization contract and one auxiliary visualization contract: `AudioVideoSyncChartWidget` is the main A/V alignment view driven by `AudioVideoSyncAnalyzer::getCurrentMetrics()` plus `getHistoricalSamples()`, while `AudioWaveformWidget` is a helper view driven by real post-resampler `S16` PCM and only shows the latest 1 second window.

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
- `diagnostic_event_timeline`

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
- AI evidence is produced through `AiEvidenceProvider`; AI context builders and local tool execution must not scrape tab widgets directly.
- `RTSPAnalysisPage::buildAiEvidenceSnapshot()` is a thin adapter only: it passes runtime dependencies and store-backed facts to the provider, while summary shaping stays in the provider.
- Tool execution must go through `AiEvidenceProvider::executeToolCall`; prompt construction and the tool catalog stay outside the provider.
- Provider evidence must include an explicit limit/window and should not include raw payloads unless an existing tool explicitly requests a capped excerpt.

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
- `diagnostic_event_window`
  - Input: `category`, `severity`, `start_ms`, `end_ms`, `limit`, `include_raw`, `include_sensitive`, `reason`
  - Output: bounded diagnostic event rows with normalized category/severity, summary, source, and optional truncated raw excerpt
- `raw_evidence_bundle`
  - Input: `packet_limit`, `nalu_limit`, `event_limit`, `include_sensitive`, `reason`
  - Output: bounded cross-linked packet, NALU, signaling, SDP, and diagnostic event windows with explicit missing-source reasons
- `assessment_details`
  - Input: `max_deductions`, `max_matrix_rows`, `include_sensitive`, `reason`
  - Output: bounded deduction details and matrix rows
- `sdp_semantic_diff`
  - Input: `max_lines`, `include_sensitive`, `reason`
  - Output: raw SDP excerpt plus media semantics and warning hints
- `event_timeline`
  - Input: `max_events`, `include_sensitive`, `reason`
  - Output: bounded session event timeline and warnings
- `audio_video_sync_status`
  - Input: `sample_limit`, `include_waveform_stats`, `include_sensitive`, `reason`
  - Output: real `audio_stream` metadata from page/session state, analyzer-backed `current_sync`, and bounded `historical_samples`

Trigger guidance:
- Use `signaling_window` when the RTSP handshake or status transitions need proof.
- Use `packet_window` when packet loss, disorder, or transport damage needs packet-level evidence.
- Use `gop_nalu_window` when the issue is codec, GOP, IDR, SPS/PPS/VPS, or NALU compliance related.
- Use `diagnostic_event_window` after the compact `diagnostic_event_timeline` indicates a category/severity/time slice that needs proof.
- Use `raw_evidence_bundle` when the explanation needs one bounded bundle of packet/NALU/event/signaling/SDP evidence instead of multiple separate window calls.
- Use `assessment_details` when the question is "why is the score/deduction this way?"
- Use `sdp_semantic_diff` when SDP text and live bitstream semantics must be compared.
- Use `deep_analysis_protocol_tree` when the user needs protocol nesting or deep tree navigation.
- Use `event_timeline` when the explanation needs recent state transitions or warning anchors.

Forward path:
- A future MCP wrapper can expose the same local tools without changing the bounded data contract.

## 6. Client-Collectable Facts
- RTSP signaling facts: method, status, latency, state transitions, keepalive, retry, timeout.
- SDP facts: media type, codec, payload type, clock rate, control URL, fmtp fields, warnings.
- Audio sync facts: SDP-derived audio codec/sample-rate/channel/bitrate metadata, current A/V delay/status/issues, and bounded sync history samples from `AudioVideoSyncAnalyzer`.
- Audio sync ingestion must stay decoupled from the video preview byte path: analyzer updates should use lightweight audio timestamp/size/sample-rate events instead of routing compressed audio payload through `VideoRenderWidget::frameReceived`.
- Audio stream info shown in the Audio Analysis tab should refresh from the live player/runtime stats boundary, not remain frozen at the initial SDP snapshot. Runtime fields such as packet totals, drop counts, sink writes, and backpressure events are part of the display contract when they exist.
- Live bitstream facts: SPS/PPS/VPS fingerprint, change type, parsed resolution, profile, level, SDP match.
- Live fingerprint UI may show an SDP reference fingerprint when no in-stream SPS/PPS/VPS has been captured yet; keep that label distinct from the live in-stream fingerprint.
- Packet and transport facts: loss, disorder, sequence gaps, jitter, RTT, bitrate trend.
- RTP Inventory facts are store-backed and evidence-limited: when existing `PacketSummary`, `RTPStats`, or `SDPInfo` cannot provide SSRC, RTP timestamp, port, or codec details, the UI must show `N/A` instead of fabricating values.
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
- Data aggregation belongs in `analysis` store classes; UI pages may format or batch-render results, but should not own new cross-tab query logic.
- AI evidence aggregation belongs in `AiEvidenceProvider`, using page/session-owned analysis state as input. New AI tools should extend the provider boundary first, then update the tool catalog.
- Audio stream metadata used by AI should come from page/session-owned state such as SDP-derived `AudioStreamInfo`; do not hard-code codec/sample-rate/channel/bitrate placeholders inside provider tools.
- If audio runtime counters such as packet totals, silence frames, or jitter do not exist in the current page/analyzer state, expose them as unavailable in the AI contract instead of mapping unrelated whole-stream counters into audio-only fields.
- The provider owns evidence formatting such as SDP summary text, live fingerprint fallback wording, protocol evidence lists, and bounded excerpts; the page should not duplicate those builders.
- `packetsUpdated` should update the active packet view and lightweight counters only. Background tabs must query bounded store windows on activation instead of forcing model/layout repaint chains.
- New diagnostics tabs should depend on store APIs such as `packetCount()`, `packetWindow()`, `protocolDistribution()`, `gopSummary()`, and `naluSummary()` so tab work can be developed independently from page-owned widgets.
- Diagnostic event tabs should depend on `diagnosticEvents()` or a future bounded diagnostic event window API, and page code should only pass snapshots into the tab widget during visible refresh.
- RTP Inventory should depend on `AnalysisSessionStore::rtpStreamSummary()` and should not scan `ExpertTableModel`, Deep Diagnosis table state, or GOP widgets.
- AI evidence snapshots should prefer store-backed `qosSamples()`, `naluHistory()`, `protocolDistribution()`, `anomalySnapshots()`, and `diagnosticEvents()` instead of page widget/cache fields.
- Assessment and export paths should also read store-backed QoS/NALU/anomaly data; do not reintroduce page-local mirrors for convenience.
- Audio health participates in assessment as a fourth dimension when a real audio track is present. The score should reflect stream integrity, sync alignment, and continuity instead of being displayed only as a supporting panel metric.
- Local browser chat must be treated as an alternate transport for the same evidence contract, not a second AI schema. It should consume the same compact context snapshot, the same tool catalog, and the same bounded tool outputs as the Qt AI tab.
- Browser-facing markdown rendering should be complete enough to preserve tables, headings, code blocks, lists, and inline emphasis so AI answers remain legible outside the native Qt transcript.
- For GOP diagnosis, present the GOP as a selectable unit with a clear OK/WARN/FAIL verdict, and keep the legacy frame strip as a reversible fallback view.
- For GOP band view labels, use a sequential GOP index for the visual title and keep the representative frame number as secondary metadata.
- Keep `video_frame_no` as the monotonic frame identity for packet/health lookup and use a separate `gop_index` for GOP band grouping; do not reuse one field for both purposes.
- GOP band grouping should prefer explicit `gop_index` when present and fall back to IDR boundaries for older or partial histories.
- GOP overview widgets should consume `AnalysisSessionStore::gopSummary()` output; do not rebuild GOP summaries from raw NALU history inside page or paint code.
- Tab-local view overlays should remain separate from shared diagnostics; the AI consumer should treat `context_layers.shared` as authoritative and `context_layers.views` as secondary.
- Frame-expand mode must stay frame-first: preserve the legacy `I/P/B/SPS/PPS/VPS/SEI` labels and health ribbon, and do not surface GOP titles in the fallback path.
- GOP-expand mode should read as a continuous horizontal pipeline of consecutive GOP cards, with per-GOP stats and horizontal scrolling as the primary interaction.
- GOP pipeline scrolling should be visually smoothed, so the stream feels continuous instead of snapping between card positions.
- When the GOP overview is used as a visual comparison lane, horizontal drag and wheel-pan should stay locked in group mode, but the viewport should still auto-follow the newest GOP so the stream keeps sliding like a conveyor while allowing zoom-only comparison.
- GOP cards should not expose raw `start -> end` frame notation in the label strip; use a stage label such as `LIVE` / `DONE` and a representative frame reference instead.
- Pre-IDR lead-in frames should stay outside the GOP counter until the first IDR establishes the first real GOP segment.
- Zooming a GOP stream should preserve the current view anchor and clamp to the content bounds so cards never disappear off the track.
- GOP follow mode should be driven by the widget's actual interaction state; any manual pan, wheel pan, or zoom interaction must clear live-edge follow so historical GOP cards can remain parked.
- Deep Diagnosis data should be fed by both live-batch and offline-complete TShark outputs so the packet table cannot stall on one signal path only.
- Deep Diagnosis packet data must enter the packet manager through one shared ingestion path for both single-packet and batch packet signals, then refresh the expert model after ingestion.
- Probe-driven Deep Diagnosis capture must arm through one idempotent page helper only. Do not send `START_CAPTURE` from multiple UI callbacks (`play`, `connected`, `status changed`, toggle handlers) without a shared de-duplication guard.
- Probe capture lifecycle must be explicit: `RESET_CAPTURE` is allowed only at session start, stream switch, manual linkage re-arm, or stop/shutdown. Do not emit a later reset from secondary callbacks after capture is already armed.
- Probe-connected state is not acceptance evidence. A valid Deep Diagnosis startup requires `packetSummaryReceived` or equivalent packet ingestion evidence within a bounded window after arming capture.
- When probe capture is armed and no packet summaries arrive within the watchdog window, the page must surface a visible warning and record a diagnostic event instead of failing silently.
- Deep Diagnosis filter rebuilds should reuse the same packet-matching predicate for full scans and incremental batch updates so the model does not duplicate filter logic in multiple paths.
- Deep Diagnosis packet updates should avoid unconditional `layoutAboutToBeChanged` / `layoutChanged` churn; only fire layout refreshes when the visible packet set actually changes.
- Dashboard and top control surfaces should not duplicate live status/KPI strips in multiple rows; keep one primary live summary lane for runtime and transport KPIs, and use secondary headers for source, history, connection, or buffer context only.
- Deep Diagnosis performance probes should stay lightweight and local to the hot path: record batch size, scanned rows, visible refresh counts, and paint/cache elapsed time without introducing a profiling framework.
- GOP overview rendering must consume store-owned GOP summaries and widget-owned frame caches; paint code should not rebuild GOP spans or query `PacketIndexManager` for each visible frame.
- GOP summary aggregation should append/update the `AnalysisSessionStore` summary cache during NALU ingestion; full summary rebuild is reserved for store-managed history-window compaction, cache mismatch, or legacy records without explicit `gop_index`.
- Deep Diagnosis tab-entry refresh is a low-frequency priming path only; live packet updates must not reintroduce `forceRefresh` / `doItemsLayout` / `viewport()->update` as a per-batch refresh chain.
- Analysis tabs refresh through a dirty/visible boundary: packet or GOP data arrival marks affected tabs dirty, and only the current visible tab runs its registered refresh callback.
- If Deep Diagnosis, RTP Inventory, and Forensic Timeline all look empty together, treat it as an ingestion/startup contract failure first, not a widget-render problem.
- GOP summary, protocol distribution, packet window counts, and AI preview invalidation must stay behind store/provider data-query boundaries; tab widgets consume refreshed snapshots instead of owning data calculation.
- Shutdown-safe async callbacks must stop feeding UI state once teardown begins; late deferred startup work should early-return during close.
- Deep Diagnosis tab visibility must not change the packet ingestion cadence; hiding the tab should never reduce TShark flush frequency to zero.
- Tab descriptors own view registration and optional tab-entry refresh callbacks; shared diagnostic facts must stay queryable without depending on a concrete tab widget.
- Packet updates may mark affected tabs dirty, but only the active dirty tab should run its view-local refresh callback.
- Diagnostic frame ingestion must not be throttled by the render loop; UI repaint can downsample, but GOP detection and keyframe classification must see every decoded frame.
- Audio analysis events should carry timing/stat fields only. Do not reuse the video preview signal path for compressed audio buffers, and do not require every audio frame to allocate a fresh PCM buffer before reaching analysis.
- If a waveform helper is present, it should consume bounded PCM snapshots at a reduced UI cadence. Continuous device-output PCM should stay behind a small output backlog/drain path instead of becoming a per-frame queued UI payload. Backlog draining should advance a read offset and compact only occasionally, not erase the vector prefix on every partial sink write.
- Frame-expand mode should allow a higher zoom ceiling for inspection, and IDR frames should receive stronger visual emphasis than dependent frames when zoomed in.
- Frame-expand mode should keep the frame number tag separate from the bottom health ribbon so the `#frame` marker never overlaps the `OK` / loss status text.

## Read Next
- [LESSONS_LEARNED](/D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/docs_cowokr/changelog/05-LESSONS_LEARNED.md)
- [TASK_NAVIGATION](/D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/docs_cowokr/Architecture/15-TASK_NAVIGATION.md)

## Acceptance
- Keep this file compact.
- Put long narrative in the history companion.

