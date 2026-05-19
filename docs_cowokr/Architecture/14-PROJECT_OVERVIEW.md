# Project Overview

## Repository Layout
This repository is a suite with two main projects:
- `RTSP-Analyzer`: desktop front-end analyzer.
- `RTSP-Analyzer - back`: backend probe service.

## Boundary
- Frontend acts as client and consumes probe data.
- Backend captures traffic, parses and aggregates, then pushes summary/index/detail to frontend.
- Backend also emits a local HTML status report over HTTP.
- UI tab state should be instance-owned and routed through page/presenter objects, not shared as globals.

## Technology Stack
- Language: C++20
- UI: Qt6 Widgets
- Media/parse support: FFmpeg libs
- Capture integration: TShark/Wireshark ecosystem
- Build: CMake + MSVC

## Use
- Read this file only after lessons and task navigation.
- Use it to confirm boundary, not to derive task routing.
