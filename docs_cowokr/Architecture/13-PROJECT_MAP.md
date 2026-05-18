# Project Map

## Primary Entrypoints
- Frontend executable entry: `RTSP-Analyzer/src/main.cpp`
- Frontend main window: `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h`
- Frontend build config: `RTSP-Analyzer/CMakeLists.txt`
- Backend executable entry: `RTSP-Analyzer - back/src/probe/main_probe.cpp`
- Backend control center: `RTSP-Analyzer - back/src/probe/ProbeControlCenter.h`
- Backend build config: `RTSP-Analyzer - back/CMakeLists.txt`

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
1. Frontend sends control messages (`START_CAPTURE`, `STOP_CAPTURE`, etc.) to probe.
2. Probe captures/parses traffic and emits periodic summary + packet index.
3. Frontend updates dashboard/expert views and can request packet detail by frame id.

## Cache Rule
- Keep these paths and headings stable.
- Prefer this map only after lessons and task navigation.
