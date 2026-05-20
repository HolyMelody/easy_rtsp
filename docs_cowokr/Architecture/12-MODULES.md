# Modules

## Frontend Modules

### UI Shell (`RTSP-Analyzer/src/ui/qt`)
Responsibility:
- Owns main window, tabs, widgets, interactions, and rendering.
- Aggregates incoming analysis/probe data into UI presentation.
- Page-level state should stay instance-scoped; avoid shared globals between tabs.
- Assessment Compliance Matrix supports row and multi-row copy through row selection, `Ctrl+C`, and a row-aware context menu that preserves existing multi-selection.

Representative files:
- `RTSPAnalysisPage.*`: page lifecycle and orchestration.
- `RTSPAnalysisPage_UI_*.cpp`: UI build functions by tab/feature.
- `RTSPAnalysisPage_Events/Connections/Data/Runtime/Probe/Assessment/Export/Session.cpp`: separated responsibilities.
- `ExpertTableModel.*`, `SequenceDiagramWidget.*`, `ProtocolPieWidget.*`, `RtpStreamInventoryWidget.*`, `DiagnosticTimelineWidget.*`, `VideoRenderWidget.*`.
- `PacketDetailPresenter.*`: packet detail cache and detail rendering lifecycle.
- `AiEvidenceProvider.*`: bounded AI context and local tool evidence read boundary; it consumes page/session-owned analysis state, exposes `diagnostic_event_timeline` plus `diagnostic_event_window`, and avoids tab widget scraping.

Tab extension boundary:
- Analysis tabs are registered through `RTSPAnalysisPage::registerAnalysisTab` with a stable id, title, widget, visibility controller, and optional refresh callback.
- New analysis tabs should create their widget in the relevant setup function and register once in `setupAnalysisArea`; avoid scattered `addTab` calls or direct widget checks in refresh routing.
- Tab refresh callbacks are view-local. Shared packet/GOP/protocol data remains in page/session-owned data paths, and hidden tabs should be marked dirty instead of forcing repaint or model refresh work.
- Forensic Timeline consumes `AnalysisSessionStore::diagnosticEvents()` only; it must not scan `RTSPAnalysisPage` legacy caches, AI prompts, probe protocol state, `ExpertTableModel`, or `GopBarWidget`.

### Analysis Core (`RTSP-Analyzer/src/analysis`)
Responsibility:
- Parse protocol/control/media-related data.
- `AnalysisSessionStore.*`: UI-neutral session data boundary for bounded packet windows, protocol distribution, GOP summary, NALU summary, RTP stream inventory, anomaly snapshots, and diagnostic event snapshots.
- Compute QoS/jitter/compliance/health scoring.
- Export structured reports.

Representative files:
- `RTSPAnalyzerThread.*`, `RTSPHeaderParser.*`, `SDPParser.*`, `RTPParser.*`, `RTCPParser.*`, `NALUParser.*`.
- `ComplianceScorer.*`, `TransportHealthScorer.*`, `ScoresUpdater.*`, `AssessmentReportBuilder.*`.
- `ReportExporter*.{h,cpp}`.

### Infra (`RTSP-Analyzer/src/infrastructure`)
Responsibility:
- Network communication (probe/tshark/socket/http), logging, settings, and resource telemetry.

Representative files:
- `network/ProbeClient.*`, `TSharkProcess.*`, `TSharkParserWorker.*`, `SocketManager.*`, `HttpClient.*`.
- `logging/Logger.*`, `logging/FileLogger.*`.
- `resource/CPUMonitor.*`, `MemoryMonitor.*`, `HandleMonitor.*`.
- `settings/AiProviderSettingsStore.*`.

## Backend Modules

### Probe Service Core (`RTSP-Analyzer - back/src/probe`)
Responsibility:
- Lifecycle of client sessions.
- Parse frontend/hub commands and manage capture tasks.
- Publish summaries/index/detail frames.

Representative files:
- `main_probe.cpp`, `ProbeControlCenter.*`, `CaptureContext.*`, `ProbeTcpServer.*`.
- `TSharkProcessRunner.*`, `TSharkProcess.*`, `TSharkParserWorker.*`, `TSharkBatchDispatcher.*`, `TSharkCommandBuilder.*`.

### Probe Engine (`RTSP-Analyzer - back/src/probe/engine`)
Responsibility:
- Stateless or near-stateless packet/protocol analysis primitives.

Representative files:
- `SDPParser.*`, `RTPParser.*`, `RTCPParser.*`, `NALUParser.*`, `JitterCalculator.*`.

### Protocol Layer (`RTSP-Analyzer - back/src/common/Protocol.h`)
Responsibility:
- Defines frame/header/message type contract between probe and frontend/hub.

## Shared Utility and Data Contracts
- `Types.h` and DTO headers: shared structs and transport data models.
- Time/string utilities in both projects keep helper behavior consistent.
