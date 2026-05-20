# High Cache Policy

## Objective
Maximize cache hit and context reuse for AI/harness workflows.

## Stable Input Contract
- Use `docs_cowokr/governance/templates/01-TASK_INPUT_TEMPLATE.md`.
- Keep task requests short and structured.
- Only describe goal, scope, affected paths, and acceptance criteria.

## Stable Read Order
1. `docs_cowokr/changelog/05-LESSONS_LEARNED.md`
2. `docs_cowokr/Architecture/15-TASK_NAVIGATION.md`
3. `docs_cowokr/Architecture/14-PROJECT_OVERVIEW.md`
4. `docs_cowokr/Architecture/13-PROJECT_MAP.md`
5. target source files

## Planner Read Order
- A custom planning agent must load the stable read order above before it delegates work.
- It must also read `docs_cowokr/governance/04-HARNESS_ENGINEERING_PLAYBOOK.md` and `docs_cowokr/governance/templates/01-TASK_INPUT_TEMPLATE.md` as part of the harness bootstrap.
- The planner should treat this as a machine-enforced contract, not a user memory task.

## Stable Artifact Paths
- Keep artifact locations predictable.
- Prefer fixed folders under `artifacts/`.

## Incremental Docs Rule
- Update only impacted sections.
- Keep file names and headings stable.
- Avoid broad rewrites unless the structure itself changes.

## Context Control
- Use function chunks and direct dependencies, not full-file sweeps.
- Do not inject historical narrative unless the task needs it.
- Replace old history with a short snapshot when scope changes.

## Cost Control
- Prefer fewer, larger turns over many small turns.
- Do not let one thread exceed 3 autonomous fix attempts without a blocker report.
- Use the lowest-cost model that can safely complete the current subtask.
- Escalate to the highest-cost model only for architecture decisions, deep root cause analysis, or merge-risk resolution.
- Keep the static prefix small and stable: repo rules, current phase, file boundaries, validation commands, and acceptance criteria.
- Run full validation once in a reviewer thread instead of repeating full validation in every implementation thread.
- If a failure is outside the thread boundary, stop and hand it back instead of expanding scope.

## Snapshot Format
- Goal
- Loaded
- Done
- Blockers
- Next
- Evidence

## Summary Rule
- Summaries are event snapshots.
- Do not repeatedly summarize unchanged state.
- Summarize again only on scope change, blocker change, or handoff.
- If the snapshot gets long, compress it instead of appending another summary.
