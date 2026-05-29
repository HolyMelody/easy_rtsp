# Lessons Learned Ledger Archive - Part 2

Older lessons moved out of `06-LESSONS_LEARNED_HISTORY_20260519_20260525.md` to keep the active archive compact.

- Lesson ID: LL-20260518-014
- Date: 2026-05-18
- Task/Scope: GOP timeline overlap spacing correction
- Symptom: GOP summary text and custom timeline painting overlapped in compact panel space
- Root Cause: layout spacing and minimum heights were too tight while the paint routine used cramped vertical regions
- Fix: increased GOP timeline widget minimum height, added extra layout spacing for the summary row, and split the custom paint area into explicit header/band/strip/footer zones
- New Guardrail Added: any custom-painted timeline panel must reserve explicit vertical zones for text and graphics, not rely on inferred spare height
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp
- Agent Tool-Call Notes: rebuilt `rtsp_analyzer_core` immediately after the spacing patch to verify no compile regression
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when overlap appears in a mixed text/canvas panel, tune both container spacing and painter bounds in the same patch
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-014
- Date: 2026-05-19
- Task/Scope: GOP overview moved from frame strip aggregation to page-level GOP summaries
- Symptom: the GOP view still rendered a frame timeline with GOP overlays, so different GOPs were not first-class cards and the UI could not surface per-GOP stats cleanly
- Root Cause: the widget was rebuilding GOP spans from raw NALU history inside paint code instead of consuming a pre-aggregated GOP summary model from the page data layer
- Fix: introduced a page-owned GOP summary model, moved GOP aggregation into `RTSPAnalysisPage_Data.cpp`, and reworked `GopBarWidget` to render GOP cards with a reversible frame fallback
- New Guardrail Added: GOP visuals must consume pre-aggregated GOP summaries; paint paths should not derive GOP boundaries from raw frame history
- Verification Evidence (paths): RTSP-Analyzer/src/analysis/RTSPDataModels.h; RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when a GOP view still looks frame-shaped, inspect the data flow first and move aggregation out of the widget before changing paint details


---
- Lesson ID: LL-20260519-015
- Date: 2026-05-19
- Task/Scope: restore legacy frame-strip semantics while keeping GOP card scrolling
- Symptom: the fallback frame view lost its original `I/P/B` labels and health ribbon states after the GOP card refactor, which changed the meaning of the legacy mode
- Root Cause: the GOP refactor overwrote the old frame-strip paint path instead of keeping it intact as the reversible fallback view
- Fix: restored the original frame-strip rendering semantics in `GopBarWidget`, kept GOP mode as the card-based scroll view, and ensured card hit-testing follows the visible GOP cards
- New Guardrail Added: when a GOP card view is added, the fallback frame view must preserve the prior frame labels and health ribbon behavior exactly
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if a fallback visualization exists, diff it against the last known good frame rendering before changing any labels or health badges


---
- Lesson ID: LL-20260518-013
- Date: 2026-05-18
- Task/Scope: GOP card view rollout and docs-gate recovery
- Symptom: the GOP UI changes compiled locally but the docs sync gate still failed, and the earlier build logs were pointing at the wrong source mirror / stale path context
- Root Cause: the workflow mixed sandbox-relative and real-repo paths, so the gate checks were reading a different working root than the one being edited
- Fix: kept the GOP card view reversible with a legacy fallback, added the GOP selection summary and toggle wiring, and updated the active architecture contract plus lessons so the docs gate sees the UI contract change
- New Guardrail Added: when a repo has mirror/rehost trees, verify the exact build root before interpreting compile or docs-gate failures; do not assume the first path variant is authoritative
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/GopBarWidget.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: fixed the UI wiring first, then used the docs contract to record the reversible GOP view expectation and unblock the sync gate
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if a build log references a different root than the edited tree, reconcile the root mapping before chasing the compile error
- Related Commit(s): pending


