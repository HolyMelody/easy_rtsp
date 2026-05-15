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
- Run `scripts/check_docs_sync.ps1` before commit.
- Run `scripts/check_large_files.ps1` before commit.
- Optional CI hook should run the same script.
