# Task Input Template

## Planner Bootstrap
- Read `docs_cowokr/changelog/05-LESSONS_LEARNED.md` first.
- Read `docs_cowokr/Architecture/15-TASK_NAVIGATION.md` second.
- Read `docs_cowokr/Architecture/14-PROJECT_OVERVIEW.md` and `docs_cowokr/Architecture/13-PROJECT_MAP.md` next.
- For build/debug tasks, also read `docs_cowokr/Architecture/03-BUILD_AND_DEBUG.md`.

## Background
- Business/bug context:
- Current behavior:
- Expected behavior:

## Agent Authorization
- Default mode: `agent`
- High-risk tasks require explicit `full agent` approval.
- High-risk tasks include governance edits, hook edits, repository restructuring, file deletion, and history rewrite.
- For normal tasks, rely on `git` as the rollback fallback.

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
- [ ] `file_manifest.json` synced when architecture or layout changes

## Evidence Required
- UI screenshots only if the user is asked to capture them, saved under `artifacts/ui/current/` or `artifacts/ui/baseline/`.
- Logs
- Metrics/traces if performance, network, or probe behavior changed.

## Execution Notes
- Run the mandatory repository checks for the current scope.
- Keep the final handoff concise and evidence-backed.

## How To Ask The Agent
- State the goal, what changed or disappeared, and what should be rebuilt.
- The agent should infer the destination folder from `docs_cowokr/governance/02-DOC_POLICY.md` and `docs_cowokr/Architecture/15-TASK_NAVIGATION.md`.
- If the request changes architecture, workflow, or directory structure, also update `docs_cowokr/Architecture/file_manifest.json` and the relevant architecture/governance docs.
