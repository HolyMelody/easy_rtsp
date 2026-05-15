# AGENTS Workflow Contract

This file defines mandatory workflow for human and AI agents in this repository.

## Mandatory Pre-Commit Pipeline
Any change touching code/build/protocol areas must run:
1. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_large_files.ps1`
2. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/sync_architecture.ps1`
3. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_docs_sync.ps1`

## Guard Rails
- If `check_docs_sync.ps1` fails, do not commit/push.
- If `check_large_files.ps1` fails, do not commit/push.
- `docs_cowokr` is the active documentation root (SSOT).
- `docs_cowokr/Architecture/file_manifest.json` must be kept in sync with source changes.

## Required Evidence For UI-impacting Changes
For UI-related edits under `RTSP-Analyzer/src/ui/**`:
- Attach at least one screenshot artifact under `artifacts/ui/` (manual or automated).
- Add a short note in architecture docs if interaction flow changed.

## Canonical Docs
- `docs_cowokr/Architecture/AI_USAGE_GUIDE.md`
- `docs_cowokr/governance/DOC_POLICY.md`
- `docs_cowokr/governance/HIGH_CACHE_POLICY.md`
- `docs_cowokr/governance/templates/TASK_INPUT_TEMPLATE.md`
- `artifacts/README.md`

## Weekly/Milestone Maintenance
- Run `doc_gardening.ps1` (when available) to detect stale/duplicate docs.
- Run `repo_size_check.ps1` to monitor pack size and capacity risk.
- Keep architecture docs concise and current.
