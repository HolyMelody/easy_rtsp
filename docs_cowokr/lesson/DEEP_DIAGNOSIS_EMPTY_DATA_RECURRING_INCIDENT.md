# Deep Diagnosis Empty Data Recurring Incident专题

## Scope
- Topic: `Deep Diagnosis`, `RTP Inventory`, and `Forensic Timeline` repeatedly showing no data.
- Repository evidence:
  - `docs_cowokr/changelog/05-LESSONS_LEARNED.md` contains 45 matches for `Deep Diagnosis|deep diagnosis|empty`.
  - `git log --grep "deep diagnosis|Deep Diagnosis|empty-data|RTP Inventory|Forensic Timeline|probe deep-diagnosis|capture failure"` returns multiple dedicated fixes, including:
    - `30b529c Reduce Deep Diagnosis refresh churn`
    - `02b9fe6 Fix deep diagnosis probe capture flow`
    - `3f9efee Fix RTSP analysis layout, deep diagnosis, and shutdown`
    - `7da3322 Fix RTSP analyzer layout and deep diagnosis parsing`
    - `e082ccb feat(analysis): implement high-performance deep diagnosis data integration and V4.1 foundation`

## Why It Recurred
- The failure was not one bug. It kept reappearing because the end-to-end contract was never enforced in one place.
- Four regression families kept alternating:
  1. Probe startup timing regression.
     - Playback, probe connection, and capture arming were split across different callbacks.
     - A later UI or lifecycle edit could reconnect the probe but forget to arm capture correctly.
  2. Capture command race regression.
     - `START_CAPTURE` and `RESET_CAPTURE` were sent from more than one callback.
     - A late reset or duplicate start could leave the backend apparently healthy but still not producing packet summaries.
  3. Ingestion path regression.
     - Deep Diagnosis had historical periods where only one TShark/probe signal path fed the packet model.
     - Related tabs then all looked empty together because the shared data boundary never filled.
  4. Render/visibility regression.
     - Later refresh decoupling and tab ownership changes improved performance, but they also made it easier to mistake an ingestion failure for a widget refresh problem.

## Current Root Cause Summary
- The latest recurrence was caused by a fragmented probe capture startup contract.
- The page could arm backend capture from several different callbacks:
  - play entry
  - probe connected callback
  - session status callback
  - probe linkage toggle
- That made duplicate `START_CAPTURE` and delayed `RESET_CAPTURE` races possible.
- The UI also lacked a hard watchdog, so "probe connected" could look healthy while no `packetSummaryReceived` events ever arrived.

## Permanent Guardrails
- One owner:
  - Probe capture arming must go through one page helper only.
- One evidence rule:
  - `packetSummaryReceived` or equivalent packet ingestion is the acceptance boundary, not socket connection state.
- One reset policy:
  - `RESET_CAPTURE` is allowed only on session start, stream switch, manual re-arm, stop, or shutdown.
- One watchdog:
  - If capture is armed and no backend packet summaries arrive within the bounded startup window, surface a visible warning and record a diagnostic event.
- One triage order:
  1. Check whether any callback outside the shared helper can still send `START_CAPTURE` or `RESET_CAPTURE`.
  2. Check whether packet-ingestion evidence exists.
  3. Only then inspect `ExpertTableModel`, tab refresh, or widget rendering.

## Files That Now Enforce This
- `RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage.h`
- `RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage.cpp`
- `RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp`
- `RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_Session.cpp`
- `RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage_UI.cpp`
- `docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md`
- `docs_cowokr/governance/01-ACCEPTANCE_GATE.md`
- `docs_cowokr/changelog/05-LESSONS_LEARNED.md`

## Required Future Checklist
- Any change touching probe start/stop, packet ingestion, or Deep Diagnosis tab refresh must verify:
  - only one helper can arm probe capture
  - no duplicate `START_CAPTURE` path was introduced
  - no late `RESET_CAPTURE` can fire after capture is armed
  - packet-ingestion evidence appears in one real run
  - Deep Diagnosis, RTP Inventory, and Forensic Timeline all populate from the same session
