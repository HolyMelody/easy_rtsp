# Lessons Learned Ledger

Use one entry per incident/fix so future agent runs avoid repeat failures.

## Entry Template
- Lesson ID: LL-YYYYMMDD-XXX
- Date:
- Task/Scope:
- Symptom:
- Root Cause:
- Fix:
- New Guardrail Added:
- Verification Evidence (paths):
- Agent Tool-Call Notes:
- Environment Judgment: DEV_LOCAL | PROD_LIKE_REPO | PROD_ENV
- Production Risk Decision: Low | Medium | High
- Reuse Instruction for Next Agent:
- Related Commit(s):

---
- Lesson ID: LL-20260515-001
- Date: 2026-05-15
- Task/Scope: Monorepo migration + repository slimming + harness hardening
- Symptom: push failed due to oversize repository and remote rejection; repeated hook spawn/index.lock friction
- Root Cause: build artifacts/log binaries were versioned; nested gitlinks and local shell/hook compatibility issues
- Fix: subtree import to single repo; history rewrite to remove binary/log/build artifacts; large-file gate; hook wrapper hardening
- New Guardrail Added: check_large_files + repo_size_check + DoD acceptance gate + per-run mandatory scripts
- Verification Evidence (paths): docs_cowokr/changelog/repo_size_report_20260515_110201.md; docs_cowokr/governance/ACCEPTANCE_GATE.md
- Agent Tool-Call Notes: used history rewrite and force push with explicit backup branch and post-gc verification
- Environment Judgment: PROD_LIKE_REPO
- Production Risk Decision: High
- Reuse Instruction for Next Agent: never version build outputs; run all mandatory scripts before commit/push; check recent lessons first
- Related Commit(s): f64eb5d,77cbdbb,fd613a9,40f4bba

---

- Lesson ID: LL-20260515-002
- Date: 2026-05-15
- Task/Scope: AI Context evidence schema, AI result source blocks, export field/unit alignment
- Symptom: mandatory Debug build failed before business commits because `avcodec.lib` was missing, then failed again when post-build copied absent FFmpeg DLLs
- Root Cause: `third_party/ffmpeg/lib` contained `.def` import definitions but no generated MSVC `.lib` files; `third_party/ffmpeg/bin` runtime DLLs are intentionally untracked/absent
- Fix: CMake now generates MSVC import libs from `.def` files under the build tree and only adds FFmpeg DLL copy steps when the DLL exists
- New Guardrail Added: build graph tolerates missing untracked FFmpeg import libs while still warning about missing runtime DLLs
- Verification Evidence (paths): docs_cowokr/todo/16-Phased-Execution-Report-AI-AV-Analysis.md; build/Debug/RTSPAnalyzer.exe
- Agent Tool-Call Notes: used local `lib.exe` once to confirm `.def` files were valid, then moved the import-lib generation into CMake; used `git reset --soft HEAD~1` once to split an over-broad local commit without losing changes
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if FFmpeg link fails on Windows, inspect `third_party/ffmpeg/lib/*.def` and CMake import-lib generation before adding binary `.lib` files to git; keep runtime DLLs outside commits unless policy changes
- Related Commit(s): 30e82b0,9d21ac5,aa5ce78,202c39b
- Lesson ID: LL-20260515-003
- Date: 2026-05-15
- Task/Scope: docs_cowokr compaction, legacy docs removal, governance hardening, repo permission recovery
- Symptom: docs root was duplicated across multiple trees; `.git` became unwritable in the Codex session; old docs needed cleanup without losing traceability
- Root Cause: repo history had accumulated legacy docs trees and ACL drift on `.git`; workflow rules were incomplete for compaction and low-tier agent safety
- Fix: normalized docs to a single `docs_cowokr` root with numeric prefixes, removed legacy docs trees, added compaction and anti-destruction rules, restored `.git` write access from the host side
- New Guardrail Added: every agent run must execute the maintenance scripts; long docs must split into CURRENT/HISTORY; low-tier agents default to `代理`, high-risk tasks require explicit `全权代理`
- Verification Evidence (paths): docs_cowokr/governance/05-HARNESS_ENGINEERING_PLAYBOOK_ZH.md; docs_cowokr/governance/templates/01-TASK_INPUT_TEMPLATE.md; docs_cowokr/changelog/doc_compaction_report_20260515_141547.md
- Agent Tool-Call Notes: used ACL repair on `.git`, then re-ran repo checks and compaction; deleted legacy docs trees instead of keeping backups to reduce drift
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: before any new task, read the compact governance docs first; for workflow/rules changes, require explicit high-risk authorization; for ordinary fixes, rely on git rollback and keep docs current
- Related Commit(s): pending

