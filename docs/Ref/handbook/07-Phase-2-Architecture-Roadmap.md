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
