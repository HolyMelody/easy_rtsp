# Harness Engineering Playbook (Reusable Across Projects)

## Purpose
Use this playbook to bootstrap an AI-operable engineering harness in any repository.

Chinese version:
- `docs_cowokr/governance/HARNESS_ENGINEERING_PLAYBOOK_ZH.md`

## Target Outcome
- AI and humans follow one workflow.
- Code changes cannot bypass architecture/doc synchronization.
- Knowledge remains current via automated checks and periodic gardening.

## Step 1: Establish Single Source of Truth
1. Create one docs root (example: `docs_cowokr/`).
2. Add subfolders:
- `Architecture/`
- `frontend/` and/or `backend/`
- `governance/`
- `adr/`
- `changelog/`
3. Put migration bridge files in legacy docs directories.

## Step 2: Add AI Operating Contract
1. Create root `AGENTS.md`.
2. Define mandatory pre-commit commands.
3. Define UI evidence policy (screenshots/logs/metrics/traces).
4. Link canonical docs and governance policy.
5. Define commenting policy:
- comments for intent/constraints/tradeoffs only
- source-code comments default to English
6. Default agent mode:
- use `代理` for ordinary tasks
- require explicit `全权代理` only for high-risk tasks
- high-risk tasks are limited to governance changes, hook changes, repo-structure changes, directory deletion, and history rewrite
- normal tasks rely on `git` rollback as the fallback, not on extra role ceremony
7. If a task touches high-risk scope, the agent must stop unless explicit `全权代理` is granted.

## Step 3: Add Sync/Check Scripts
1. `sync_architecture.ps1`: regenerate architecture manifest/index.
2. `check_docs_sync.ps1`: fail if code changed without docs sync.
3. Optional: `doc_gardening.ps1`: stale/duplicate docs report.

## Step 4: Enforce With Git Hooks
1. Create `.githooks/pre-commit`:
- run sync
- run check
2. Create `.githooks/pre-push`:
- run check
3. Install hooks with `git config core.hooksPath .githooks`.

## Step 5: Enforce With CI
1. Add CI workflow to run sync+check on PR/push.
2. Block merge when workflow fails.
3. Keep local hooks and CI checks identical.

## Step 6: Observability-First Agent Workflow
Minimum artifacts for non-trivial changes:
- Screenshot(s)
- Relevant logs
- Key metrics
- If available, traces/span snapshots
Store under a predictable path (example: `artifacts/`).

## Step 7: Mandatory Per-Run Maintenance
Run this on every agent execution cycle before final commit/push:
1. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_large_files.ps1`
2. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/sync_architecture.ps1`
3. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_docs_sync.ps1`
4. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/doc_gardening.ps1`
5. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/repo_size_check.ps1`
6. Update impacted docs under `docs_cowokr` in the same change scope.
7. Append incident/fix feedback into `docs_cowokr/changelog/LESSONS_LEARNED.md` following `OPS_FEEDBACK_CLOSED_LOOP.md`.
8. Apply document compaction rules when doc size/context drifts.

## Step 7.5: Anti-Destruction Rule For Lower-Tier Agents
1. Lower-tier agents must never edit governance, hook, or enforcement files unless that is the explicit task.
2. Lower-tier agents must not perform repo-wide renames, deletes, or history rewrites.
3. If a task touches workflow rules, the agent must switch to a higher tier or stop and ask for a review.
4. If the agent cannot prove the affected scope in one sentence, it is too broad for a lower-tier edit.
5. Default low-tier jobs are narrow doc updates, execution of prescribed scripts, and bounded implementation edits with no workflow impact.

## Step 8: Document Compaction And Context Hygiene
1. If a long planning/report doc exceeds ~800 lines, split it into:
- `*_CURRENT.md` (current execution view)
- `*_HISTORY.md` (archived long narrative)
2. Keep a strict top summary:
- `TL;DR`
- `Current Status`
- `Next Actions`
3. Handoff rule:
- Next agent must read concise execution view first.
4. Preserve stable headers/paths for cache-friendly retrieval.
5. Move stale paragraphs to history/archive instead of deleting traceability.

## Practical Rule Set (Code vs Docs)
1. If a change is implementation-only and does not alter external behavior:
- primary traceability via Git commit message
- docs update optional (or short changelog note)
2. If a change affects architecture, workflow, module boundaries, protocol, or usage:
- docs update is mandatory in the same commit scope
- update `docs_cowokr/Architecture/file_manifest.json`
- update impacted architecture docs under `docs_cowokr/Architecture/`
3. High-value traceability practice:
- include related doc path(s) in commit message
- optionally include key commit id(s) in docs
- this creates bidirectional traceability (code <-> docs)

## Acceptance Checklist
- [ ] Single docs root exists and is documented.
- [ ] `AGENTS.md` exists with mandatory workflow.
- [ ] Sync/check scripts exist and run successfully.
- [ ] Hooks installed and active.
- [ ] CI gate configured and required.
- [ ] Doc gardening report can be generated.
- [ ] Per-run maintenance checks are executed before each push.
- [ ] Task completion follows `docs_cowokr/governance/ACCEPTANCE_GATE.md`.
- [ ] Feedback closed loop is recorded (`LESSONS_LEARNED.md` + tool-call/environment/risk notes).
- [ ] Commenting policy is enforced (intent-first, English-by-default).
- [ ] Document compaction/hygiene rules are enforced for long docs.

## Minimal Command Set (Windows)
- `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/install_hooks.ps1`
- `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/sync_architecture.ps1`
- `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_docs_sync.ps1`
- `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/doc_gardening.ps1`

## Notes For New Repositories
- Adjust file-match rules in `check_docs_sync.ps1` first.
- Keep manifest schema stable across projects.
- Prefer deterministic script output for CI diffing.

## Low-Cost Theory Set (Token and Time)
Use this set when cost control is a first-class goal.

1. Single-theme task and single-theme commit:
- keep one task domain per run (for example UI-only or docs-only)
- avoid cross-domain mixed edits in one commit

2. Stable path and stable heading:
- keep doc locations and headings stable
- avoid unnecessary renames that reduce retrieval/cache hit

3. SSOT plus progressive disclosure:
- keep a short entry document that links to deeper docs
- do not inject full corpus into every run

4. CURRENT/HISTORY split:
- keep execution view short in `*_CURRENT.md`
- move narrative/background to `*_HISTORY.md`

5. Parallel-first maintenance execution:
- run independent checks in parallel
- serialize only true dependency steps

6. Minimal task input:
- provide only goal, delta, constraints, and acceptance
- avoid long historical prompt payloads

7. Mechanical invariants over prose:
- encode critical guardrails in scripts/lint/tests
- include actionable failure hints for self-correction

8. Lesson-driven anti-regression:
- record incidents and reuse instructions in `LESSONS_LEARNED.md`
- treat recurring mistakes as pattern debt and remove the pattern

9. Hotset loading:
- keep a small task-domain file hotset
- load hotset first, expand only when blocked

10. Artifact-first debugging:
- inspect screenshot/log/metrics/traces before broad code scans
- turn raw artifacts into bounded facts

11. Two-stage model pipeline:
- use small/cheap models for routing, retrieval, and compaction
- reserve expensive model calls for final reasoning and edits

12. Scope firewall plus compacted context:
- enforce task-scope directory allowlists (for example UI/docs/backend)
- block cross-scope bulk scans by default and require explicit override
- compact long thread history into a short state snapshot
