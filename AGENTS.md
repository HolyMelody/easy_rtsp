# AGENTS Workflow Contract

This file defines mandatory workflow for human and AI agents in this repository.

## Mandatory Pre-Commit Pipeline
Any change touching code/build/protocol areas must run:
1. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_large_files.ps1`
2. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/sync_architecture.ps1`
3. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_docs_sync.ps1`

Mandatory compile gate (small-step compile):
4. `cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug`

Commit granularity gate:
5. One commit must map to one business theme (no mixed multi-theme commit).

## Guard Rails
- If `check_docs_sync.ps1` fails, do not commit/push.
- If `check_large_files.ps1` fails, do not commit/push.
- If Debug build fails, do not commit/push.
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
- `docs_cowokr/governance/ACCEPTANCE_GATE.md`
- `artifacts/README.md`

## Mandatory Per-Run Maintenance
For every agent execution cycle before final push/hand-off:
- Run `scripts/check_large_files.ps1`
- Run `scripts/sync_architecture.ps1`
- Run `scripts/check_docs_sync.ps1`
- Run `scripts/doc_gardening.ps1`
- Run `scripts/repo_size_check.ps1`
- Run Debug compile once for the modified scope
- Update impacted docs in `docs_cowokr` in the same change scope
