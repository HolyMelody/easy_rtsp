# AI Usage Guide

## Goal
This guide minimizes context cost when AI works in this repo.

## Read Order
1. Read `PROJECT_OVERVIEW.md` for architecture boundary.
2. Read `PROJECT_MAP.md` for entry points and critical files.
3. Read `TASK_NAVIGATION.md` for task-to-file routing.
4. Read `CALL_CHAINS.md` for runtime flow.
5. Open source files only after the above.

## Scope Strategy
- First-pass scope: `RTSP-Analyzer/src` and `RTSP-Analyzer - back/src`.
- Skip generated/vendor folders by default.
- Prefer narrow file reads over whole-directory reads.

## Directory Policy
- Use `DIRECTORY_WHITELIST.md` as default include list.
- Use `DIRECTORY_BLACKLIST.md` as default exclude list.

## Fast Triage Rules
- UI behavior issue: start from `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage*.cpp`.
- Probe/backend issue: start from `RTSP-Analyzer - back/src/probe/ProbeControlCenter.cpp`.
- Protocol parsing issue: check `analysis/*Parser*` and `probe/engine/*Parser*`.
- Build/run issue: check `BUILD_AND_DEBUG.md` and root `CMakeLists.txt`.

## Token Saving Practices
- Do not read `build/`, logs, ffmpeg docs, old backup directories unless required.
- Use `file_manifest.json` to select only `core=true` files.
- Summarize findings into short bullets before opening more files.
