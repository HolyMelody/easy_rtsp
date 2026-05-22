# Acceptance Gate (Definition of Done)

## Purpose
Define clear completion boundaries for every agent execution.

## Hard Gate (All required)
A task is considered "Done" only if all items below are true:

1. Functional completion
- Requested scope is implemented and behaves as expected.

2. Build gate
- Debug build passes:
- `cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug`

3. Mandatory script gates
- `scripts/check_large_files.ps1` passes
- `scripts/sync_architecture.ps1` passes
- `scripts/check_docs_sync.ps1` passes
- `scripts/doc_gardening.ps1` runs and report is generated under `artifacts/archive/docs_cowokr/changelog/`
- `scripts/repo_size_check.ps1` runs and report is generated under `artifacts/archive/docs_cowokr/changelog/`
- `scripts/doc_compaction_check.ps1` runs and report is generated under `artifacts/archive/docs_cowokr/changelog/`

4. Documentation sync
- Impacted docs are updated in `docs_cowokr` in the same change scope.
- `docs_cowokr/Architecture/file_manifest.json` is updated when source/build boundaries changed.

5. Evidence completeness
- UI changes: if screenshot evidence is needed, request the user to capture it and save it under `artifacts/ui/current/` or `artifacts/ui/baseline/`.
- Network/perf/probe changes: logs/metrics/traces evidence under `artifacts/`.
- Deep Diagnosis / probe / RTP Inventory / Forensic Timeline changes: verify one real session where capture is armed and packet ingestion evidence appears after startup; "probe connected" alone is not sufficient evidence.

6. Commit/push discipline
- One commit = one business theme.
- Changes are committed and pushed to `origin/master`.

7. Feedback closure discipline
- A lessons entry is added/updated in `docs_cowokr/changelog/LESSONS_LEARNED.md`.
- Agent tool-call and environment/risk judgment are recorded per `OPS_FEEDBACK_CLOSED_LOOP.md`.
- The next run can start from lessons and task navigation without reading long history first.

8. Commenting discipline
- New/updated source comments follow intent-first policy (no obvious narration).
- Source-code comments are English-by-default.

9. Document compaction discipline
- Long docs follow context hygiene rules (`CURRENT + HISTORY` split when oversized).
- Handoff points to concise execution view, not only full historical narrative.
- Event snapshots replace repeated summary-style narration.

## Result Levels
- PASS: all hard-gate items satisfied.
- CONDITIONAL PASS: only non-blocking doc polish missing (no build/gate/function failures).
- FAIL: any hard-gate item fails.

## Task Closure Template (must fill in final handoff)
Use this exact structure in final output:

```text
Completion: PASS | CONDITIONAL PASS | FAIL
Scope: <what was completed>
Build: PASS/FAIL (+ command)
Gates:
- check_large_files: PASS/FAIL
- sync_architecture: PASS/FAIL
- check_docs_sync: PASS/FAIL
- doc_gardening: PASS/FAIL
- repo_size_check: PASS/FAIL
Docs Updated: <paths>
Evidence: <artifact paths>
Commit(s): <hash list>
Push: PASS/FAIL
Residual Risks: <if any>
Lessons Entry: <lesson id/path>
```

## Fail-Fast Rule
If Build gate or any mandatory script gate fails, task must not be marked Done.
