# Phase 2 Architecture Roadmap

Last updated: 2026-05-13

## Current Verdict

The refactor is not complete.

What is already true:
- `RTSPAnalysisPage` no longer owns every implementation detail in one monolith
- top-level UI construction has a single entry path
- compliance-matrix generation has started moving toward data-driven logic

What is still not true:
- domain logic, UI wiring, and runtime orchestration are not fully separated
- `RTSPAnalysisPage_Runtime.cpp` still mixes export, probe wiring, evidence rendering, and state mutation
- some labels/text and styling are still embedded directly inside setup functions
- handbook/report generation is still manual rather than generated from a single standards catalog

## Refactor Objectives

### 1. Separate UI from evidence logic

Target split:
- `UI Setup`
- `UI State Rendering`
- `Session Runtime Controller`
- `Standards Evidence Builder`
- `Export / Reporting`

Reason:
- a developer should be able to change visual layout without touching protocol logic
- a developer should be able to add a standard check without editing a widget file

### 2. Replace ad-hoc evidence checks with a standards catalog

Target:
- one catalog that declares:
  - clause id
  - checkpoint name
  - evidence extractor
  - scoring rule
  - remediation text

Reason:
- the Assessment table, exported report, and handbook traceability should all read from the same source of truth

### 3. Isolate probe and local-capture lifecycles

Target components:
- `ProbeSessionController`
- `LocalCaptureController`
- `DeepDiagnosisController`

Reason:
- current lifecycle rules are spread across UI runtime code and signal reconnection helpers
- deep diagnosis should keep working even if one data source changes

### 4. Preserve current UI quality while improving maintainability

Guardrails:
- do not regress the current light, clean visual direction
- keep the top bar readable under narrow widths
- keep Assessment readable even when evidence rows grow
- prefer reusable style tokens over inline one-off widget styles

## Recommended Next Code Moves

1. Move packet-detail rendering and probe-detail cache handling into a dedicated `PacketDetailPresenter`.
2. Move compliance-row assembly into a single reusable standards-catalog module.
3. Move Assessment export to reuse the same matrix rows shown in the UI.
4. Introduce a small `UiTheme` helper so setup files stop carrying raw style fragments everywhere.
5. Split `RTSPAnalysisPage_Runtime.cpp` again once the packet-detail and standards logic have moved out.

## Completion Criteria

The refactor can be called "functionally complete" only when:
- each page has one clear UI construction file
- runtime session control no longer depends on scattered widget-side logic
- standards evidence is generated from a single source of truth
- exported reports and UI tables are consistent by construction
- a new protocol checkpoint can be added without editing unrelated UI files

## Execution Update (2026-05-14)

This section records the latest three-phase execution, including build verification and commit traceability.

### Phase 1 - Packet detail presenter extraction

Completed changes:
- extracted packet-detail parse/cache/render/request-timeout flow into `PacketDetailPresenter`
- removed packet-detail internals from `RTSPAnalysisPage_Runtime.cpp` and `RTSPAnalysisPage_Connections.cpp`
- updated wiring so probe detail events and deep-diagnosis detail requests are delegated to presenter

Build verification:
- command: `cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer`
- result: success (core + executable built)

Commit:
- `4332966` - `refactor(ui): extract packet detail presenter from RTSPAnalysisPage`

### Phase 2 - Assessment/export single source of truth

Completed changes:
- introduced `AssessmentSnapshot` (`ScoresUpdater`) to represent one consistent assessment state
- separated `buildAssessmentSnapshot(...)` and `applyAssessmentSnapshot(...)`
- added `AssessmentReportBuilder` and switched Assessment export/copy flows to snapshot-driven generation
- ensured compliance rows for UI table and Assessment markdown both come from shared standards matrix generation

Build verification:
- command: `cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer`
- result: success (core + executable built)

Commit:
- `a2cf706` - `refactor(assessment): unify dashboard/export via shared snapshot and matrix rows`

### Phase 3 - UI style tokenization via UiTheme

Completed changes:
- introduced `UiTheme` helper (`UiTheme.h/.cpp`) for reusable style tokens
- replaced selected inline style fragments in deep-diagnosis setup, environment status labels, and refresh-countdown styles
- reduced style scattering while preserving current visual direction

Build verification:
- command: `cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer`
- result: success (core + executable built)

Commit:
- `92cc38c` - `refactor(ui): introduce UiTheme helper and replace inline style fragments`

### Current status after this execution

- roadmap items #1, #3, #4 are implemented in this round
- standards matrix usage is now shared by dashboard and assessment export path
- `RTSPAnalysisPage_Runtime.cpp` responsibilities are reduced but can still be split further as a next step

### Phase 4 - Probe lifecycle extraction from runtime unit

Completed changes:
- extracted probe-session wiring and summary/reconnect handlers from `RTSPAnalysisPage_Runtime.cpp`
- introduced dedicated runtime split unit `RTSPAnalysisPage_Probe.cpp`
- kept existing signal/slot behavior intact while reducing mixed responsibilities in runtime file

Build verification:
- command: `cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer`
- result: success (core + executable built)

Commit:
- `d19fce3` - `refactor(runtime): split probe lifecycle out of RTSPAnalysisPage_Runtime`
