# Task Input Template

## Background
- Business/bug context:
- Current behavior:
- Expected behavior:

## Agent Authorization
- Default mode: `代理`
- Only high-risk tasks must explicitly request `全权代理`
- High-risk tasks are limited to:
  - 改治理规则
  - 改 `hooks`
  - 改仓库结构
  - 删除目录
  - 历史重写
- For normal tasks, rely on `git` as the rollback fallback.
- If the task touches high-risk scope, stop unless `全权代理` is explicitly granted.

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
- UI screenshots only if the user is asked to capture them, saved under `artifacts/ui/current/` or `artifacts/ui/baseline/`
- Logs
- Metrics/traces (if performance/network/probe changed)

## Execution Notes
- Run:
- `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/sync_architecture.ps1`
- `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_docs_sync.ps1`

## How To Ask The Agent
- You do not need to describe every file in detail.
- State the goal, what disappeared or changed, and what should be rebuilt.
- Example: "The old back-end execution-plan doc is gone. Rebuild the project framework, follow governance rules, and place the result in the correct docs folder."
- The agent should infer the destination folder from `docs_cowokr/governance/02-DOC_POLICY.md` and `docs_cowokr/Architecture/15-TASK_NAVIGATION.md`.
- If the request changes architecture, workflow, or directory structure, the agent must also update `docs_cowokr/Architecture/file_manifest.json` and the relevant architecture/governance docs.
