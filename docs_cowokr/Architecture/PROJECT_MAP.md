# Project Map

## Primary Entrypoints
- Frontend executable entry: `RTSP-Analyzer/src/main.cpp`
- Frontend main window: `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.h`
- Frontend build config: `RTSP-Analyzer/CMakeLists.txt`
- Backend executable entry: `RTSP-Analyzer - back/src/probe/main_probe.cpp`
- Backend control center: `RTSP-Analyzer - back/src/probe/ProbeControlCenter.h`
- Backend build config: `RTSP-Analyzer - back/CMakeLists.txt`

## Frontend Layer Map
- `src/ui/qt`: widgets, page orchestration, chart/table views, render widgets
- `src/analysis`: protocol parsing, metrics, scoring, exporters
- `src/infrastructure/network`: probe client, tshark process integration, sockets
- `src/infrastructure/logging`: logger/file logger
- `src/infrastructure/resource`: CPU/memory/handle monitoring
- `src/application/controllers`: player/controller glue
- `src/common` and `src/utility`: shared structs and helpers

## Backend Layer Map
- `src/probe`: service orchestration, TCP/HTTP service, command dispatch, capture context
- `src/probe/engine`: packet-level analyzers and parsers
- `src/common`: protocol/message definitions
- `src/infrastructure/logging`: shared logging
- `src/utility`: shared time/string utils

## Data/Control Direction
1. Frontend sends control messages (`START_CAPTURE`, `STOP_CAPTURE`, etc.) to probe.
2. Probe captures/parses traffic and emits periodic summary + packet index.
3. Frontend updates dashboard/expert views and can request packet detail by frame id.

## Critical Cross-Cutting Files
- Frontend protocol model: `RTSP-Analyzer/src/analysis/RTSPDataModels.h`
- Frontend probe client: `RTSP-Analyzer/src/infrastructure/network/ProbeClient.cpp`
- Backend wire protocol: `RTSP-Analyzer - back/src/common/Protocol.h`
- Backend capture router: `RTSP-Analyzer - back/src/probe/ProbeControlCenter.cpp`
