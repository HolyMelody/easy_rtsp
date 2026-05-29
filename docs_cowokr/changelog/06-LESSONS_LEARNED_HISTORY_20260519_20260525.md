# Lessons Learned Ledger Archive

Older lessons moved out of `05-LESSONS_LEARNED.md` to keep the active ledger compact.

---
- Lesson ID: LL-20260522-003
- Date: 2026-05-22
- Task/Scope: frontend/backend rename and root-build consolidation
- Symptom: the workspace still mixed legacy folder names (`RTSP-Analyzer`, `RTSP-Analyzer - back`) with the new executable names, and the frontend probe lookup could fall back to stale paths while the repo still carried a nested backend build tree.
- Root Cause: the repo-level build entry and docs had not been aligned with the new product naming, so users could still interpret the backend as a "fake" or secondary app rather than the real `RTSPProbe` executable.
- Fix: introduced a root `CMakeLists.txt` as the canonical workspace entry, constrained runtime outputs to the root `build/bin/<config>` layout, updated `ProbeClient` to search for `RTSPProbe.exe` only from the renamed workspace paths, and rewrote build/constraint docs to describe the repo as one product with two executables.
- New Guardrail Added: use the root `build/` tree as the only active workspace build directory; name the executables explicitly as `RTSPAnalyzer` and `RTSPProbe`; fail fast when the probe binary cannot be resolved instead of probing legacy directories.
- Verification Evidence (paths): CMakeLists.txt; RTSPAnalyzer/CMakeLists.txt; RTSPProbe/CMakeLists.txt; RTSPAnalyzer/src/infrastructure/network/ProbeClient.cpp; docs_cowokr/Architecture/03-BUILD_AND_DEBUG.md; docs_cowokr/Architecture/07-DO_NOT_MODIFY.md; README.md
- Agent Tool-Call Notes: this pass changed build entry, runtime resolution, and docs naming only; protocol and UI behavior remain separate work.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if a user reports the backend is "missing" after a rename, inspect build-root assumptions and probe binary resolution before changing diagnostics.
- Related Commit(s): pending


---
- Lesson ID: LL-20260522-003
- Date: 2026-05-22
- Task/Scope: live-follow GOP conveyor behavior and control/AI surface polish
- Symptom: GOP group view stopped showing the newest cards once horizontal pan was locked, the control bar still felt like two separate live-summary strips, and AI Analysis visually lagged behind the refreshed dashboard surfaces.
- Root Cause: the first pan-lock change also zeroed the auto-follow offset, the control bar kept the live badge on one row and KPI pills on another, and AI Analysis still used a softer default card treatment than the rest of the app shell.
- Fix: separated manual GOP pan lock from live-edge auto-follow so the latest GOPs keep sliding into view, merged the control bar into one primary live-summary lane, and strengthened the control/AI card gradients, borders, spacing, and hero treatment for a more intentional workspace.
- New Guardrail Added: if a live timeline is locked for comparison, disable only manual horizontal movement; preserve animated live-edge following, and avoid splitting one live-summary concept across multiple top-bar rows.
- Verification Evidence (paths): RTSPAnalyzer/src/ui/qt/GopBarWidget.cpp; RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp; RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_Events.cpp; RTSPAnalyzer/src/ui/qt/UiTheme.cpp; RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: kept the AI polish QSS/layout-only and did not alter provider persistence, context generation, or chat message data flow.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if the top area starts feeling duplicated again, collapse status and KPI text into one lane before adding any new badge or summary row.
- Related Commit(s): pending


---
- Lesson ID: LL-20260522-002
- Date: 2026-05-22
- Task/Scope: GOP group-view pan lock and duplicate QoS summary cleanup
- Symptom: the GOP overview could still be dragged horizontally in group mode even when users wanted a fixed comparison baseline, and the dashboard probe header repeated the same loss / bitrate / jitter trio already shown in the top control metrics.
- Root Cause: `GopBarWidget` treated group mode and frame mode as equally pannable, and the probe summary text reused transport KPI text instead of contributing a distinct linkage-state summary.
- Fix: locked horizontal pan in GOP group mode while preserving wheel zoom, updated the GOP mode helper copy to describe zoom-only comparison, and changed the probe summary header to show probe state plus buffer overflow/underflow context instead of duplicating top-level QoS KPIs.
- New Guardrail Added: if a GOP comparison view is intended to act like a fixed ruler, keep its horizontal pan disabled and reserve repeated KPI text for a single primary location.
- Verification Evidence (paths): RTSPAnalyzer/src/ui/qt/GopBarWidget.cpp; RTSPAnalyzer/src/ui/qt/GopBarWidget.h; RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_Probe.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: kept the probe-area change text-only and did not change probe ingest, packet truth selection, or QoS calculation paths.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if the GOP comparison lane feels unstable again, inspect whether pan was re-enabled in group mode before changing paint geometry or follow-live behavior.
- Related Commit(s): pending


---
- Lesson ID: LL-20260522-002
- Date: 2026-05-22
- Task/Scope: probe auto-interface detection and empty diagnostics recovery
- Symptom: Deep Diagnosis, RTP Inventory, and AI context could all stay empty even though `RTSPProbe` was connected and heartbeat traffic looked normal.
- Root Cause: when probe-side AUTO interface detection failed, the backend silently fell back to `tshark -i 1`, which often captured the wrong adapter; the failure detail was then returned inside `HEARTBEAT_ACK` but downgraded to frontend `DEBUG`, so operators could not see the real capture-start failure.
- Fix: removed the silent fallback-to-interface-1 path, resolved hostnames to IPv4 before interface detection, aborted capture startup when no concrete interface can be resolved, and promoted probe ACK text with `ERROR:` / `WARN:` prefixes into matching frontend log severities.
- New Guardrail Added: probe capture startup must fail loudly when AUTO interface detection cannot bind to a real adapter; do not substitute a guessed tshark index.
- Verification Evidence (paths): RTSPProbe/src/probe/ProbeControlCenter.cpp; RTSPAnalyzer/src/infrastructure/network/ProbeClient.cpp
- Agent Tool-Call Notes: kept the fix on the probe startup / frontend log boundary and did not rework packet model, RTP inventory aggregation, or AI prompt logic.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if diagnostics are still empty with probe connected, inspect the selected capture interface and the probe log severity first; a healthy heartbeat is not evidence that capture started on the correct adapter.
- Related Commit(s): pending


