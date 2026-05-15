# Project Overview

## Repository Layout
This repository is a suite with two main projects:
- `RTSP-Analyzer`: desktop front-end analyzer (Qt Widgets + analysis engine).
- `RTSP-Analyzer - back`: backend probe service (headless TCP/HTTP service for packet capture and push).

## Frontend Architecture (RTSP-Analyzer)
- App entry: `src/main.cpp`.
- Main UI shell: `src/ui/qt/RTSPAnalysisPage.*` split by feature files (`_UI_`, `_Probe_`, `_Data_`, `_Events_`, etc.).
- Parsing/analysis core: `src/analysis/*` (RTSP/SDP/RTP/RTCP/NALU parsing, scoring, report export).
- Infra layer: `src/infrastructure/*` (network, logging, resource monitor, settings).
- Shared util: `src/utility/*`, `src/common/*`.

Build shape:
- `rtsp_analyzer_core` static library contains most sources.
- `RTSPAnalyzer` executable links Qt + FFmpeg + core library.

## Backend Architecture (RTSP-Analyzer - back)
- App entry: `src/probe/main_probe.cpp`.
- Core orchestrator: `src/probe/ProbeControlCenter.*`.
- Capture runtime: `src/probe/CaptureContext.*` + `TShark*` modules.
- Parsing engine: `src/probe/engine/*`.
- Transport/API: TCP server (`ProbeControlCenter`/`ProbeTcpServer`) + HTTP report server (`HttpReportServer`).
- Shared logging/util/common in `src/infrastructure`, `src/utility`, `src/common`.

## Runtime Boundary
- Frontend acts as Hub/client and consumes probe data.
- Backend probe captures traffic via TShark, parses/aggregates, then pushes summary/index/detail to frontend via TCP protocol.
- Backend also emits local HTML status report over HTTP.

## Technology Stack
- Language: C++20
- UI: Qt6 Widgets (frontend), optional QML resources
- Media/parse support: FFmpeg libs
- Capture integration: TShark/Wireshark ecosystem
- Build: CMake + MSVC (Windows-focused)
