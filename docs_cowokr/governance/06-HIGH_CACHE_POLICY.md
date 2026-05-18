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