---
- Lesson ID: LL-20260522-002
- Date: 2026-05-22
- Task/Scope: AI natural-answer completion after local tool calls
- Symptom: some analysis turns returned tool-call protocol JSON without a natural user-facing answer.
- Root Cause: orchestration allowed tool-driven continuation, but the fallback path could still terminate without forcing a final natural-language response.
- Fix: updated system prompt to require natural final output (no protocol JSON in final answer) and added a forced-finalization round that re-prompts the model to answer directly from already collected tool evidence.
- New Guardrail Added: local tool calls are an internal evidence step; user-visible output must be a natural final answer whenever bounded evidence is available.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/AiAnalysisOrchestrator.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp
- Agent Tool-Call Notes: no provider schema changes and no protocol-parser changes; this pass only tightened orchestration and fallback behavior.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if a turn ends with tool protocol payload, add one forced final-answer round before surfacing retry guidance.
- Related Commit(s): pending


---
- Lesson ID: LL-20260522-001
- Date: 2026-05-22
- Task/Scope: RTSP AI GOP question tool selection and final-answer guardrail
- Symptom: when the user asked about GOP instability, the built-in AI sometimes returned only a `tool_calls` JSON payload and stopped without a visible answer.
- Root Cause: the orchestration prompt treated diagnostic events as a near-equal expansion candidate for GOP questions, and the completion flow did not explicitly require a final answer after local tool results were available.
- Fix: boosted GOP/NALU tool priority for GOP/stability wording, added an explicit prompt rule to start GOP questions from `gop_nalu_window`, and required a final answer after tool results instead of tool_calls-only output.
- New Guardrail Added: GOP/bitstream questions should prefer `gop_nalu_window`; reserve `diagnostic_event_window` for explicit event/timeline asks, and never stop after tool results without producing a final response.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/AiAnalysisOrchestrator.cpp
- Agent Tool-Call Notes: no UI tab changes, no probe protocol changes, and no evidence-provider schema changes were introduced in this fix.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if tool selection drifts toward event forensics for GOP wording, tighten the prompt/tool priority before changing evidence providers.
- Related Commit(s): pending


---
- Lesson ID: LL-20260521-003
- Date: 2026-05-21
- Task/Scope: GOP/frame timeline cross-view contamination and frame-expand freeze illusion fix
- Symptom: frame-expand mode showed P-frame "freeze" illusion when new frames arrived, GOP/frame pan+zoom states polluted each other after view switching, and frame view could drag past the left 100px margin.
- Root Cause: frame width was computed from per-frame byte ratio (`widthSeed / m_frameTotalBytes`) so existing frames visually shrank as total bytes increased; clamp/update logic mixed GOP and frame view paths in shared helpers; frame pan clamp had no explicit left-bound hard constraint.
- Fix: split update and clamp logic into mode-specific helpers (`updateGopData`, `updateFrameData`, `clampGopPan`, `clampFramePan`), made frame rendering width unit-based (`pixelsPerUnit` per frame) instead of byte-ratio, and unified frame pan semantics with left-edge hard bound through frame-only clamp path in drag/zoom/switch handlers.
- New Guardrail Added: when one widget supports multiple visualization modes, each mode must own independent update/clamp math and must never reuse ratio bases or pan bounds from another mode.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.h; RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; docs_cowokr/Architecture/04-CALL_CHAINS.md
- Agent Tool-Call Notes: this pass changed only timeline interaction/render behavior and mode state isolation; no protocol parsing, probe transport, or AI path changes.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if timeline visuals look frozen while live data grows, inspect whether width is ratio-based against an expanding global denominator before changing animation.
- Related Commit(s): pending


---
- Lesson ID: LL-20260521-002
- Date: 2026-05-21
- Task/Scope: second-round UI performance governance for high-rate packet streams (ExpertTableModel, RtpStreamInventoryWidget, GopBarWidget)
- Symptom: under sustained high packet rates (>100 pkt/s), UI remained responsive but showed measurable overhead: ExpertTableModel issued full-window dataChanged signals even for 10-packet batches, RtpStreamInventoryWidget rebuilt all rows on every stream update, and GopBarWidget rescanned entire frame history on each data update.
- Root Cause: three separate widgets used full-rebuild patterns instead of incremental updates: (1) ExpertTableModel's `processBatchUpdates()` called `rebuildLiveWindowCache()` unconditionally, emitting `dataChanged(0, rowCount-1)` for any batch; (2) RtpStreamInventoryWidget's `setStreams()` called `setRowCount()` + new QTableWidgetItem for every row; (3) GopBarWidget's `rebuildFrameCache()` iterated all history frames and queried packetManager for each.
- Fix: (1) ExpertTableModel: changed to incremental append-only cache updates, only emit `dataChanged(newRowsStart, newRowsEnd)` for newly visible rows, rebuild only on offset change; (2) RtpStreamInventoryWidget: added streamId->row mapping, detect added/updated/deleted streams, only call setItem for changed rows, reuse QTableWidgetItem objects; (3) GopBarWidget: added `m_lastCachedFrameCount` to track incremental frame cache state, only process new frames on append, full rebuild only on history shrink.
- New Guardrail Added: for packet-driven widgets with high-frequency updates, prefer incremental cache semantics (append-only, offset-aware, row-level updates) over full-rebuild patterns; use input signatures to detect structural changes (offset, row count, stream count) before deciding rebuild vs. incremental.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/ExpertTableModel.cpp (processBatchUpdates, rebuildLiveWindowCache); RTSP-Analyzer/src/ui/qt/RtpStreamInventoryWidget.cpp (setStreams, m_streamIdToRow); RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp (rebuildFrameCache, m_lastCachedFrameCount); RTSP-Analyzer/src/ui/qt/GopBarWidget.h
- Agent Tool-Call Notes: no protocol parsing, probe transport, AI feature, or functional behavior changed; this pass was restricted to hot-path refresh and cache semantics in three UI widgets.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if a widget still shows high refresh overhead under burst load, check for full-rebuild patterns in the update path and convert to incremental cache + targeted dataChanged/setItem calls.
- Related Commit(s): pending


