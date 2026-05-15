# RTSP Analyzer Backend Refactor Execution Plan

**Date**: 2026-05-15  
**Scope**: `RTSP-Analyzer - back`  
**Goal**: Continue backend decomposition on top of the rebuilt framework with small, verifiable steps.

## 1. Current State

Completed extractions:
- `TSharkBatchDispatcher`
- `TSharkCommandBuilder`
- `TSharkProcessRunner`
- `TSharkJsonParser`
- `TSharkInterfaceResolver` (completed in this step)

Main remaining focus:
- Keep shrinking `TSharkProcess` toward orchestration-only responsibilities.
- Normalize backend data contracts and cross-layer ownership.

## 2. Execution Rules

- One refactor concern per commit.
- Keep compile green at each step.
- Keep `docs_cowokr` and `Architecture/file_manifest.json` synced with code changes.
- Record one lessons entry for non-trivial refactor steps.

## 3. Phase Plan

Phase A:
- Move interface discovery and adapter matching out of process orchestration.
- Status: done (`TSharkInterfaceResolver` introduced and wired).

Phase B:
- Reduce leftover branch density in `TSharkProcess`.
- Move additional flow helpers only if they have clear boundaries.

Phase C:
- Freeze data boundaries (`TSharkPacket`, runtime state, report payload fields).
- Remove implicit cross-module state coupling.

Phase D:
- Final verification pass and docs consolidation.

## 4. Priority Checklist

- [x] Extract `TSharkBatchDispatcher`
- [x] Extract `TSharkCommandBuilder`
- [x] Extract `TSharkProcessRunner`
- [x] Extract `TSharkJsonParser`
- [x] Extract and wire `TSharkInterfaceResolver`
- [ ] Continue `TSharkProcess` orchestration cleanup
- [ ] Contract cleanup and boundary tightening
- [x] Sync `docs_cowokr/Architecture/file_manifest.json`
- [x] Update `docs_cowokr/changelog/05-LESSONS_LEARNED.md`
- [x] Run Debug build gate

## 5. Risks and Controls

Risk:
- New helper class may keep hidden coupling through side effects.

Control:
- Keep helper API narrow and pure where possible.
- Maintain one-step compile verification.

Risk:
- Docs drift from real code state.

Control:
- Sync architecture manifest in the same change scope.

## 6. Next Small Step

Next action:
- Continue with one more extraction or simplification inside `TSharkProcess` only after this step is committed.

## 7. Progress Log

2026-05-15:
- Recreated this execution plan under `docs_cowokr/todo`.
- Completed `TSharkInterfaceResolver` extraction and integration.
- Passed required maintenance scripts and Debug build.
