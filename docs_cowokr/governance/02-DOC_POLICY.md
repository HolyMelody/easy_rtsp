# Documentation Governance

## SSOT
- Single Source of Truth for active docs: `docs_cowokr/`.

## Mandatory Update Rule
When these files change, docs must be updated in the same PR/commit scope:
- `RTSP-Analyzer/src/**`
- `RTSP-Analyzer - back/src/**`
- `RTSP-Analyzer/CMakeLists.txt`
- `RTSP-Analyzer - back/CMakeLists.txt`
- `RTSP-Analyzer - back/src/common/Protocol.h`

Task intake requirement:
- New requests should follow `docs_cowokr/governance/templates/TASK_INPUT_TEMPLATE.md`.
- Missing scope/acceptance criteria should be treated as incomplete intake and clarified before implementation.

Doc placement rule:
- Frontend feature, interaction, and UI notes go to `docs_cowokr/frontend/`.
- Backend refactor, service, and processing-chain notes go to `docs_cowokr/backend/`.
- Cross-project structure, file roles, and architecture truth go to `docs_cowokr/Architecture/`.
- Work-in-progress plans and execution steps go to `docs_cowokr/todo/`.
- Completed results and final summaries go to `docs_cowokr/summary/`.
- Governance, rules, and enforcement go to `docs_cowokr/governance/`.
- Lessons, incidents, and feedback closure go to `docs_cowokr/changelog/`.
- Every new file under `docs_cowokr/` should keep the numeric prefix convention.

Agent request method:
- The user does not need to list every file when asking for a rebuild or rewrite.
- It is enough to state the outcome, the missing or changed artifact, and the placement rule.
- The agent should infer the target folder from the doc placement rule and task navigation.
- If the task affects architecture, workflow, or structure, the agent must update the manifest and the impacted governance/architecture docs in the same scope.

Practical interpretation:
- Implementation-only, no external behavior change: Git commit traceability is primary; docs update optional (or changelog only).
- Architecture/workflow/module-boundary/protocol/usage change: docs update is mandatory.

## Minimum Required Updates
- `docs_cowokr/Architecture/file_manifest.json`
- At least one impacted architecture doc in `docs_cowokr/Architecture/*.md`

Traceability recommendation:
- Reference doc path(s) in commit message.
- Optionally record key commit id(s) in docs.

## Enforcement
- On every agent run before commit/push, must run:
- `scripts/check_large_files.ps1`
- `scripts/sync_architecture.ps1`
- `scripts/check_docs_sync.ps1`
- `scripts/doc_gardening.ps1`
- `scripts/repo_size_check.ps1`
- `scripts/doc_compaction_check.ps1`
- `cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug`
- Optional CI hook should run equivalent checks when available.

Execution efficiency rule:
- Run independent scripts in parallel when safe.
- Only serialize steps that have a real dependency.
- Do not run checks one by one if multiple read-only checks can execute together.
- Use the smallest valid compile scope, but do not split a required compile into avoidable micro-steps.

Cache / context rule:
- "Cache" means repeated agent runs should reuse stable paths, stable headings, and stable doc structure.
- "Context" means the amount of active facts the agent must carry while solving a task.
- High cache hit and low context cost usually come from one theme per commit, stable doc paths, short task requests, and compact execution views.
- Avoid changing doc locations or headings unless the structure really changed.

Scope routing rule:
- Each parallel thread must declare a task scope (`UI`, `BACKEND`, `DOCS`, `GOVERNANCE`).
- Context loading must follow scope allowlists; cross-scope bulk scanning is blocked by default.
- Cross-scope reads require explicit justification in the task record.

Static base rule:
- Keep shared low-change docs as a global static base (for example `AGENTS.md`, doc policy, task navigation, manifest schema notes).
- Reuse the same static base across threads and refresh it only on versioned updates.

Chunk trimming rule:
- Prefer function-chunk and direct-dependency loading over full-file/full-folder loading.
- Exclude verbose compile logs, historical commit dumps, and unrelated macro/layout blocks from prompt context.

Sliding compaction rule:
- For long threads, replace older interaction history with a short state snapshot.
- Snapshot must keep: goal, done, blockers, next action, evidence paths.

Commit and push hard rules:
- One commit = one business theme (no multi-theme mixed commits).
- If any required check fails, commit/push is forbidden.
- For non-trivial incidents/fixes, a lessons entry is mandatory in `docs_cowokr/changelog/LESSONS_LEARNED.md`.
- Lessons entries must include tool-call notes, environment judgment, and production risk decision.

Commenting rules:
- Comments are for intent/constraints/tradeoffs, not for line-by-line narration.
- Default comment language is English in source code.
- Keep comments short and stable; avoid verbose comments likely to drift from code.

Document size and context control rules (mandatory):
- Any governance/todo report file exceeding ~800 lines must be split into:
  - `*_CURRENT.md` (execution view, concise)
  - `*_HISTORY.md` (archived narrative)
- Every long document must keep a top `TL;DR` section and a `Current Status` section.
- Agent handoff must reference concise execution view first, not full history first.
- Historical sections older than current execution cycle should be moved to archive/history files.
- Keep file names and section headers stable to improve cache hit and retrieval accuracy.
- `scripts/doc_compaction_check.ps1` ignores already-split `*_CURRENT.md` and `*_HISTORY.md` files and only flags active unsplit long docs.

Non-compressible content rule:
- Do not compress away governance, acceptance, and traceability facts.
- Preserve exact tool-call notes, environment judgments, risk decisions, and reuse instructions in compact form.
- Preserve acceptance criteria, irreversible decisions, and migration conclusions without turning them into vague summaries.
- Preserve file/path references that are still used as handoff anchors, especially `docs_cowokr/Architecture/file_manifest.json`, `LESSONS_LEARNED.md`, `ACCEPTANCE_GATE.md`, and active `*_CURRENT.md` files.
- If a long doc is split, the compressed view must still keep the currently valid action items, blockers, and ownership boundaries.

Agent capability protection rule:
- Low-capability or untrusted agents may only operate in read-only, bounded-edit, or checklist-driven modes.
- High-risk actions are forbidden for lower-tier agents unless a higher-tier agent explicitly reviews the plan first.
- High-risk actions include: history rewrite, force-push, bulk delete, repo-wide rename, build-system regeneration, and any change that can invalidate harness gates.
- Lower-tier agents must not edit governance, acceptance, compaction, or hook policy files unless the task is explicitly about those files.
- Lower-tier agents must stop and escalate when the task touches cross-cutting workflow, repository structure, or enforcement rules.
- Every run should declare the execution mode: `READ_ONLY`, `BOUNDED_EDIT`, `MIGRATION`, or `RISKY_CHANGE`.