---
- Lesson ID: LL-20260521-001
- Date: 2026-05-21
- Task/Scope: deterministic dead-code and residue cleanup in the active RTSP analyzer project
- Symptom: the repository kept tracked backup source files (`orig_*`), a temporary source file (`temp_check.cpp`), and root-level scratch reports (`temp_*`) alongside active product code, increasing navigation noise and inviting accidental edits.
- Root Cause: historical comparison artifacts and one-off debug outputs were committed into the active workspace without a cleanup boundary, while the real runtime/build graph had already moved to the split `src/ui/qt/*` implementation set.
- Fix: removed unreferenced `orig_*` and `temp_check.cpp` files from `RTSP-Analyzer/`, removed tracked root `temp_*` scratch outputs, and collapsed the unreachable legacy return branch in `AiAnalysisOrchestrator::buildSystemPrompt()`.
- New Guardrail Added: only delete deterministic residue from the active build/runtime path in a general cleanup pass; large tracked historical subprojects such as `RTSP-Analyzer - back/` require separate intent and validation.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/AiAnalysisOrchestrator.cpp; RTSP-Analyzer/CMakeLists.txt; RTSP-Analyzer/orig_analyzer.cpp; RTSP-Analyzer/orig_page.cpp; RTSP-Analyzer/orig_videowidget.cpp; RTSP-Analyzer/temp_check.cpp; temp_check.txt; temp_report_full.txt
- Agent Tool-Call Notes: this pass intentionally did not remove the tracked `RTSP-Analyzer - back/` backend subtree because it is documented as a separate project component in the repo root README.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: separate “obvious residue in active paths” from “tracked historical component trees” before deleting large swaths of files.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-017
- Date: 2026-05-20
- Task/Scope: built-in AI conversational continuity for repeated RTSP diagnosis queries
- Symptom: repeated follow-up prompts (e.g., "再次分析/对比这三次") behaved like stateless one-shot requests even though chat history was visible in the UI.
- Root Cause: chat history was persisted and rendered, but request construction only sent current question + bounded context + tool catalog, without recent dialogue continuity.
- Fix: injected a bounded recent chat history summary into `buildAiAnalysisUserContent`, skipped transient thinking lines, and added language-follow hint tied to the latest user message.
- New Guardrail Added: UI-visible history does not imply model memory; continuity must be explicitly serialized into prompt input with strict length bounds.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; RTSP-Analyzer/src/ui/qt/AiAnalysisOrchestrator.cpp; docs_cowokr/Architecture/02-AI_USAGE_GUIDE.md
- Agent Tool-Call Notes: no scoring, protocol parsing, or probe transport logic changed.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when users report "AI forgot previous turns", inspect prompt assembly first, not persistence or rendering.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-016
- Date: 2026-05-20
- Task/Scope: built-in AI empty final answer fallback on successful HTTP responses
- Symptom: AI panel sometimes showed "provider returned no final answer text" even when the provider returned a valid response and evidence card metadata.
- Root Cause: completion text extraction only handled legacy `choices[0].message.content` string payloads and missed array-based content plus responses-style fields (`output_text`, `output[].content[].text`).
- Fix: expanded `AiAnalysisOrchestrator::extractCompletionText` to parse legacy and modern response shapes before triggering empty-text fallback.
- New Guardrail Added: treat provider payload format drift as a parser compatibility issue first; avoid classifying it as model empty-output unless all known text fields are exhausted.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/AiAnalysisOrchestrator.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; docs_cowokr/Architecture/02-AI_USAGE_GUIDE.md
- Agent Tool-Call Notes: no AI tool-catalog semantics, scoring logic, or probe protocol paths were changed.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if this symptom reappears, capture one raw payload and extend parser branches before changing prompts or retry logic.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-015
- Date: 2026-05-20
- Task/Scope: systemic UI stutter/freeze governance for high-rate RTSP/H264/H265 sessions
- Symptom: under high packet rates, UI surfaces showed visible stutter, tab switch jitter, and occasional "fake freeze" caused by repeated refresh/layout work on the UI thread.
- Root Cause: one timer was overloaded with two unrelated duties (countdown and deferred refresh), tab visibility updates rebuilt the whole tab list, and the packet table relied on structural layout refresh semantics for batch updates.
- Fix: split refresh countdown and deferred tab-refresh timers, switched tab visibility to incremental stable updates with current-tab preservation, converted packet-table batch update path away from `layoutChanged`, and moved non-filter display reads to a batched live-window cache.
- New Guardrail Added: in packet-driven pages, keep one owner per refresh lane; do not mix periodic status timers with dirty-tab coalescing timers, and avoid full tab container teardown for visibility toggles.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/analysis/TabVisibilityUpdater.cpp; RTSP-Analyzer/src/ui/qt/ExpertTableModel.cpp; RTSP-Analyzer/src/ui/qt/ExpertTableModel.h; docs_cowokr/Architecture/04-CALL_CHAINS.md
- Agent Tool-Call Notes: this pass focused on refresh scheduling/model hot paths and tab stability; no probe protocol or AI feature expansion.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if UI still stutters, profile remaining heavy consumers on the active tab callback path before adding new timers or caches.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-014
- Date: 2026-05-20
- Task/Scope: tighten remaining packet-driven hot paths after initial throttling
- Symptom: even after deferred tab refreshes were added, GOP drawing still scanned too far into off-screen history and RTP inventory / protocol pie refreshes still carried redundant work in the page layer.
- Root Cause: the first pass removed the biggest spikes but left a few duplicate or non-terminating loops in the UI layer, and some page-side cache checks repeated work already guarded by the underlying widgets or store caches.
- Fix: turned GOP off-screen scans into true early breaks, removed the redundant page-side RTP inventory fingerprint, and kept the single-responsibility cache boundary in the store/widget layers.
- New Guardrail Added: when a widget already owns its own signature or cache boundary, do not mirror the same de-dup logic in the parent page unless it eliminates a measurable upstream scan.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/analysis/AnalysisSessionStore.cpp; RTSP-Analyzer/src/ui/qt/ProtocolPieWidget.cpp
- Agent Tool-Call Notes: no layout, tab text, probe protocol, or AI style changes were introduced; this pass stayed on hot-path scan reduction only.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if a parent page and child widget both cache the same snapshot, keep the cache in the deeper layer unless the parent cache cuts a clearly different scan cost.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-013
- Date: 2026-05-20
- Task/Scope: RTSP Analyzer hot-path refresh throttling and render-path de-duplication
- Symptom: packet bursts made the analysis UI feel less stable because dirty tabs, GOP rendering, protocol pie rebuilds, RTP inventory refreshes, and AI context preview updates were all eligible to run at packet cadence.
- Root Cause: the UI used direct refresh calls and repeated full rebuilds without a lightweight merge boundary, so multiple consumers kept re-processing the same inputs even when the visible state had not changed.
- Fix: introduced a short deferred UI refresh pulse for dirty tabs and AI preview, added input-signature short-circuiting for GOP / diagnostic timeline / RTP inventory / protocol pie updates, and trimmed a few repeated paint-path allocations without changing layout or behavior.
- New Guardrail Added: for packet-driven views, prefer a small deferred refresh pulse plus explicit input signatures before adding new caches or abstraction layers.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/ProtocolPieWidget.cpp; RTSP-Analyzer/src/ui/qt/DiagnosticTimelineWidget.cpp; RTSP-Analyzer/src/ui/qt/RtpStreamInventoryWidget.cpp
- Agent Tool-Call Notes: did not change probe protocol, AI tab style, overlap-parent fix, or any user-facing tab titles; this was restricted to hot-path refresh and paint throttling.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if a tab still feels jittery under burst load, first look for a missing dirty flag or repeated `set*` call before introducing a new refresh channel.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-012
- Date: 2026-05-20
- Task/Scope: unify premium card styling across RTSP analysis tabs
- Symptom: SDP Translation, Deep Diagnosis, QoS Charts, Signaling, Dashboard, and GOP Analysis still mixed plain Qt group boxes with inconsistent margins, headers, and button styling, leaving the analysis workspace visually fragmented.
- Root Cause: each tab assembled its own layout with local styling assumptions instead of sharing a consistent card system, so the premium visual language only covered part of the analysis surface.
- Fix: converted the target tabs to card-first layouts with consistent `#F8FAFC` page backgrounds, `#FFFFFF` cards, `#E2E8F0` borders, stronger section titles, and aligned button treatments while preserving all existing behaviors and data paths.
- New Guardrail Added: visual-only tab refreshes should reuse the existing premium card language, target selectors by `objectName`, and avoid broad global style leakage across unrelated tabs.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupSDPTranslation.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupDeep.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupDashboard.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp; RTSP-Analyzer/src/ui/qt/UiTheme.cpp
- Agent Tool-Call Notes: kept AI evidence, probe protocol, and algorithm logic untouched; the work was limited to layout/card/style presentation and small helper selectors.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when a diagnostic tab feels plain, start from the AI Analysis and Assessment card patterns instead of introducing a new theme.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-011
- Date: 2026-05-20
- Task/Scope: RTSP Analyzer UI Layout Margin Adjustment and English Localization
- Symptom: Tab controls and assessment cards had inconsistent inner margins (e.g. 0px margins on Compliance Matrix card), and Chinese UI strings (like GOP view toggles and assessment status labels) remained, breaking standard design language.
- Root Cause: Inner QVBoxLayout instances were set to (0,0,0,0) contents margins, and legacy code left raw Chinese strings in toggle action connections and labels.
- Fix: Adjusted `matrixLayout` contents margins to `(16, 14, 16, 14)` for clean card layout alignment. Translated all GOP and assessment panels, including controls like `"By GOP"`, `"Expand by Frame"`, and status labels to pure English.
- New Guardrail Added: All new layout forms and containers must adhere to standard margins `(16, 14, 16, 14)` to match modern HIG styling. No Chinese characters are allowed in user-facing controls or variables.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp
- Agent Tool-Call Notes: Local layout parameters and button labels updated. Tested via full Debug cmake build and verified linkage with zero errors.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: Ensure all user-facing strings are strictly in English and use standard padding values of 14px-16px for card margins.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-010
- Date: 2026-05-20
- Task/Scope: RTSP Analyzer UI Premium Beautification
- Symptom: The previous UI suffered from plain layouts, lack of contrast, generic borders/margins, and global style-sheet resets that flat-washed all child components.
- Root Cause: Styling relied on custom QSS overrides interspersed in code and a single flat global QWidget stylesheet that broke style inheritance.
- Fix: Redesigned the stylesheet system. Rewrote `RTSPAnalysisPage::applyModernStyle` in `RTSPAnalysisPage_Events.cpp` using targeted class selectors and beautiful gradients inspired by Microsoft Fluent, Material 3, and Apple HIG. Revamped QSS helper strings in `UiTheme.cpp` for tabs, cards, tables, and scrollbars.
- New Guardrail Added: Do not apply broad `QWidget` styles globally in parent containers; always use targeted class styling (`QWidget#controlPanel`, custom widgets, target namespace elements) to prevent design flat-washing.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Events.cpp; RTSP-Analyzer/src/ui/qt/UiTheme.cpp
- Agent Tool-Call Notes: UI-only visual styling upgrade. No business logic, packet structures, or thread scheduling were affected.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: When styling new UI controls or panels, inherit properties from `UiTheme.h` or add corresponding targeted QSS selectors rather than using inline setStyleSheet strings with generic gray colors.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-009
- Date: 2026-05-20
- Task/Scope: expand AI evidence into bounded raw windows
- Symptom: compact AI context was useful for summaries but still forced multi-step manual reasoning when the user needed packet, NALU, signaling, and diagnostic evidence in one place.
- Root Cause: the provider exposed bounded summaries, but no composite raw evidence bundle tied the existing windows together with explicit missing-source reasons.
- Fix: added `raw_evidence_bundle`, kept `reason` mandatory and `include_sensitive` gated, and added `raw_evidence_index` to the compact context so AI can discover evidence availability without loading raw data into prompt space.
- New Guardrail Added: raw evidence should be queried through bounded windows only; the compact context may advertise availability, but it must not embed unbounded excerpts or replace the tool path.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/AiEvidenceProvider.cpp; RTSP-Analyzer/src/ui/qt/AiAnalysisOrchestrator.cpp; docs_cowokr/Architecture/02-AI_USAGE_GUIDE.md; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: kept the change on the AI evidence boundary; no UI tab, RTP Inventory, Forensic Timeline UI, or probe protocol changes were introduced.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when adding another raw window, wire it through the provider and catalog first, then add a compact availability note if needed.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-008
- Date: 2026-05-20
- Task/Scope: add Forensic Timeline tab
- Symptom: diagnostic events were store-backed but had no dedicated chronological UI for learning analysis or forensic review.
- Root Cause: the tab registry and dirty/visible refresh boundary existed, but no widget consumed `AnalysisSessionStore::diagnosticEvents()` directly.
- Fix: added `DiagnosticTimelineWidget`, registered a static `Forensic Timeline` tab, and refreshed it only through the tab callback using the session store snapshot.
- New Guardrail Added: diagnostic event UI should remain a read-only store consumer; do not scan page caches or extend AI/probe/RTP logic for timeline rendering.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/DiagnosticTimelineWidget.h; RTSP-Analyzer/src/ui/qt/DiagnosticTimelineWidget.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/analysis/RTSPDataModels.h
- Agent Tool-Call Notes: current workspace also contains concurrent RTP Inventory changes; timeline work avoided editing `ExpertTableModel`, `GopBarWidget`, AI prompts/tools, and probe protocol logic.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: future timeline extensions should add event-specific fields or bounded event queries instead of reading old UI caches.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-007
- Date: 2026-05-20
- Task/Scope: add RTP Stream Inventory from store-backed evidence
- Symptom: RTP stream visibility was only available indirectly through packet/QoS surfaces, making a session-level stream inventory hard to scan.
- Root Cause: `AnalysisSessionStore::rtpStreamSummary()` exposed only a coarse latest QoS summary and no per-stream presentation model.
- Fix: added `RtpStreamInfo`, store-owned RTP stream aggregation, and a `RtpStreamInventoryWidget` tab that renders store snapshots through the dirty/visible tab refresh path.
- New Guardrail Added: RTP Inventory may use existing `PacketSummary`, `RTPStats`, and `SDPInfo` facts only; missing SSRC, RTP timestamp, endpoint port, or codec fields must render as `N/A` instead of being inferred from unrelated UI tables.
- Verification Evidence (paths): RTSP-Analyzer/src/analysis/RTSPDataModels.h; RTSP-Analyzer/src/analysis/AnalysisSessionStore.h; RTSP-Analyzer/src/analysis/AnalysisSessionStore.cpp; RTSP-Analyzer/src/ui/qt/RtpStreamInventoryWidget.h; RTSP-Analyzer/src/ui/qt/RtpStreamInventoryWidget.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp
- Agent Tool-Call Notes: do not expand probe protocol or scrape `ExpertTableModel` for RTP Inventory; add explicit store fields only when upstream packet summaries already carry the fact.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when enriching RTP Inventory, extend the store aggregation boundary first and keep widget code presentation-only.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-005
- Date: 2026-05-20
- Task/Scope: route generated maintenance reports out of active changelog
- Symptom: repeated gate runs left timestamped maintenance reports untracked under `docs_cowokr/changelog/`, obscuring real code and doc changes in `git status`
- Root Cause: maintenance scripts generated raw reports in the active documentation root even though governance policy designates `artifacts/archive/docs_cowokr/changelog/` for raw maintenance reports
- Fix: routed doc gardening, repo size, and doc compaction reports to the archive path; ignored both old active-root report patterns and archived timestamped report patterns
- New Guardrail Added: active changelog should keep compact lessons and indexes; timestamped maintenance reports are generated evidence and should remain out of normal commits unless a task explicitly requests them
- Verification Evidence (paths): .gitignore; scripts/doc_gardening.ps1; scripts/repo_size_check.ps1; scripts/doc_compaction_check.ps1; docs_cowokr/governance/01-ACCEPTANCE_GATE.md; docs_cowokr/changelog/06-repo_size_probe.md
- Agent Tool-Call Notes: did not delete existing generated reports; ignore rules make the current backlog non-disruptive while preserving local files
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if generated report files reappear in `git status`, update the generator target or ignore pattern rather than committing timestamped report noise
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-004
- Date: 2026-05-20
- Task/Scope: remove page-local store mirrors
- Symptom: after GOP summary ownership moved to `AnalysisSessionStore`, `RTSPAnalysisPage` still mirrored `m_gopHistory`, `m_qosSamples`, and `m_anomalySnapshots`
- Root Cause: assessment/export compatibility kept old page caches alive after store APIs were available
- Fix: removed the three page-local caches, made ingestion write only to `AnalysisSessionStore`, and switched assessment/export/evidence reads to store-backed QoS/NALU/anomaly data
- New Guardrail Added: page code must not add mirror caches for store-owned streams; adapt consumers to store APIs instead
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Assessment.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Export.cpp
- Agent Tool-Call Notes: when a scorer/exporter requires mutable references, use a narrow adapter at the call site instead of restoring page-owned history
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: verify `rg "m_gopHistory|m_qosSamples|m_anomalySnapshots"` stays empty before adding new diagnostics work
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-006
- Date: 2026-05-20
- Task/Scope: finish GOP summary store ownership cleanup
- Symptom: `RTSPAnalysisPage` still kept page-local GOP summary cache/build functions after `AnalysisSessionStore` was introduced
- Root Cause: the first decoupling step mirrored store data while keeping the old page aggregation path for compatibility
- Fix: removed page-local GOP summary cache/build logic and made `updateGopBar()` consume store NALU history and store GOP summaries directly; AI evidence snapshot now prefers store-backed QoS/NALU/anomaly/event data
- New Guardrail Added: GOP summary aggregation must have one owner, `AnalysisSessionStore`; page code can render or batch UI only
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; RTSP-Analyzer/src/analysis/AnalysisSessionStore.h; RTSP-Analyzer/src/analysis/AnalysisSessionStore.cpp
- Agent Tool-Call Notes: do not reintroduce page-level `GopSummaryItem` caches when adding future timeline/inventory tabs
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if a new consumer needs GOP/NALU evidence, add a store query or adapter rather than scanning page members
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-002
- Date: 2026-05-20
- Task/Scope: introduce RTSP Analyzer session data store boundary
- Symptom: packet windows, protocol distribution, GOP summary, and NALU counts were still gathered from page/widget-owned state, making each new diagnostic consumer depend on old UI internals
- Root Cause: `RTSPAnalysisPage` mixed session data ownership with tab rendering and model refresh wiring
- Fix: added `AnalysisSessionStore` in the analysis layer with bounded query APIs and wired packet/NALU/RTP/event ingestion into it while keeping existing tabs unchanged
- New Guardrail Added: new diagnostics consumers should query the session store or a narrow adapter, not scan `RTSPAnalysisPage` widget fields or trigger background tab refreshes
- Verification Evidence (paths): RTSP-Analyzer/src/analysis/AnalysisSessionStore.h; RTSP-Analyzer/src/analysis/AnalysisSessionStore.cpp; RTSP-Analyzer/src/analysis/RTSPDataModels.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: keep this as a data boundary only; do not use it as permission to add tabs, AI forensic tools, or probe protocol changes
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when adding Forensic Timeline, RTP Inventory, or AI diagnostic tools, start from `AnalysisSessionStore` queries and add missing store APIs before touching UI widgets
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-001
- Date: 2026-05-20
- Task/Scope: make GOP summary updates incremental
- Symptom: `updateGopBar()` rebuilt GOP summary items from the full NALU history on every batch timeout even after GOP painting stopped doing aggregation
- Root Cause: the page layer still treated GOP summaries as a derived view artifact instead of maintaining a cache with the same append cadence as NALU ingestion
- Fix: added a page-owned GOP summary cache that appends or updates the active GOP during `onNaluCaptured()`, and falls back to full rebuild only when history compacts, cache size mismatches, or legacy records lack `gop_index`
- New Guardrail Added: once the widget consumes GOP summaries, the page layer must keep those summaries warm at ingestion time and reserve full rebuilds for explicit fallback conditions
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: keep GOP summary cache ownership in `RTSPAnalysisPage`; do not push aggregation back into `GopBarWidget`
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when GOP updates become expensive, check for cache invalidation or history compaction before changing paint code
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-031
- Date: 2026-05-19
- Task/Scope: separate Deep Diagnosis tab-entry refresh from live packet rendering
- Symptom: the Deep Diagnosis tab entry path still used a heavy refresh chain, and packet display text derived RTP loss from static state inside `data()`
- Root Cause: tab priming and live update behavior were not explicitly separated, and Qt view access order made cross-row state in `data()` unstable
- Fix: limited tab-entry refresh to an explicit priming path with sampled metrics, removed `doItemsLayout()` from that path, and made packet info prefixes read existing packet health/gap fields only
- New Guardrail Added: table `data()` must not update cross-row diagnostic state; RTP loss labels should come from packet summaries produced by ingest/analysis paths
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/ExpertTableModel.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: treat tab-entry refresh as a low-frequency priming event and keep live packet updates on model-owned signals
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if packet labels vary while scrolling, inspect `data()` for hidden mutable state before changing packet ingestion
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-030
- Date: 2026-05-19
- Task/Scope: add Deep Diagnosis hot-path probes and move GOP paint work into update-time caches
- Symptom: table updates, protocol pie refreshes, and GOP painting had no small before/after metrics, and GOP paint still rebuilt or queried derived data during rendering
- Root Cause: the hot paths mixed data ingestion, aggregation, and rendering work, so repeated UI paints could perform packet-manager lookups and GOP rebuilding that belonged to data-update time
- Fix: added lightweight metrics for batch updates, filter scans, view refresh counts, protocol distribution scans, and GOP paint/cache timing; moved GOP frame byte/health/loss aggregation into `updateData()` caches and rendered GOP cards from page-owned summary items
- New Guardrail Added: render paths should consume cached summaries and emit bounded timing probes; packet table incremental filtering must flow through the batch update path to avoid duplicate filtered-index appends
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/ExpertTableModel.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.h; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: keep probes cheap and local; move aggregation out of paint only where the cached value has the same update cadence as input data
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when a paint path is hot, first check whether it is recomputing summaries or querying managers that can be cached during `updateData()`
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-029
- Date: 2026-05-19
- Task/Scope: reduce Deep Diagnosis table refresh churn in filter and batch update paths
- Symptom: Deep Diagnosis kept paying for full layout refreshes even when only the packet count changed, and filter rebuild logic was duplicated between full rescans and batch append handling
- Root Cause: the model treated every batch as a structural layout change and carried separate filter code paths for full rebuilds and incremental updates, so the table paid extra work even when the visible packet set did not change
- Fix: extracted a shared packet-matching predicate, rebuilt filter state through one helper, swapped pending batches out of the mutex before processing, and only emitted layout refreshes when the visible filtered set actually changed
- New Guardrail Added: the packet table should reuse one matching predicate for both full rebuilds and incremental appends, and batch updates should not force layout churn unless the visible row set changes
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/ExpertTableModel.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: first remove duplicated match logic, then reduce the number of layout signals that can fire per batch
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when Deep Diagnosis feels sluggish on live packets, check whether the model is still treating every batch as a full layout reset
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-028
- Date: 2026-05-19
- Task/Scope: remove shared tab-state globals from analysis page and packet table
- Symptom: tab-local packet detail and summary state could leak across UI paths because `RTSPAnalysisPage` and `ExpertTableModel` shared `extern` globals for last-selected frame and smart info summary cache
- Root Cause: page orchestration and table presentation were both reading from module-level shared state, so the packet table and detail view were coupled through invisible globals instead of instance-owned state
- Fix: moved the selected-frame marker onto `RTSPAnalysisPage`, moved the smart info cache into `ExpertTableModel`, and wrote smart info through the model instance when packets are ingested
- New Guardrail Added: UI tab state must be instance-owned; packet detail caches and selection markers must not live as cross-file globals
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSP-Analyzer/src/ui/qt/ExpertTableModel.h; RTSP-Analyzer/src/ui/qt/ExpertTableModel.cpp; docs_cowokr/Architecture/12-MODULES.md; docs_cowokr/Architecture/14-PROJECT_OVERVIEW.md
- Agent Tool-Call Notes: start with the smallest state boundary that removes an `extern` dependency, then wire the model write path before trying to split bigger presenters
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when a tab breaks another tab, first look for globals or shared caches in the UI layer before refactoring the whole page
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-027
- Date: 2026-05-19
- Task/Scope: decouple Deep Diagnosis visibility from packet flush cadence
- Symptom: Deep Diagnosis could go empty again when the tab visibility toggle effectively drove the TShark batch interval to zero or suppressed packet flushing
- Root Cause: the Deep Diagnosis UI checkbox was being reused as a transport cadence control, so hiding or disabling the tab could indirectly stop pending packets from flushing into the model
- Fix: kept packet ingestion cadence fixed at the target batch interval and made tab visibility affect only the tab registry, not the TShark flush path
- New Guardrail Added: tab visibility must not control packet ingestion timing; data flow and UI visibility are separate concerns
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupDashboard.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: remove the visibility-to-cadence coupling instead of trying to compensate with more refresh calls
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if Deep Diagnosis empties out when the tab is hidden or toggled, inspect tab-visibility side effects on the packet flush cadence
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-026
- Date: 2026-05-19
- Task/Scope: separate frame number labels from frame health ribbon text in frame-expand mode
- Symptom: `#14` style frame-number markers overlapped with the `OK` / loss-status text in the bottom ribbon when frame-expand was zoomed in
- Root Cause: both the frame number tag and the health state label were being painted inside the same lower ribbon band, so the inspection labels competed for the same horizontal space
- Fix: moved the frame number tag into the main bar corner area and kept the bottom ribbon reserved for health/status text only
- New Guardrail Added: frame-expand mode must never place the `#frame` tag on top of the health ribbon text
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: fix the label collision by separating the semantic zones, not by shrinking the text until it fits
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if frame labels collide with ribbon text, move one of them to a different semantic band instead of tuning font sizes only
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-025
- Date: 2026-05-19
- Task/Scope: raise frame-expand zoom ceiling and emphasize I-frame inspection readability
- Symptom: frame-expand mode could not zoom far enough for comfortable I-frame inspection, so IDR frames stayed visually too small relative to neighboring dependent frames
- Root Cause: the shared frame/GOP widget capped zoom too early and did not give IDR frames extra emphasis once the user was deep enough into frame inspection mode
- Fix: raised the frame-view zoom ceiling, added stronger IDR label emphasis at higher zoom levels, and rendered an explicit IDR tag to make keyframes easier to distinguish from P/B frames
- New Guardrail Added: frame-expand mode should support deep inspection zoom, and IDR frames should become more prominent as zoom increases
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: keep the change frame-view only; do not alter GOP card layout or the legacy frame-strip semantics
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if I-frames are hard to read, first raise the zoom ceiling and add stronger IDR emphasis before changing the data model
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-024
- Date: 2026-05-19
- Task/Scope: lock GOP follow state and unify single-packet deep analysis ingestion
- Symptom: historical GOP cards could be pulled back to the live edge after manual drag or wheel inspection, and Deep Diagnosis still appeared empty when only the single-packet TShark path was active
- Root Cause: the GOP widget updated offsets without explicitly broadcasting follow-mode cancellation on user pan/zoom interactions, and the TShark single-packet signal only cached detail metadata instead of entering the packet model
- Fix: emitted follow-state changes from the GOP widget on every manual pan/zoom trigger, synchronized the follow toggle in the page controller, and routed the TShark single-packet path through the same packet ingestion handler used by batch/offline completion
- New Guardrail Added: manual GOP inspection must hard-stop live-edge follow, and every packet-producing TShark signal must share one ingestion path into the packet manager
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: fix the interaction state first, then unify packet ingestion, instead of trying to compensate with a repaint or timer hack
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when GOP history keeps snapping back to live, inspect the follow-state transitions before changing the paint code; when Deep Diagnosis is empty, trace every TShark signal into the packet manager
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-023
- Date: 2026-05-19
- Task/Scope: unify deep analysis packet ingestion across live and offline TShark paths
- Symptom: Deep Diagnosis could appear empty even though capture or offline analysis was running, because only one TShark signal path fed the packet model
- Root Cause: the UI connected `packetsReceivedBatch` into the packet manager, but `analysisFinished` was not routed through the same ingestion path
- Fix: unified TShark packet ingestion into one shared handler and wired both batch and offline-complete signals into it, then forced an expert-model refresh after ingestion
- New Guardrail Added: if a packet view can be fed by multiple capture modes, all modes must share the same ingestion path into the model
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSP-Analyzer/src/infrastructure/network/TSharkProcess.cpp; RTSP-Analyzer/src/ui/qt/ExpertTableModel.cpp
- Agent Tool-Call Notes: the safest fix was to merge the two signal paths instead of adding another refresh timer
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when Deep Diagnosis looks empty, confirm every packet-producing signal reaches the same model ingestion path before changing the view
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-022
- Date: 2026-05-19
- Task/Scope: pre-IDR GOP lead-in and zoom clamp repair
- Symptom: early P frames were still accumulating under GOP #1 before the first IDR appeared, and zooming out could make the GOP cards disappear from view
- Root Cause: the analyzer still forced the pre-IDR lead-in into GOP index 1, and the widget zoom/pan logic did not clamp the visible stream to the content bounds
- Fix: stopped assigning a synthetic GOP index before the first IDR, labeled the lead-in as a prelude segment in the GOP view, and added zoom-anchor plus pan clamping logic for the pipeline track
- New Guardrail Added: do not promote pre-IDR frames into a real GOP; preserve the current view anchor and clamp the stream when zooming
- Verification Evidence (paths): RTSP-Analyzer/src/analysis/RTSPAnalyzerThread.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: the safe path was to fix the GOP identity source first, then lock the viewport behavior
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if GOP #1 keeps growing before the first I-frame, inspect the analyzer assignment path before touching the paint code
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-021
- Date: 2026-05-19
- Task/Scope: fix GOP sliding labels and stale growth behavior
- Symptom: the first GOP stayed visually dominant, `P` counts looked like they were accumulating on GOP #1, and the footer label `1->18` was not self-explanatory
- Root Cause: the GOP strip used a mixed width model and a raw frame-range footer, so the pipeline read like a growing counter instead of a sequence of discrete GOP segments
- Fix: tightened the GOP card width to a fixed band, made the view follow the live edge, and replaced the raw range footer with a stage label plus representative frame reference
- New Guardrail Added: GOP overview labels must be human-readable at a glance; avoid exposing raw frame ranges when a semantic stage label is enough
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: the key was to stop deriving visible card width from growing frame content
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when a GOP card appears to keep growing, check whether the visible width is tied to content count instead of GOP position
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-020
- Date: 2026-05-19
- Task/Scope: GOP pipeline motion smoothing
- Symptom: GOP cards moved correctly but the horizontal flow still felt too snapped and mechanical during updates
- Root Cause: the pipeline view was using a direct offset update without any easing layer, so the stream changed position abruptly
- Fix: added a lightweight pan animation layer to the GOP view, kept drag motion responsive, and let the card stream settle smoothly to the target offset
- New Guardrail Added: if GOP view motion feels jumpy, add easing on the display offset instead of rewriting the data model
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.h; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: the safest improvement was to smooth the presentation offset rather than introduce a heavier animation subsystem
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when a GOP pipeline feels too static, smooth the displayed offset before adding more visual chrome
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-019
- Date: 2026-05-19
- Task/Scope: split GOP pipeline view from legacy frame fallback
- Symptom: frame-expand mode still leaked GOP semantics, while GOP-expand mode read as isolated cards instead of a continuous horizontal pipeline
- Root Cause: the widget kept one mixed paint path for both modes, so the fallback inherited GOP labels and the GOP view did not have a dedicated stream layout
- Fix: split `GopBarWidget` into separate GOP and frame paint paths, kept the legacy frame strip free of GOP labels, and rendered GOP summaries as a horizontally scrollable pipeline of consecutive GOP cards
- New Guardrail Added: frame fallback must never surface GOP labels; GOP mode must stay summary-first and stream horizontally as GOP units
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.h; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: the safest fix was to split the paint logic before tightening the card visuals
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when a legacy fallback and a new GOP layout start sharing text or badges, split the rendering paths before adjusting the visuals
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-018
- Date: 2026-05-19
- Task/Scope: GOP band identity split from frame identity
- Symptom: the GOP band view and packet health lookup were sharing one frame counter, so the UI could collapse frame-level diagnostics into a single visible GOP span
- Root Cause: `video_frame_no` was being reused as a GOP label, while the AI preview also lacked an explicit source-partition note for the shared GOP evidence
- Fix: introduced a separate `gop_index` alongside monotonic `video_frame_no`, labeled GOP bands from the GOP index, and made the AI preview call out the shared vs tab-local source boundary explicitly
- New Guardrail Added: frame identity and GOP identity must stay separate; packet lookup should use the frame number and band grouping should use the GOP index
- Verification Evidence (paths): RTSP-Analyzer/src/common/Types.h; RTSP-Analyzer/src/analysis/RTSPAnalyzerThread.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: the smallest safe repair was to introduce a second index instead of overloading the existing frame number again
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when a visual timeline and a packet lookup both depend on the same identifier, split the identifier before changing the render logic
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-015
- Date: 2026-05-19
- Task/Scope: probe capture re-entry regression after interface-detection coupling
- Symptom: Probe stayed connected and heartbeat ACKs were normal, but `START_CAPTURE` never reached `RTSPProbe.exe`, so Deep Diagnosis remained empty again after a later change
- Root Cause: the frontend capture path let local `tshark` interface auto-detection act as a hard gate; when `detectInterfaceForHost()` returned empty, the code returned before `sendStartCapture()`, so a probe-ready session still never armed capture
- Fix: removed the capture-blocking dependency on local interface auto-detection, treated `AUTO` as a valid request path, and added a status-change fallback that re-arms `SUBSCRIBE_DIAGNOSIS + START_CAPTURE` when analysis enters a connected/playing state
- New Guardrail Added: never let frontend NIC discovery be the only path to `START_CAPTURE`; auto-detection must be advisory, not a hard stop, and probe capture must fail loudly instead of silently suppressing the command
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/infrastructure/network/ProbeClient.cpp; probe log showing `Received START_CAPTURE` after the fix
- Agent Tool-Call Notes: the safest repair was to move the probe armament decision out of the local NIC probe and into the connected/playing state, so interface lookup can no longer suppress capture
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when probe heartbeats are present but capture is absent, inspect every early-return before `sendStartCapture()` before changing the probe backend
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-017
- Date: 2026-05-19
- Task/Scope: GOP band labels and mirror-tree repo hygiene
- Symptom: GOP band view could look stuck on `GOP 1`, and `_rehost/` stayed in the working tree as a mirror artifact
- Root Cause: the band title still depended on the representative frame label, and the mirror directory was left as an untracked workspace tree instead of a local ignore rule
- Fix: switched the GOP band title to a sequential GOP index while keeping the representative frame number as secondary metadata, and added `/_rehost/` to `.gitignore`
- New Guardrail Added: visual GOP labels should be based on band order, not just frame numbers; mirror trees belong in ignore rules unless they are intentionally versioned
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; .gitignore
- Agent Tool-Call Notes: the safest fix was to preserve the existing frame mapping for click-through while changing only the band label semantics
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if a GOP band title looks stuck, inspect the label source before changing the span builder
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-016
- Date: 2026-05-19
- Task/Scope: AI context layering and tab-scoped refresh decoupling
- Symptom: deep diagnosis and AI analysis still felt coupled because a single context snapshot mixed shared diagnostics with tab-local UI labels, and preview refreshes were driven from global countdown ticks
- Root Cause: the AI preview path treated packet/GOP/deep labels as primary evidence and refreshed the AI sidebar even when the AI tab was not active, which blurred the boundary between shared evidence and view state
- Fix: added a shared-vs-view context layer in the AI snapshot, marked deep analysis and AI sidebar overlays with explicit source metadata, and gated preview refresh to the active AI tab
- New Guardrail Added: shared diagnostic caches must stay separate from tab-local UI overlays; preview text should label source partitions explicitly so tab state is never mistaken for missing evidence
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp
- Agent Tool-Call Notes: the safest first step was to add explicit source partitions without changing the underlying packet/GOP/signaling caches
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if a tab preview looks empty, inspect whether the data is missing or only hidden behind a tab-scoped overlay before changing the shared cache
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-014
