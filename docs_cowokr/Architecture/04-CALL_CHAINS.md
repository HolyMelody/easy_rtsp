# Call Chains

## Chain 1: Frontend Startup
1. `RTSP-Analyzer/src/main.cpp`
2. Initialize logging/message handler.
3. Register Qt meta-types for cross-thread signals.
4. Parse CLI options and set app properties.
5. Create `RTSPAnalysisPage` and show main window.
6. Hub/frontend executable name: `RTSPAnalyzer`.

## Chain 2: Start RTSP Analysis (Frontend)
1. User action in `RTSPAnalysisPage` start flow.
2. `RTSPAnalysisPage_*` routes request into runtime/session/probe modules.
3. `ProbeClient` sends `START_CAPTURE` command to probe.
4. UI waits for summary/index/detail callbacks and updates models/widgets.

## Chain 3: Probe Capture Start (Backend)
1. `main_probe.cpp` starts `ProbeControlCenter` TCP server and `HttpReportServer`.
2. `ProbeControlCenter::onReadyRead()` decodes incoming frame/stream command.
3. `handleMessage(START_CAPTURE)` parses URL/interface.
4. Create or replace `CaptureContext` for client.
5. `CaptureContext` starts tshark-related process flow through `TShark*` modules.
6. Probe/backend executable name: `RTSPProbe`.

## Chain 4: Probe Summary Push
1. `ProbeControlCenter` summary timer ticks at 1Hz.
2. Pull `CaptureContext::currentSummary()` and recent packets.
3. Serialize summary via QDataStream.
4. `sendFrame(PROBE_SUMMARY)` to connected clients.
5. Frontend receives and binds to dashboard/qos/health widgets.

## Chain 5: Packet Detail Query
1. Frontend requests detail for frame id.
2. Probe receives `GET_DETAIL`.
3. `CaptureContext::getPacketDetail(frameId)` lookup.
4. Probe replies `PACKET_DETAIL` frame.
5. Frontend presenter updates detail panel.

## Chain 6: Report Export (Frontend)
1. User triggers export in UI.
2. `RTSPAnalysisPage_Export.cpp` collects model/session data.
3. `ReportExporter*` writes markdown/json report output.

## Chain 7: HTML Runtime Report (Backend)
1. Summary timer prepares task list from active contexts.
2. `HtmlReportGenerator` renders HTML string.
3. `protocol_lab_report.html` is written in exe directory.
4. HTTP server serves the report on configured port.

## Chain 7A: Local Browser AI Chat
1. Browser sends `POST /api/chat` to `LocalAiChatServer`.
2. Server validates provider config, appends the user message to the Qt-owned conversation, creates a chat job, and returns `202` plus `job_id`.
3. Background job runs the same bounded context/tool prompt pipeline as the Qt AI tab.
4. Browser polls `GET /api/chat/status?job_id=...` until the job completes.
5. Server appends the assistant success/error message to the Qt-owned conversation, and the browser reloads `/api/conversations`, `/api/messages`, and `/api/context`.

## Chain 8: Coalesced UI Refresh (Frontend)
1. Packet bursts flow into `PacketIndexManager` and `ExpertTableModel` pending queue.
2. `ExpertTableModel::processBatchUpdates()` updates model state on batch cadence (200ms):
   - Non-filter mode: call `beginInsertRows()` before appending to `m_liveWindowCache`; use `beginResetModel()` only when the sliding window offset changes.
   - Filter mode: collect matching packet indices first, call `beginInsertRows()`, then append to `m_filteredIndices`.
   - Rebuild cache only on offset change when total packets exceed `MAX_VISIBLE_ROWS` and the visible window slides.
3. `RTSPAnalysisPage` marks tab-level dirty flags instead of forcing immediate tab redraw.
4. `m_uiRefreshTimer` (single-shot, 33ms) coalesces burst events into one active-tab refresh pass.
5. Active tab callback consumes store/widget caches (`AnalysisSessionStore`, widget signatures) and avoids full tree rebuild.
6. `updateTabVisibility` keeps current widget stable and applies incremental tab add/remove/reorder.
7. **RtpStreamInventoryWidget**: on `setStreams()` call, detect added/updated/deleted streams via `m_streamIdToRow` mapping, only call `setItem()` for changed rows, reuse QTableWidgetItem objects.
8. **GopBarWidget**: on `updateData()` call, `rebuildFrameCache()` appends only new frames to cache (tracked by `m_lastCachedFrameCount`), full rebuild only on history shrink.
9. **GopBarWidget view isolation**:
   - `updateData()` routes to `updateGopData()` or `updateFrameData()` based on current view mode.
   - GOP pan clamp uses `clampGopPan()` only.
   - Frame pan clamp uses `clampFramePan()` only.
   - Frame rendering width uses per-frame unit width (`pixelsPerUnit`) instead of byte-ratio width, avoiding historical frame shrink when new frames arrive.
