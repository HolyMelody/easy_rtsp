# Task Navigation

## Modify RTSP signaling parsing
- Frontend: `RTSP-Analyzer/src/analysis/RTSPHeaderParser.*`
- Backend (if needed): `RTSP-Analyzer - back/src/analysis/RTSPHeaderParser.*`

## Modify SDP parsing/translation
- Frontend: `RTSP-Analyzer/src/analysis/SDPParser.*`, `SDPTranslator.*`, `SDPTranslationHelper.*`
- Backend engine: `RTSP-Analyzer - back/src/probe/engine/SDPParser.*`

## Modify RTP/RTCP quality metrics
- Frontend: `RTSP-Analyzer/src/analysis/RTPParser.*`, `RTCPParser.*`, `JitterCalculator.*`, `QoSUpdater.*`
- Backend: `RTSP-Analyzer - back/src/probe/engine/RTPParser.*`, `RTCPParser.*`, `JitterCalculator.*`

## Modify NALU/GOP analysis
- Frontend: `RTSP-Analyzer/src/analysis/NALUParser.*`, `GopUpdater.*`
- Backend: `RTSP-Analyzer - back/src/probe/engine/NALUParser.*`

## Modify probe command handling
- Backend: `RTSP-Analyzer - back/src/probe/ProbeControlCenter.cpp`
- Protocol contract: `RTSP-Analyzer - back/src/common/Protocol.h`

## Modify frontend data receive and render
- Receive path: `RTSP-Analyzer/src/infrastructure/network/ProbeClient.*`
- UI bind path: `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_*`

## Modify report export
- Frontend exporters: `RTSP-Analyzer/src/analysis/ReportExporter*.{h,cpp}`
- UI trigger: `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Export.cpp`

## Modify build/dependency
- Frontend: `RTSP-Analyzer/CMakeLists.txt`
- Backend: `RTSP-Analyzer - back/CMakeLists.txt`
