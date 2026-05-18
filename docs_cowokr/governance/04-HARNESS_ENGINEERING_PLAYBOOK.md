# Harness Engineering Playbook (Reusable Across Projects)

## Purpose
Bootstrap an AI-operable harness with low context cost.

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
