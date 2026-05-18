# Task Navigation

## Load Order
1. `docs_cowokr/changelog/05-LESSONS_LEARNED.md`
2. `docs_cowokr/Architecture/15-TASK_NAVIGATION.md`
3. `docs_cowokr/Architecture/14-PROJECT_OVERVIEW.md`
4. `docs_cowokr/Architecture/13-PROJECT_MAP.md`

## Modify RTSP Signaling Parsing
- Frontend: `RTSP-Analyzer/src/analysis/RTSPHeaderParser.*`
- Backend: `RTSP-Analyzer - back/src/analysis/RTSPHeaderParser.*`

## Modify SDP Parsing/Translation
- Frontend: `RTSP-Analyzer/src/analysis/SDPParser.*`, `SDPTranslator.*`, `SDPTranslationHelper.*`
- Backend engine: `RTSP-Analyzer - back/src/probe/engine/SDPParser.*`

## Modify RTP/RTCP Quality Metrics
- Frontend: `RTSP-Analyzer/src/analysis/RTPParser.*`, `RTCPParser.*`, `JitterCalculator.*`, `QoSUpdater.*`
- Backend: `RTSP-Analyzer - back/src/probe/engine/RTPParser.*`, `RTCPParser.*`, `JitterCalculator.*`

## Modify NALU/GOP Analysis
- Frontend: `RTSP-Analyzer/src/analysis/NALUParser.*`, `GopUpdater.*`
- Backend: `RTSP-Analyzer - back/src/probe/engine/NALUParser.*`

## Modify Probe Command Handling
- Backend: `RTSP-Analyzer - back/src/probe/ProbeControlCenter.cpp`
- Protocol contract: `RTSP-Analyzer - back/src/common/Protocol.h`

## Modify Frontend Data Receive and Render
- Receive path: `RTSP-Analyzer/src/infrastructure/network/ProbeClient.*`
- UI bind path: `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_*`

## Modify Report Export
- Frontend exporters: `RTSP-Analyzer/src/analysis/ReportExporter*.{h,cpp}`
- UI trigger: `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Export.cpp`

## Modify Build/Dependency
- Frontend: `RTSP-Analyzer/CMakeLists.txt`
- Backend: `RTSP-Analyzer - back/CMakeLists.txt`

## Add a New Document
- Frontend feature / UI change: `docs_cowokr/frontend/`
- Backend refactor / service change: `docs_cowokr/backend/`
- Architecture / file roles / structure: `docs_cowokr/Architecture/`
- Plan / next actions / execution: `docs_cowokr/todo/`
- Summary / completed result: `docs_cowokr/summary/`
- Rules / gates / workflow: `docs_cowokr/governance/`
- Lessons / incidents / closure: `docs_cowokr/changelog/`
- New files should use the numeric prefix convention.