---

- Lesson ID: LL-20260515-004
- Date: 2026-05-15
- Task/Scope: document placement rules for future frontend/backend/architecture work
- Symptom: new docs could drift into the wrong folder and fragment the single docs root
- Root Cause: the repo needed a simple placement map that agents can apply without extra interpretation
- Fix: added a direct placement rule to governance, task navigation, and the architecture guide
- New Guardrail Added: frontend docs go to `docs_cowokr/frontend/`; backend docs go to `docs_cowokr/backend/`; structural truth goes to `docs_cowokr/Architecture/`; plans go to `todo/`; results go to `summary/`; rules go to `governance/`; lessons go to `changelog/`
- Verification Evidence (paths): docs_cowokr/governance/02-DOC_POLICY.md; docs_cowokr/Architecture/11-guide.md; docs_cowokr/Architecture/15-TASK_NAVIGATION.md
- Agent Tool-Call Notes: kept the placement rule short and numeric-prefix friendly so future agents can apply it quickly
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when adding a new doc, choose the folder by content type first, then assign the next numeric prefix inside that folder
- Related Commit(s): pending

---

- Lesson ID: LL-20260515-005
- Date: 2026-05-15
- Task/Scope: agent request formulation method and missing-doc rebuild guidance
- Symptom: user wanted to ask for a rewrite without enumerating every target file
- Root Cause: the task intake docs did not state the minimal request pattern clearly enough
- Fix: added a rule that the user can describe outcome + missing artifact + placement rule, and the agent will infer the destination from governance/navigation docs
- New Guardrail Added: if a doc is missing, request a rebuild by outcome instead of by full file list; the agent must infer the correct docs folder and update manifest/governance when structure changes
- Verification Evidence (paths): docs_cowokr/governance/templates/01-TASK_INPUT_TEMPLATE.md; docs_cowokr/governance/02-DOC_POLICY.md; docs_cowokr/governance/05-HARNESS_ENGINEERING_PLAYBOOK_ZH.md
- Agent Tool-Call Notes: kept the wording short so future agents can apply it without expanding context
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when the user says a doc is missing or a framework should be rebuilt, ask only for goal/scope if needed; otherwise infer placement from the governance docs and proceed
- Related Commit(s): pending

---

- Lesson ID: LL-20260515-006
- Date: 2026-05-15
- Task/Scope: backend probe interface resolver extraction and execution plan recovery
- Symptom: `TSharkProcess` still owned interface discovery, and the backend execution plan file had been lost during the framework reset
- Root Cause: interface lookup logic was embedded in the process class instead of a dedicated helper; the canonical `docs_cowokr/todo` copy had not been recreated yet
- Fix: extracted `TSharkInterfaceResolver`, wired `TSharkProcess` through it, and recreated `docs_cowokr/todo/07-Back-End-Refactor-Execution-Plan.md`
- New Guardrail Added: move only one probe responsibility per step and update the execution plan immediately after the code move
- Verification Evidence (paths): RTSP-Analyzer - back/src/probe/TSharkInterfaceResolver.cpp; docs_cowokr/todo/07-Back-End-Refactor-Execution-Plan.md; docs_cowokr/Architecture/file_manifest.json
- Agent Tool-Call Notes: ran required maintenance scripts, regenerated the architecture manifest, then reran docs sync after the manifest update
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: keep process orchestration, interface discovery, and packet parsing on separate tickets; do not batch them into one refactor step
- Related Commit(s): pending

---

