# AI Usage Guide

## Goal
Minimize active context and make navigation deterministic.

## Entry Priority
Read these first, in this order:
1. `docs_cowokr/changelog/05-LESSONS_LEARNED.md`
2. `docs_cowokr/Architecture/15-TASK_NAVIGATION.md`
3. `docs_cowokr/Architecture/14-PROJECT_OVERVIEW.md`
4. `docs_cowokr/Architecture/13-PROJECT_MAP.md`
5. `docs_cowokr/Architecture/04-CALL_CHAINS.md` only when runtime flow is required

## Scope Strategy
- Prefer the smallest valid scope.
- Read only the direct dependency chain.
- Skip generated, vendor, and archive material by default.

## Navigation Rules
- Use lessons first for reusable guardrails and recent failure patterns.
- Use task navigation second for file routing.
- Use project overview/map only to confirm boundaries and entry points.
- Open source files only after the navigation layer is clear.

## Fast Triage Rules
- UI behavior issue: start from `RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage*.cpp`.
- Probe/backend issue: start from `RTSPProbe/src/probe/ProbeControlCenter.cpp`.
- Protocol parsing issue: check `analysis/*Parser*` and `probe/engine/*Parser*`.
- Build/run issue: check `Architecture/03-BUILD_AND_DEBUG.md` and root `CMakeLists.txt`.
- AI context/evidence issue: start from `RTSPAnalyzer/src/ui/qt/AiEvidenceProvider.*`, then check `AiAnalysisOrchestrator.*` for prompt/tool catalog behavior.

## AI Evidence Boundary
- `AiEvidenceProvider` is the page-side read boundary for AI context snapshots and local AI tool evidence.
- AI analysis code should request bounded data through the provider instead of reading tab widgets such as tables, trees, labels, or text views.
- `RTSPAnalysisPage::buildAiEvidenceSnapshot()` should only collect basic runtime dependencies plus store-backed data such as QoS, NALU/GOP, protocol distribution, anomaly, and diagnostic-event windows.
- The provider owns evidence shaping, including SDP summary text, live fingerprint fallback labels, bounded windows, counts, and redacted fields by default.
- Tool execution is routed through `AiEvidenceProvider::executeToolCall`; prompt text and the tool catalog remain owned by `AiAnalysisOrchestrator`.
- Provider response parsing must handle both chat-completions style (`choices[].message.content`) and responses-style payloads (`output_text` / `output[].content[].text`) to avoid false empty-answer fallbacks.
- Persisted chat history is UI state by default; if conversational continuity is required, inject a bounded recent history summary into the next user content explicitly.
- `diagnostic_event_timeline` is now part of the compact AI context, and `diagnostic_event_window` is a bounded provider-backed tool for filtered event forensics.
- `raw_evidence_index` in the compact context is a bounded availability map for cross-linked packet, NALU, signaling, SDP, and diagnostic evidence windows.
- `raw_evidence_bundle` is the composite provider-backed tool for correlated packet, NALU, event, signaling, and SDP windows. It remains bounded and uses `include_sensitive` to gate raw excerpts.
- The AI tab can expose a local browser chat entry over `127.0.0.1`, but the HTTP layer must remain a thin transport wrapper around the same page/session evidence and tool boundaries.
- Browser chat should reuse the same bounded context snapshot and tool catalog as the Qt tab, and it should read back persisted messages through the local server instead of maintaining a second divergent prompt contract.
- Browser-side history management is page-local UI state; keep it in `localStorage` or an equivalent browser session layer so the server-owned message stream is not overwritten by layout simplifications.
- The Qt AI tab still owns the canonical multi-conversation store and sidebar. Keep the `Conversation` list visible in the client UI so users can switch sessions locally even when the web entry is also available.
- Browser rename/new/delete/select actions must update the Qt-side active conversation immediately and then re-pull `/api/conversations` plus `/api/messages` from the server; do not trust the browser's local conversation copy after a mutating action.
- Browser chat submit is asynchronous: `POST /api/chat` returns `202` with `job_id`, and the browser polls `GET /api/chat/status?job_id=...` until the background model request completes. Do not reintroduce a long synchronous browser request path for slow local models.
- Local browser chat requests are capped at 1 MiB and must read the complete `Content-Length` body before JSON parsing; large browser history payloads should be summarized client-side instead of expanding the local HTTP request.
- Local browser chat shutdown must stop the server before page teardown and must not append late model results once `RTSPAnalysisPage` is shutting down.
- Audio sync evidence now flows through the same provider boundary: `buildAiEvidenceSnapshot()` passes page-owned `AudioStreamInfo` plus analyzer-backed `AudioVideoSyncMetrics` and `AudioVideoSyncHistory` into `AiEvidenceProvider`.
- Compact context exposes `audio_video_sync_summary`, and `audio_video_sync_status` returns real `audio_stream`, `current_sync`, and bounded `historical_samples` instead of hard-coded placeholder audio metadata.
- If runtime-only audio packet/jitter counters are not available from the current frontend session state, the provider must return them as unavailable/null rather than inventing values.
- Assessment evidence includes an `audio` dimension when a real audio track exists. Local tools and compact summaries should surface `audio_score`, `audio_has_track`, and audio continuity/sync subfields alongside the existing compliance, transport, and codec scores.
- GOP or bitstream questions should prefer `gop_nalu_window` first; reserve `diagnostic_event_window` for explicit event, severity, or timeline requests.
- After local tool results are returned, the model must produce a final answer and must not stop at tool_calls-only output.
- AI evidence stays bounded by default. Raw event excerpts, payload excerpts, and sensitive fields require explicit tool arguments plus `includeSensitive=true`.

## Token Saving Practices
- Do not read `build/`, logs, FFmpeg docs, or backup directories unless required.
- Prefer `core=true` files from `file_manifest.json` when selecting hot files.
- Summaries must be event snapshots, not repeated narrative restatements.
- If a task changes scope, refresh the snapshot instead of re-summarizing history.
