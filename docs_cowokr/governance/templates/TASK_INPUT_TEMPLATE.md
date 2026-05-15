# Task Input Template

## Background
- Business/bug context:
- Current behavior:
- Expected behavior:

## Scope
- In scope:
- Out of scope:

## Affected Paths
- Code paths:
- Doc paths:

## Acceptance Criteria
- [ ] Functional criteria met
- [ ] No build/runtime regression
- [ ] Docs updated incrementally
- [ ] `file_manifest.json` synced

## Evidence Required
- UI screenshots (if UI changed)
- Logs
- Metrics/traces (if performance/network/probe changed)

## Execution Notes
- Run:
- `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/sync_architecture.ps1`
- `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_docs_sync.ps1`