- Lesson ID: LL-20260515-007
- Date: 2026-05-15
- Task/Scope: signaling / SDP / live SPS diagnostic contract implementation
- Symptom: Sequence diagram, signaling table, SDP translation, and live SPS fingerprint were mostly presentational and not directly consumable by AI
- Root Cause: keepalive traffic, raw SDP text, and SPS hashes were not normalized into bounded semantic facts; AI Context had not been fed the distilled state objects
- Fix: folded keepalive traffic in sequence views, normalized signaling labels, added bounded SDP semantic summaries, computed live SPS fingerprint status against SDP references, and exposed `signaling_summary` / `sdp_summary` / `sps_summary` in AI Context
- New Guardrail Added: treat keepalive as background noise unless abnormal; keep AI Context bounded; surface fingerprint change/match state instead of raw hashes only
- Verification Evidence (paths): RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp; RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp; RTSP-Analyzer/src/analysis/SDPTranslationHelper.cpp; RTSP-Analyzer/src/analysis/NALUParser.cpp
- Agent Tool-Call Notes: updated UI copy, AI snapshot fields, and parser semantics together so downstream consumers can share the same contract
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: when a diagnostic signal only shows a raw label, ask whether it should become a state, a summary, or a bounded evidence block before adding more UI
- Related Commit(s): pending

---

- Lesson ID: LL-20260515-008
- Date: 2026-05-15
- Task/Scope: efficient execution of scripts and compile gates
- Symptom: some agents ran checks one by one, which wasted time and slowed the feedback loop
- Root Cause: the governance docs did not explicitly require parallel execution for independent maintenance scripts
- Fix: added an execution-efficiency rule that independent checks should run in parallel, and only dependency-bound steps may be serialized
- New Guardrail Added: avoid one-by-one script execution; batch safe read-only checks; keep compile gates minimal but not fragmented into avoidable micro-steps
- Verification Evidence (paths): docs_cowokr/governance/02-DOC_POLICY.md; docs_cowokr/governance/05-HARNESS_ENGINEERING_PLAYBOOK_ZH.md
- Agent Tool-Call Notes: updated the general policy and the Chinese playbook together so future agents can apply the same execution style everywhere
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: if multiple checks are independent, run them together; serialize only when a real dependency exists
- Related Commit(s): pending

---

- Lesson ID: LL-20260515-009
- Date: 2026-05-15
- Task/Scope: cache / context methodology definition for future agent runs
- Symptom: the team needed a shared explanation for why some days cost less than others
- Root Cause: the docs did not explicitly define cache hit and context cost in project terms
- Fix: defined cache as stable-path / stable-heading reuse, and context as the amount of active facts the agent must carry
- New Guardrail Added: keep paths and headings stable, keep one theme per commit, ask short structured requests, and split long docs into CURRENT/HISTORY to preserve cache hit
- Verification Evidence (paths): docs_cowokr/governance/02-DOC_POLICY.md; docs_cowokr/governance/05-HARNESS_ENGINEERING_PLAYBOOK_ZH.md
- Agent Tool-Call Notes: wrote the definition in both the general policy and the Chinese playbook so the meaning is unambiguous across agents
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: when cost seems high, first check whether the task changed paths, headings, theme count, or doc length before assuming model issues
- Related Commit(s): pending

---

- Lesson ID: LL-20260515-010
- Date: 2026-05-15
- Task/Scope: add low-cost theory set and multi-thread routing strategy to reusable/governance docs
- Symptom: cost-control concepts existed but were scattered, and multi-thread routing was not codified as an executable policy
- Root Cause: playbooks lacked a consolidated low-cost theory section and project-specific parallel routing guidance
- Fix: added a 12-point low-cost theory set to the reusable English playbook and added project-fit routing/budget/hotset/static-base rules to the Chinese playbook
- New Guardrail Added: enforce single-theme runs, hotset-first loading, context budget, and thread-tag routing across UI/backend/docs/governance domains
- Verification Evidence (paths): docs_cowokr/governance/04-HARNESS_ENGINEERING_PLAYBOOK.md; docs_cowokr/governance/05-HARNESS_ENGINEERING_PLAYBOOK_ZH.md
- Agent Tool-Call Notes: aligned generic and project-level policies so future agents can apply the same cost-control method with different granularity
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Low
- Reuse Instruction for Next Agent: start every task by picking one domain tag and loading only that domain hotset plus shared static base
- Related Commit(s): pending