---
- Lesson ID: LL-20260522-002
- Date: 2026-05-22
- Task/Scope: Deep Diagnosis empty-data recurrence专题 and probe capture startup hardening
- Symptom: Deep Diagnosis, RTP Inventory, and Forensic Timeline could still all show no data again after multiple earlier fixes, even while probe connection status looked healthy.
- Root Cause: this class of failure kept recurring because the startup contract was fragmented across multiple layers: (1) probe capture could be armed from several callbacks (`play`, probe-connected, session-status, linkage toggle), creating duplicate `START_CAPTURE` / delayed `RESET_CAPTURE` races; (2) "probe connected" was repeatedly treated as evidence, even though packet ingestion (`packetSummaryReceived`) is the real acceptance boundary; (3) packet producers and tab refresh logic had historically regressed independently, so later UI or lifecycle edits could re-break ingestion without obviously touching Deep Diagnosis code.
- Fix: centralized probe capture arming behind one idempotent helper with de-duplication signature and bounded watchdog, reset that state explicitly on stop/shutdown/session reset, kept packet-facing tabs on deterministic visible refresh, and updated architecture + acceptance docs so future probe/tab work must prove packet-ingestion evidence instead of connection-only status.
- New Guardrail Added: Deep Diagnosis capture startup must have one owner, one ingestion path, one bounded watchdog, and one evidence rule: no packet summaries within the startup window means the run is failing, regardless of connection state.
- Verification Evidence (paths): RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage.h; RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage.cpp; RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_UI.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md; docs_cowokr/governance/01-ACCEPTANCE_GATE.md
- Agent Tool-Call Notes: reviewed git history plus lessons first, identified repeated regression families, then constrained the startup contract in code and docs instead of applying another isolated UI refresh patch.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: High
- Reuse Instruction for Next Agent: if Deep Diagnosis is empty again, first audit whether any new callback can still send `START_CAPTURE` or `RESET_CAPTURE` outside the shared helper; then verify packet-ingestion evidence before touching the table view.
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-012
- Date: 2026-05-18
- Task/Scope: repo-root-independent maintenance scripts and protocol pie stats alignment
- Symptom: helper scripts failed when they tried to change location inside the current PowerShell session, and the deep-diagnosis pie chart showed only coarse RTSP/Other buckets instead of the visible packet protocols
- Root Cause: the maintenance scripts depended on session-relative `Set-Location` / `Push-Location`, and the pie summary path was still aggregating semantic buckets instead of the visible table protocol labels
- Fix: rewrote the maintenance scripts to use explicit repo-root paths, corrected architecture manifest generation to preserve relative source paths, and switched the pie chart to count the visible protocol labels directly
- New Guardrail Added: helper scripts must not depend on changing the caller's location; protocol UI summaries should be driven from the same visible packet labels the table shows
- Verification Evidence (paths): scripts/check_large_files.ps1; scripts/sync_architecture.ps1; scripts/check_docs_sync.ps1; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; docs_cowokr/Architecture/file_manifest.json
- Agent Tool-Call Notes: fixed the manifest generator first so the docs gate reflects source paths correctly, then aligned the chart with the table-facing protocol labels
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if a script works manually but fails in CI or the current shell, remove session-location dependence before changing the business logic
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-011
- Date: 2026-05-18
- Task/Scope: probe deep-diagnosis capture failure and empty-data recovery
- Symptom: deep diagnosis stayed empty even though the frontend connected to RTSPProbe.exe, and probe status messages were not actionable
- Root Cause: the probe path still allowed a silent empty-interface fallback in tshark capture selection, while diagnostic ACK text was emitted as raw UTF-8 and got misread by the frontend QDataStream parser
- Fix: removed the empty-interface fallback, made capture start fail fast when no interface is selected, serialized probe ACK text with QDataStream, and surfaced WARN/ERROR feedback into the analysis page status/log path
- New Guardrail Added: if auto interface detection fails, stop before START_CAPTURE and tell the user to select a NIC manually; never guess an interface or hide probe feedback in a mismatched payload format
- Verification Evidence (paths): RTSP-Analyzer - back/src/probe/ProbeControlCenter.cpp; RTSP-Analyzer - back/src/probe/TSharkCommandBuilder.cpp; RTSP-Analyzer - back/src/probe/TSharkProcess.cpp; RTSP-Analyzer/src/infrastructure/network/ProbeClient.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp
- Agent Tool-Call Notes: fixed the probe text-ack framing first, then closed the empty-interface fallback so the deep-diagnosis path fails loudly instead of silently producing no rows
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when deep diagnosis is empty but the probe is connected, inspect the capture-interface path and the message framing before blaming the table view
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-010
- Date: 2026-05-18
- Task/Scope: RTSP AI tool selection prompt and bounded expansion flow
- Symptom: local tool support existed, but the request path still relied too much on a static context bundle and generic state text
- Root Cause: tool suggestions were not being surfaced as explicit analysis guidance to the model, so the agent had no strong nudge to expand from summary to bounded evidence
- Fix: added a tool-selection prompt from the orchestrator, threaded it into the analysis request content, and kept the expansion path local-first and bounded
- New Guardrail Added: when the summary is insufficient, present the local expansion candidates explicitly in the model prompt before asking for deeper evidence
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/AiAnalysisOrchestrator.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: the selection prompt now lists candidate tools and reminds the model to keep each call bounded and justified
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if the model is not expanding when it should, inspect the prompt path before adding more tools
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-009
- Date: 2026-05-18
- Task/Scope: RTSP signaling / SDP / SPS runtime-visible diagnostics
- Symptom: code-level semantic fields existed, but the live UI still looked RTP-dominant and unchanged
- Root Cause: the display path was still driven by raw protocol counts and unqualified labels, so the new semantic facts were not visually dominant in the runtime panels
- Fix: shifted the visible deep-analysis view toward RTSP/SDP/RTCP/parameter-set semantics, added stateful labels to signaling and sequence rendering, and kept SDP translation explicitly semantic-first
- New Guardrail Added: runtime-visible acceptance is mandatory; do not treat context injection or code diff presence as success unless the live panel shows the semantic change
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/SequenceDiagramWidget.cpp; RTSP-Analyzer/src/analysis/SDPTranslationHelper.cpp
- Agent Tool-Call Notes: validated the active runtime path first, then fixed the visible presentation layer instead of expanding raw diagnostics
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if a diagnostic UI still "looks unchanged", inspect the active render/data source path before adding more fields
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-008
- Date: 2026-05-18
- Task/Scope: screenshot evidence policy simplification
- Symptom: UI evidence policy required an agent-generated screenshot artifact under `artifacts/ui/`
- Root Cause: the workflow had drifted toward an unnecessary auto-capture expectation for UI-impacting changes
- Fix: removed the auto-screenshot requirement from the agent contract and acceptance docs, deleted the stale screenshot artifact, and changed the flow to ask the user to capture screenshots into the shared `artifacts/ui/current/` or `artifacts/ui/baseline/` folders when needed
- New Guardrail Added: UI evidence is request-driven; agents should point the user at the save location instead of trying to fabricate an artifact
- Verification Evidence (paths): AGENTS.md; artifacts/README.md; docs_cowokr/governance/01-ACCEPTANCE_GATE.md; docs_cowokr/governance/templates/01-TASK_INPUT_TEMPLATE.md; docs_cowokr/governance/08-OPS_FEEDBACK_CLOSED_LOOP.md; artifacts/ui/
- Agent Tool-Call Notes: removed the old png from `artifacts/ui/` and updated the policy docs to reflect the new user-capture flow
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when a UI screenshot is needed, ask the user to save it under `artifacts/ui/current/` or `artifacts/ui/baseline/` instead of treating capture as an agent responsibility
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-007
- Date: 2026-05-18
- Task/Scope: RTSP AI on-demand local tool orchestration
- Symptom: AI analysis only had one-shot JSON injection and could not ask for deeper local evidence when the summary was insufficient
- Root Cause: the analysis flow had a static context bundle but no bounded local tool contract or multi-round orchestration path
- Fix: added a local AI tool catalog and tool execution helpers in `RTSPAnalysisPage`, then wired `onAiRunAnalysis()` to support bounded multi-round tool requests; updated the architecture contract with the tool list and trigger rules
- New Guardrail Added: AI tool calls must include a reason, must stay bounded, and must prefer local evidence before any external reasoning path
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: implemented the first local-tool layer directly in the session page so MCP can be added later without changing the bounded contract
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if a future AI question needs more detail, extend the local tool catalog first and keep outputs windowed
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-006
- Date: 2026-05-18
- Task/Scope: batch compaction of long todo plan cards
- Symptom: several sibling `todo` plan files still carried long narrative and plan history
- Root Cause: the active `todo` directory had accumulated full plan prose instead of routing cards
- Fix: batch rewrote the remaining medium-length todo files into short current cards and paired history companions
- New Guardrail Added: when multiple sibling plans share the same compaction problem, batch them in one pass
- Verification Evidence (paths): docs_cowokr/todo/05-MinRisk_Execution_Report.md; docs_cowokr/todo/16-Phased-Execution-Report-AI-AV-Analysis_CURRENT.md; docs_cowokr/todo/18-AI-Context-Runtime-Handoff.md
- Agent Tool-Call Notes: performed one compaction pass across sibling plans instead of processing each file as a separate workflow
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if several plan files share the same hygiene issue, batch them together and keep the current cards as routing-only
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-003
- Date: 2026-05-18
- Task/Scope: architecture contract compaction for AI context
- Symptom: `Architecture/16` had become too long for a low-context active entry
- Root Cause: the active contract mixed the current semantic contract with long explanatory history and fix narrative
- Fix: split the contract into a compact active file and a history companion, leaving only bounded facts and read-next links in the active file
- New Guardrail Added: architecture contracts should be compact active entries; historical derivation belongs in `_HISTORY` files
- Verification Evidence (paths): docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: rewrote the active contract as a concise fact source
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if an architecture contract starts reading like a report, split it before the next run
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-004
- Date: 2026-05-20
- Task/Scope: RTSPAnalysisPage tab registration decoupling
- Symptom: adding an analysis tab required touching creation, visibility, and refresh routing logic in separate widget-specific branches
- Root Cause: tab metadata did not carry a stable id or refresh boundary, so refresh code had to compare concrete widget pointers
- Fix: introduced a page-local tab descriptor with id, title, widget, visible state, controller, and optional refresh callback; tab setup now registers each tab once and tab-entry refresh dispatches through the descriptor
- New Guardrail Added: future analysis tabs should register once after widget creation and keep refresh callbacks view-local; shared diagnostic data must not depend on tab widgets
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; docs_cowokr/Architecture/12-MODULES.md; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: kept this as infrastructure only; no Forensic Timeline, RTP Inventory, AI forensic feature, SPS/PPS/VPS UI, probe protocol, data aggregation, ExpertTableModel, or GopBarWidget change
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when adding a tab, create the widget and add one `registerAnalysisTab` call with a bounded refresh callback if needed
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-002
- Date: 2026-05-18
- Task/Scope: summary and AI context contract compression
- Symptom: signaling / SDP / SPS handoff prose and AI context semantics were at risk of becoming a second long-form explanation layer
- Root Cause: summary files were carrying too much narrative, while the actual semantic contract lived in the architecture doc
- Fix: shortened the summary handoff to a compact snapshot and made `Architecture/16` the source of truth for AI context fields and evidence hierarchy
- New Guardrail Added: keep summary docs short; keep AI context semantics in the architecture contract; update the contract instead of extending summary prose
- Verification Evidence (paths): docs_cowokr/summary/06-Signaling-SDP-SPS-Regression-Handoff.md; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: rewrote the handoff as a compact snapshot and aligned the semantic field list with the contract doc
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when a summary starts describing the contract in detail, move the contract details back into Architecture/16 and keep the summary short
- Related Commit(s): pending


