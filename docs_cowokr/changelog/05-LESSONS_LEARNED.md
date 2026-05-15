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
