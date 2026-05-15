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
