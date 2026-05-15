# High Cache Policy

## Objective
Maximize cache hit and context reuse for AI/harness workflows.

## Rule 1: Stable Input Contract
All implementation tasks should start from the same template:
- `docs_cowokr/governance/templates/TASK_INPUT_TEMPLATE.md`

Required fixed sections:
- Background
- Scope In/Out
- Affected Paths
- Acceptance Criteria
- Evidence Required

## Rule 2: Stable Artifact Paths and Names
Store artifacts under fixed folders:
- `artifacts/ui/baseline/`
- `artifacts/ui/current/`
- `artifacts/logs/`
- `artifacts/metrics/`
- `artifacts/traces/`

Naming convention:
- `YYYYMMDD_<taskid>_<type>_<name>.<ext>`
Examples:
- `20260515_task42_ui_home_after.png`
- `20260515_task42_log_probe_start.txt`

## Rule 3: Incremental Docs Update Only
- Prefer patch/update existing docs instead of full rewrites.
- Update only impacted sections and keep structure stable.
- Always run `sync_architecture.ps1` after source changes.

## Rule 4: Deterministic Read Order
AI read order is fixed:
1. `docs_cowokr/Architecture/AI_USAGE_GUIDE.md`
2. `docs_cowokr/Architecture/PROJECT_OVERVIEW.md`
3. `docs_cowokr/Architecture/PROJECT_MAP.md`
4. `docs_cowokr/Architecture/TASK_NAVIGATION.md`
5. target source files

## Rule 5: Lifecycle Hygiene
- Weekly/milestone run `scripts/doc_gardening.ps1`.
- Resolve stale or duplicate docs.