---
- Lesson ID: LL-20260518-001
- Date: 2026-05-18
- Task/Scope: harness context reduction and navigation priority reset
- Symptom: active harness context was too thick; repeated summary-style injection increased token cost and reduced focus
- Root Cause: lessons, navigation, and general governance were too spread out, and the workflow lacked a hard "lessons first" entry contract
- Fix: collapsed active guidance into a short lessons-led navigation path, shortened AI usage guidance, and reduced task navigation to deterministic routing tables
- New Guardrail Added: lessons are the first read; task navigation is the second read; summaries are event snapshots only; do not re-summarize history unless scope changes
- Verification Evidence (paths): docs_cowokr/Architecture/02-AI_USAGE_GUIDE.md; docs_cowokr/Architecture/13-PROJECT_MAP.md; docs_cowokr/Architecture/14-PROJECT_OVERVIEW.md; docs_cowokr/Architecture/15-TASK_NAVIGATION.md
- Agent Tool-Call Notes: this change intentionally favors short stable paths and high reuse over full explanatory prose
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if you need to decide where to read next, start from lessons and task navigation before opening source files
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-007
- Date: 2026-05-20
- Task/Scope: Engine Control visibility and RTP inventory row copy
- Symptom: Forensic Timeline and RTP Inventory were present as tabs but lacked explicit Engine Controls visibility toggles, and RTP Inventory only supported single-row selection without row-oriented copy.
- Root Cause: the new tabs were wired through the registry, but the control surface and inventory interaction model were not finished.
- Fix: added Engine Controls toggles for Forensic Timeline and RTP Inventory, switched inventory selection to extended row selection, and added row-wise clipboard export with tab-separated columns.
- New Guardrail Added: new analysis tabs should get a visibility toggle in Engine Controls, and table inventories should support full-row multi-select copy when users need audit-style export.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupDashboard.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp; RTSP-Analyzer/src/ui/qt/RtpStreamInventoryWidget.h; RTSP-Analyzer/src/ui/qt/RtpStreamInventoryWidget.cpp
- Agent Tool-Call Notes: did not change AI logic, probe protocol, GopBarWidget, or ExpertTableModel.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: keep Engine Control toggles mapped to existing tab registry visibility rather than introducing a separate refresh path.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-003
- Date: 2026-05-20
- Task/Scope: RTSP Analyzer decoupling closeout
- Symptom: score update paths still used `const_cast` to pass store-owned QoS and NALU history into `ScoresContext`, and architecture notes still mentioned page-owned GOP summary caches.
- Root Cause: `ScoresContext` modeled read-only scoring inputs as mutable pointers after GOP/QoS ownership moved to `AnalysisSessionStore`.
- Fix: made `ScoresContext` read-only sample/history/SDP pointers const, removed the cast call sites, and aligned GOP summary architecture notes with store-owned aggregation.
- New Guardrail Added: scoring, AI evidence, and GOP rendering consumers should accept store-backed facts as read-only inputs instead of casting away constness or mirroring page-local caches.
- Verification Evidence (paths): RTSP-Analyzer/src/analysis/ScoresUpdater.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Assessment.cpp; RTSP-Analyzer/src/ui/qt/AiEvidenceProvider.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: did not add tabs, AI tools, probe protocol changes, or ExpertTableModel/GopBarWidget performance changes.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if a read path needs session facts, extend const store/provider APIs first; do not reintroduce page-local GOP summary ownership.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-009
- Date: 2026-05-20
- Task/Scope: AI diagnostic event forensics v1
- Symptom: `diagnostic_event_window` appeared in the AI evidence boundary but still returned a reserved error, so AI could not progressively inspect diagnostic events.
- Root Cause: diagnostic events were present in the session snapshot, but the provider had no bounded filter/output implementation or context timeline summary.
- Fix: implemented provider-backed `diagnostic_event_window`, added `diagnostic_event_timeline` to AI context, and exposed the tool in the orchestrator catalog with bounded arguments and required reason.
- New Guardrail Added: AI forensic expansion must stay tool-driven and bounded; raw event excerpts require both `include_raw=true` and `includeSensitive=true`.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/AiEvidenceProvider.cpp; RTSP-Analyzer/src/ui/qt/AiAnalysisOrchestrator.cpp; docs_cowokr/Architecture/02-AI_USAGE_GUIDE.md; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: no new UI tab, RTP Inventory UI, Forensic Timeline UI, probe protocol change, ExpertTableModel change, or GopBarWidget change.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: expose new AI forensic evidence first as bounded provider tools, then advertise them in the catalog; do not put full payloads into prompt context.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-002
- Date: 2026-05-20
- Task/Scope: AI evidence provider decoupling
- Symptom: AI context and local tool evidence were assembled inside the UI page and could read tab widget state directly.
- Root Cause: the AI context builder mixed shared diagnostic facts, tab-local view overlays, and local tool windows in one page method.
- Fix: added `AiEvidenceProvider` as the bounded evidence read boundary and routed AI context snapshots plus local tool execution through a provider snapshot.
- New Guardrail Added: AI evidence must come from provider/session-owned data with explicit limits/windows; future diagnostic event tools should extend the provider before touching tabs.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/AiEvidenceProvider.h; RTSP-Analyzer/src/ui/qt/AiEvidenceProvider.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; docs_cowokr/Architecture/02-AI_USAGE_GUIDE.md; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: did not add a new tab, forensic timeline, SPS/PPS/VPS UI, or probe protocol changes.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: keep new AI tools behind `AiEvidenceProvider` and preserve bounded arguments before exposing them in `AiAnalysisOrchestrator`.
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-001
- Date: 2026-05-19
- Task/Scope: GOP timeline revertable dual-mode layout
- Symptom: the new GOP band view overran the old timeline space and could not be cleanly switched back
- Root Cause: the view mode was treated as a one-way visual replacement instead of a reversible state toggle
- Fix: defaulted the page back to legacy timeline mode, bound the toggle button to switch between legacy and band views, and constrained the new band view height and text rendering so it only occupies space when enabled
- New Guardrail Added: new GOP layouts must preserve a visible legacy fallback and must not reserve expanded space while disabled
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp
- Agent Tool-Call Notes: kept the old timeline as the default return state instead of forcing the new layout permanently
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if a layout rewrite is rejected, restore the previous mode as the default and make the new mode opt-in
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-002
- Date: 2026-05-19
- Task/Scope: tab coupling and deep-analysis data visibility
- Symptom: different tabs appeared to interfere with each other, and deep analysis sometimes looked like it had no data
- Root Cause: multiple tabs shared the same global diagnostic state, AI context snapshot, event timeline, packet cache, and GOP cache, so UI refreshes and context generation were tightly coupled across modules instead of isolated per view
- Fix: surfaced the coupling issue explicitly, kept the bounded AI context as the single source of truth, and identified the need to decouple per-tab view state from shared diagnostic data
- New Guardrail Added: tab-specific UI state should not be mixed with shared diagnostic caches; AI preview text must reflect all key bounded sections, including deep analysis
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; RTSP-Analyzer/src/ui/qt/AiAnalysisOrchestrator.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupDeep.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp
- Agent Tool-Call Notes: the coupling problem is architectural, not just a label or button issue
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: split shared diagnostic caches from per-tab UI state, and keep AI context preview builders aligned with the full bounded context
- Related Commit(s): pending


