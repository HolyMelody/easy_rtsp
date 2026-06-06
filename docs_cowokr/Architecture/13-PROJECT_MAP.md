# Project Map

## Primary Entrypoints
- Frontend executable entry: `RTSPAnalyzer/src/main.cpp`
- Frontend main window: `RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage.h`
- Frontend build config: `RTSPAnalyzer/CMakeLists.txt`
- Backend executable entry: `RTSPProbe/src/probe/main_probe.cpp`
- Backend control center: `RTSPProbe/src/probe/ProbeControlCenter.h`
- Backend build config: `RTSPProbe/CMakeLists.txt`

## Hot Navigation Files
- `docs_cowokr/changelog/05-LESSONS_LEARNED.md`
- `docs_cowokr/Architecture/15-TASK_NAVIGATION.md`
- `docs_cowokr/Architecture/14-PROJECT_OVERVIEW.md`
- `docs_cowokr/Architecture/04-CALL_CHAINS.md`

## Layer Map
- `src/ui/qt`: widgets, page orchestration, chart/table views, render widgets
- `src/analysis`: protocol parsing, metrics, scoring, exporters
- `src/infrastructure/network`: probe client, tshark process integration, sockets
- `src/probe`: service orchestration, TCP/HTTP service, command dispatch, capture context
- `src/probe/engine`: packet-level analyzers and parsers
- `src/common` and `src/utility`: shared structs and helpers

## Data/Control Direction
1. Frontend sends control messages (`START_CAPTURE`, `STOP_CAPTURE`, etc.) to Probe.
2. Probe captures/parses traffic and emits periodic summary plus packet index.
3. Frontend updates dashboard and expert views and can request packet detail by frame id.

## Cache Rule
- Keep these paths and headings stable.
- Prefer this map only after lessons and task navigation.
