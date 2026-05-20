# Harness Engineering Playbook (Reusable Across Projects)

## Purpose
Bootstrap an AI-operable harness with low context cost.

## Planner Bootstrap
- Any custom decision or planning agent must read this playbook before issuing thread prompts.
- The planner must also read `docs_cowokr/governance/06-HIGH_CACHE_POLICY.md`, `docs_cowokr/governance/templates/01-TASK_INPUT_TEMPLATE.md`, `docs_cowokr/changelog/05-LESSONS_LEARNED.md`, `docs_cowokr/Architecture/15-TASK_NAVIGATION.md`, `docs_cowokr/Architecture/14-PROJECT_OVERVIEW.md`, and `docs_cowokr/Architecture/13-PROJECT_MAP.md` before it delegates work.
- The planner should not ask the user to memorize or repeat these files; the read order is part of the harness contract.

## Core Pattern
- One docs root.
- One short intake template.
- One deterministic navigation path.
- One compact lessons file.
- One event-snapshot style for progress updates.

## Build the Harness
1. Create a single docs root.
2. Keep `Architecture/`, `governance/`, `todo/`, `summary/`, and `changelog/`.
3. Make lessons and task navigation first-class entry points.
4. Keep active docs short and stable.
5. Route generated reports to `artifacts/archive/`.

## Agent Contract
1. Default to structured requests, not long prompts.
2. Use lessons first, then task navigation, then project overview/map.
3. Load only the direct dependency chain.
4. Do not re-summarize unchanged history.
5. Refresh a snapshot only when goal, blockers, or scope changes.

## Cost Control Contract
1. Keep concurrent implementation threads low; prefer 2 implementation threads plus 1 verification thread over wide parallelism.
2. Cap autonomous request loops per thread. If a thread cannot converge after 3 self-directed iterations, it must stop and report the blocker instead of continuing to burn tokens.
3. Route mechanical work to lower-cost models when available. Reserve the highest-cost model for architecture, root cause, and merge-risk decisions.
4. Keep a stable static prefix for harness runs, but limit it to the small fixed contract: repo rules, current phase, file boundaries, validation commands, and acceptance criteria.
5. Treat repeated build or link failures as a stop condition if the failure is outside the thread's declared boundary.
6. Prefer one larger, well-scoped turn over many short ReAct loops.
7. Concentrate validation in a dedicated reviewer thread instead of repeating full builds in every implementation thread.
8. Record the current goal, loaded files, blockers, next step, and evidence as a snapshot, not a running narrative.

## Checks
1. Run the repo checks before commit/push.
2. Keep docs and manifest in sync for architecture or workflow changes.
3. Record lessons for non-trivial incidents.

## Context Policy
- Prefer hot files over full corpus reads.
- Prefer stable headings over frequent renames.
- Prefer small files and direct dependencies over broad scans.
- Prefer one theme per task and one theme per commit.

## Acceptance
- Harness entry order is deterministic.
- Lessons remain compact.
- Navigation stays stable.
- Summaries are snapshots only.
- Cost control is explicit and enforceable.