---
- Lesson ID: LL-20260519-003
- Date: 2026-05-19
- Task/Scope: live fingerprint visibility and shutdown serialization
- Symptom: the live SPS fingerprint panel stayed on waiting even when SDP already carried parameter sets, and closing the window without Stop could surface debug errors from late async callbacks
- Root Cause: live fingerprint output only exposed in-stream SPS/PPS/VPS state, while shutdown relied on scattered stop paths and delayed startup callbacks could still run during teardown
- Fix: added an SDP reference fingerprint line when no live NALU fingerprint is available, centralized close/destructor teardown through `beginShutdown()`, and guarded deferred startup callbacks plus packet ingestion during shutdown
- New Guardrail Added: async startup and packet callbacks must early-return once shutdown begins, and live fingerprint UI should distinguish in-stream evidence from SDP reference evidence
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Events.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: kept the fix local to the page lifecycle and direct packet/live-fingerprint path
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if close-time errors reappear, audit delayed `singleShot` work and packet callbacks before broadening the shutdown path
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-001
- Date: 2026-05-20
- Task/Scope: RTSPAnalysisPage tab refresh decoupling
- Symptom: live packet updates could dirty multiple tab surfaces and refresh Deep Diagnosis side views directly from the packet-update slot.
- Root Cause: packet ingestion, tab visibility, and tab-local redraw work were coupled in page callbacks instead of flowing through one visible-tab refresh boundary.
- Fix: routed packet/GOP changes through dirty tab markers and registered per-tab refresh callbacks, with Deep Diagnosis owning protocol pie refresh and first-entry model priming from one callback.
- Follow-up: removed the remaining live TShark packet/batch `forceRefresh()` path; only offline analysis completion, freeze state transitions, and tab priming should force a model refresh.
- New Guardrail Added: data arrival should mark tabs dirty; only the current visible tab should run heavy refresh or layout work.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp; docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md
- Agent Tool-Call Notes: kept the change to page-level refresh routing and did not add new tabs or new AI forensic workflows.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: add future tab refresh behavior as a registry callback and mark dirty from data arrival; do not refresh background tab widgets from ingestion slots.
- Related Commit(s): pending


