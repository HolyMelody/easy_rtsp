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

## Commenting Policy (Mandatory)
- Comments are required only for non-obvious decisions, constraints, or tradeoffs.
- Do not write comments that merely restate obvious code behavior.
- Code comments must use English by default to avoid encoding issues and improve cross-agent reuse.
- Prefer short intent comments (1-3 lines) before complex blocks.

## UI Evidence Flow
For UI-related edits under `RTSP-Analyzer/src/ui/**`:
- If screenshot evidence is useful for review, ask the user to capture it and save it under `artifacts/ui/current/` or `artifacts/ui/baseline/`.
- Add a short note in architecture docs if interaction flow changed.

## Canonical Docs
- `docs_cowokr/Architecture/AI_USAGE_GUIDE.md`
- `docs_cowokr/governance/DOC_POLICY.md`
- `docs_cowokr/governance/HIGH_CACHE_POLICY.md`
- `docs_cowokr/governance/templates/TASK_INPUT_TEMPLATE.md`
- `docs_cowokr/governance/ACCEPTANCE_GATE.md`
- `docs_cowokr/governance/OPS_FEEDBACK_CLOSED_LOOP.md`
- `docs_cowokr/changelog/LESSONS_LEARNED.md`
- `artifacts/README.md`

## Mandatory Per-Run Maintenance
For every agent execution cycle before final push/hand-off:
- Run `scripts/check_large_files.ps1`
- Run `scripts/sync_architecture.ps1`
- Run `scripts/check_docs_sync.ps1`
- Run `scripts/doc_gardening.ps1`
- Run `scripts/repo_size_check.ps1`
- Run `scripts/doc_compaction_check.ps1`
- Run Debug compile once for the modified scope
- Update impacted docs in `docs_cowokr` in the same change scope
- Append or update one lesson entry in `docs_cowokr/changelog/LESSONS_LEARNED.md` for non-trivial fixes/incidents
