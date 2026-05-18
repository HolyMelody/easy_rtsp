# Documentation Governance

## SSOT
- Active docs live under `docs_cowokr/`.

## Mandatory Update Rule
When these files change, docs must be updated in the same PR/commit scope:
- `RTSP-Analyzer/src/**`
- `RTSP-Analyzer - back/src/**`
- `RTSP-Analyzer/CMakeLists.txt`
- `RTSP-Analyzer - back/CMakeLists.txt`
- `RTSP-Analyzer - back/src/common/Protocol.h`

## Intake Rule
- New requests should follow `docs_cowokr/governance/templates/01-TASK_INPUT_TEMPLATE.md`.
- Missing scope or acceptance criteria means the intake is incomplete.

## Placement Rule
- UI and frontend feature notes: `docs_cowokr/frontend/`
- Backend refactor and service notes: `docs_cowokr/backend/`
- Structure and architecture truth: `docs_cowokr/Architecture/`
- Plans and execution steps: `docs_cowokr/todo/`
- Final summaries: `docs_cowokr/summary/`
- Rules and enforcement: `docs_cowokr/governance/`
- Lessons and incidents: `docs_cowokr/changelog/`
- Raw maintenance reports: `artifacts/archive/docs_cowokr/changelog/`

## Navigation Rule
- Lessons are first.
- Task navigation is second.
- Project overview and project map are confirmatory.
- Source files come after the navigation layer.

## Update Rule
- If the task changes architecture, workflow, or structure, update `docs_cowokr/Architecture/file_manifest.json`.
- Update at least one impacted architecture doc in the same scope.

## Compression Rule
- Keep active docs short.
- Split long governance or plan docs into `*_CURRENT.md` and `*_HISTORY.md`.
- Use event snapshots instead of repeated narrative summaries.

## Execution Rule
- Independent maintenance checks should run in parallel when safe.
- Summaries are snapshots, not repeated full recaps.
- Preserve traceability facts, path anchors, and decisions.