---
- Lesson ID: LL-20260520-002
- Date: 2026-05-20
- Task/Scope: RTSPAnalysisPage tab parent correction
- Symptom: several analysis tabs were still parented to `this`, which let hidden tab pages overlap the main splitter or sit outside the tab container.
- Root Cause: tab setup functions mixed `this` and `m_analysisTabs` as parents, while some pages were not hidden after registration.
- Fix: moved the remaining tab pages and QoS scroll area under `m_analysisTabs`, hid them on creation, and confirmed Dashboard follows the same tab-owned pattern.
- New Guardrail Added: analysis tabs should be created as children of `m_analysisTabs` and hidden until tab registration/visibility logic shows them.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupDashboard.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupDeep.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupSDPTranslation.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupSequenceDiagram.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp
- Agent Tool-Call Notes: kept the fix limited to tab ownership and tab container visibility; no data source, AI, or probe protocol changes were introduced.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when a new analysis view is added, make `m_analysisTabs` its parent and hide it before registration.
- Related Commit(s): pending

---
- Lesson ID: LL-20260520-003
- Date: 2026-05-20
- Task/Scope: Engine Controls default state
- Symptom: Dashboard Engine Controls started with Diagnostic Timeline and RTP Inventory enabled by default.
- Root Cause: those two checkboxes were initialized to `true` while the rest of the analysis toggles started disabled.
- Fix: changed both checkboxes to default to unchecked so the full Engine Controls block starts off.
- New Guardrail Added: new analysis toggles should default to unchecked unless there is an explicit startup requirement.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI_SetupDashboard.cpp
- Agent Tool-Call Notes: kept this to a default-state change only; no visibility or pipeline logic was modified.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if a tab must start enabled, document the explicit startup reason beside the checkbox initialization.
- Related Commit(s): pending


---
- Lesson ID: LL-20260522-001
- Date: 2026-05-22
- Task/Scope: probe startup synchronization with frontend playback
- Symptom: the frontend could start playback while the probe backend stayed disconnected, which left deep-diagnosis tabs empty and produced repeated localhost reconnect errors.
- Root Cause: probe startup was split across deferred page timers, a separate reconnect timer, and connection-only command dispatch, so playback could begin before the backend was actually ready.
- Fix: moved probe connect into the play entry path, let the connection callback arm subscribe/capture commands, and removed the page-level reconnect timer path so frontend and backend start from the same play flow.
- New Guardrail Added: when playback starts with probe linkage enabled, the page should request probe connection immediately and rely on the connected callback to send subscribe/capture commands.
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Runtime.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_UI.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Probe.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Connections.cpp; RTSP-Analyzer/src/infrastructure/network/ProbeClient.cpp
- Agent Tool-Call Notes: kept the change scoped to startup flow and did not rework packet parsing or tab rendering.
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if probe tabs go empty again, check the play entry path and the connected callback before adding any new reconnect loop.
- Related Commit(s): pending
