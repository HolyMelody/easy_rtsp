# File Structure

## Top Level
- `RTSP-Analyzer/`: frontend analyzer project.
- `RTSP-Analyzer - back/`: backend probe project.
- `docs_cowokr/`: collaboration and architecture docs.
- `build/`: aggregate build output (ignore for architecture reading).
- `scripts/`: helper scripts in root workspace.

## Frontend (`RTSP-Analyzer`)
- `src/main.cpp`: app bootstrap, logging setup, Qt meta-type registration, CLI args, UI startup.
- `src/ui/qt/`: main UI implementation, split by concern.
- `src/ui/qml/`: optional QML controller.
- `src/analysis/`: protocol parsing, metrics, scorer, report exporters.
- `src/infrastructure/`: logging/network/settings/resource monitoring.
- `src/application/controllers/`: player-facing controller.
- `src/common/`: shared session/types/constants.
- `src/utility/`: string/time utilities.
- `resources/`: qml and app icon resources.
- `third_party/qcustomplot/`: plotting dependency source.

## Backend (`RTSP-Analyzer - back`)
- `src/probe/main_probe.cpp`: probe process entry, command-line parsing, startup.
- `src/probe/ProbeControlCenter.*`: message router, session lifecycle, summary publishing.
- `src/probe/CaptureContext.*`: per-session capture context and metrics.
- `src/probe/TShark*`: tshark process orchestration and output parsing.
- `src/probe/engine/*`: RTP/RTCP/SDP/NALU parsing internals.
- `src/probe/HttpReportServer.*`: local HTTP report service.
- `src/common/Protocol.h`: wire protocol and frame/message definitions.
- `src/infrastructure/logging/*`: backend logging.
- `src/utility/*`: utility helpers.

## Build Files
- `RTSP-Analyzer/CMakeLists.txt`: frontend build graph and dependency link.
- `RTSP-Analyzer - back/CMakeLists.txt`: backend build graph and deployment hooks.
