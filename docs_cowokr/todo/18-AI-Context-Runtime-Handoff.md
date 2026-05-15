# AI Context / Runtime Handoff

**Date**: 2026-05-14  
**Purpose**: Record the latest discussion, current issues, partial implementation state, and next execution plan before opening a new thread.

---

## 1. Current User Goals

The user confirmed three priorities:

1. **AI must answer reliably**
   - Recent AI request failed with `HTTP 401 Unauthorized - Invalid token`.
   - A later connection test showed `/v1/models` returned HTTP 200, but that does not prove `/v1/chat/completions` works.
   - The next thread should fix the provider validation path so `Test Connection` verifies the same chat endpoint, model, base URL, and API key used by `Run Analysis`.

2. **AI Context should be clear**
   - `Evidence Snapshot` is effectively the AI Context preview.
   - The label should be changed to **AI Context**.
   - The preview should show a human-readable summary of data sources and limitations instead of dumping full JSON by default.
   - `Copy Context` / `Export Context` should still use the complete bounded JSON.

3. **Runtime and event history matter**
   - The app should show which RTSP URL is running and how long it has been running.
   - Runtime data should be included in AI Context.
   - Important event-driven changes should be appended as timestamped event snapshots, not overwritten by the next update.

---

## 2. Decisions From Discussion

### 2.1 Evidence Snapshot Naming

Decision:

- Rename `Evidence Snapshot` to `AI Context`.

Reason:

- `Evidence Snapshot` and AI Context are currently the same concept from the user perspective.
- `AI Context` is clearer because the user wants to know exactly what data AI can see.

Recommended preview structure:

```text
AI Context

Session
RTSP: rtsp://.../ch01
Status: Playing
Started: 2026-05-14T...
Runtime: 00:12:35

Data Sources
Session: available
QoS: 24 samples
GOP/NALU: 180 cached records
SDP: available
Packets: recent 200 scanned / 30 included
Assessment: available
Signaling: shadow excerpt included
Audio: metadata only

Key Evidence
- Loss: 0.2%, jitter: 13.4 ms
- Codec: H265, 2560x1440
- Max IDR interval: 2000 ms
- Packet issues: 3 critical, 12 damaged

Limitations
- Full packet payloads are not included
- Full video frames are not included
- Audio decode/playback is not implemented
- Context is bounded for performance
```

### 2.2 Context Update Strategy

Decision:

- Use **event-driven dirty marking + low-frequency visible preview refresh + forced rebuild on user action**.

Rules:

1. Key events set `contextDirty = true`.
2. AI Tab visible: refresh preview every 3-5 seconds if dirty.
3. AI Tab hidden: do not rebuild preview.
4. `Send`, `Copy Context`, and `Export Context`: always build the latest full bounded JSON immediately.
5. Preview should be human-readable summary; full JSON remains for copy/export/request payload.

### 2.3 Event Snapshots

Decision:

- Current state may be overwritten.
- Important events must be appended as bounded timestamped timeline entries.

Recommended event object:

```json
{
  "time": "2026-05-14T15:30:12",
  "elapsed_ms": 84231,
  "event_type": "qos_degradation",
  "source": "qos",
  "summary": "Jitter rose above 80 ms, loss 3.2%",
  "severity": "warning",
  "evidence": {
    "jitter_ms": 82.4,
    "loss_rate_pct": 3.2,
    "bitrate_kbps": 1800
  }
}
```

Recommended events:

- `session_started`
- `session_stopped`
- `sdp_parsed`
- `connection_status_changed`
- `qos_degradation`
- `qos_recovered`
- `packet_loss_detected`
- `gop_anomaly`
- `nalu_compliance_error`
- `assessment_score_changed`
- `ai_request_sent`
- `ai_request_failed`
- `ai_response_received`

Bounds:

- Keep latest 200 events.
- Include latest 20 events in AI Context.
- Include latest 10 warning/error events.
- Include event counts by type.
- High-frequency events must be throttled, for example one event per type per 10 seconds.
- Never store full packet payloads, full video frames, or long raw logs in event snapshots.

---

## 3. Current Partial Code State

There are uncommitted changes in `RTSP-Analyzer` around AI Context, chat UI, and runtime display.

Known modified files:

- `src/ui/qt/RTSPAnalysisPage.h`
- `src/ui/qt/RTSPAnalysisPage_Session.cpp`
- `src/ui/qt/RTSPAnalysisPage_UI_SetupViews.cpp`
- `src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp`
- `src/ui/qt/RTSPAnalysisPage_Connections.cpp`

Important: `RTSPAnalysisPage_Session.cpp` already had existing uncommitted AI Context expansion before the latest runtime/context work. Do not assume all changes in that file were made in the latest turn.

### 3.1 Runtime Work Already Partially Applied

The latest turn added/started adding:

- `m_sessionRuntimeLabel` in the header.
- `m_activeSessionUrl` in the header.
- Top metric pill named `Runtime`.
- On `proceedWithPlay()`:
  - lock active URL
  - set `m_sessionStartTimeMs`
  - reset runtime label to `00:00`
- On `onPauseClicked()`:
  - keep final runtime text
- In `updateRefreshCountdown()`:
  - update runtime label while analyzing
- In `buildAiContextSnapshot()`:
  - add `active_url`
  - add `is_running`
  - add `started_at`
  - add `elapsed_ms`
  - add `elapsed_seconds`

Debug build passed after these changes:

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer -- /m:1
```

Startup smoke test also passed:

- `MainWindowHandle != 0`
- `Title = RTSP Protocol Analyzer`
- `Responding = True`

### 3.2 Previous Playback Performance Commit

Already committed in subrepo:

- `3506475 perf(playback): throttle render path and sampled logs`

Already committed in outer repo:

- `09a6a93 docs(perf): record playback stability pass`

That pass:

- throttled RGB conversion / Qt frame callback to display cadence
- reused RGB buffer
- switched preview scaling path to cheaper conversion
- sampled Probe high-frequency logs
- reduced debug log flush pressure

---

## 4. AI 401 Issue Analysis

Observed chat:

```text
AI analysis failed: HTTP 401 in 1159 ms
Endpoint: https://vip-sg.freemodel.dev/v1/chat/completions
Network error: Host requires authentication
Response: {"error":"Unauthorized - Invalid token"}

System:
AI connection OK: models HTTP 200 in 259 ms
Endpoint: https://vip-sg.freemodel.dev/v1/models
```

Conclusion:

- `/models` HTTP 200 is insufficient validation.
- `Run Analysis` failed on `/chat/completions` due to token/auth.
- Fix should make `Test Connection` validate the same effective chat request path used by `Run Analysis`.

Recommended fix:

1. Normalize Base URL once, ideally through a helper.
2. Use the same effective provider config for both Test and Run:
   - provider name
   - base_url
   - model
   - api_key
   - timeout
   - temperature
3. `Test Connection` should:
   - optionally check `/models`
   - but must also perform a minimal `/chat/completions` ping
   - report chat auth status clearly
4. If `/models` passes but `/chat/completions` fails, UI should say:

```text
Models endpoint OK, chat endpoint failed: HTTP 401 Unauthorized.
The API key/model may not be valid for chat completions.
```

---

## 5. Recommended Next Execution Plan

Use small steps. Compile after each meaningful step.

### Step 1: Stabilize Current Partial Changes

1. Review current diff for:
   - `RTSPAnalysisPage.h`
   - `RTSPAnalysisPage_Session.cpp`
   - `RTSPAnalysisPage_UI_SetupViews.cpp`
   - `RTSPAnalysisPage_UI_SetupCore.cpp`
   - `RTSPAnalysisPage_Connections.cpp`
2. Re-run Debug build.
3. If successful, keep going.

### Step 2: Fix AI Connection Validation

Implement:

- shared normalized chat endpoint logic
- `Test Connection` must test `/chat/completions`
- clear status for `/models` OK but chat 401

Compile:

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer -- /m:1
```

### Step 3: Rename and Format AI Context Preview

Implement:

- Rename UI title `Evidence Snapshot` to `AI Context`.
- Add helper such as:

```cpp
QString RTSPAnalysisPage::buildAiContextPreviewText(const QJsonObject& context) const;
```

- Use it for the preview area.
- Keep full JSON for `Send`, `Copy Context`, and `Export Context`.

### Step 4: Add Event Timeline

Implement minimal bounded event store:

Header fields:

```cpp
QVariantList m_aiContextEvents;
QMap<QString, qint64> m_lastAiContextEventByTypeMs;
bool m_aiContextDirty = true;
```

Helpers:

```cpp
void markAiContextDirty();
void appendAiContextEvent(const QString& type,
                          const QString& source,
                          const QString& summary,
                          const QString& severity = "info",
                          const QJsonObject& evidence = {});
void refreshAiContextPreview(bool force = false);
```

Event policy:

- Append `session_started` in `proceedWithPlay`.
- Append `session_stopped` in `onPauseClicked`.
- Append `connection_status_changed` in `onConnectionStatusChanged`.
- Append `sdp_parsed` in `onSdpParsed`.
- Append warning/error events for `onAnomalyDetected`.
- Append `ai_request_sent`, `ai_request_failed`, `ai_response_received` around AI requests.

Add to AI Context:

```json
"event_timeline": {
  "total_events": 123,
  "recent_events": [...],
  "recent_warnings": [...],
  "event_counts": {...}
}
```

### Step 5: Preview Refresh Policy

Use existing `m_uiRefreshTimer` or a dedicated timer.

Recommended:

- AI Tab visible and dirty: refresh preview every 5 seconds.
- `Send`, `Copy`, `Export`: force latest context build.
- Do not rebuild when AI Tab is hidden.

### Step 6: Report and Git

Update:

- `docs_cowokr/todo/16-Phased-Execution-Report-AI-AV-Analysis_CURRENT.md`

Suggested new section:

```text
14.10 AI Context Runtime and Event Timeline
```

Commit in subrepo first:

```text
fix(ai): validate chat endpoint and clarify context timeline
```

Then commit outer repo:

```text
docs(ai): record context runtime timeline pass
```

Do not commit build outputs or logs.

---

## 6. Important Constraints

- Keep AI Context bounded.
- Do not include full packet payloads.
- Do not include full video frames.
- Do not rebuild context constantly when AI Tab is hidden.
- Preserve existing user/uncommitted changes.
- Continue using Qt Widgets, not QML.
- Keep UI consistent with `RTSP-Analyzer/docs/Ref/handbook/UI_Design_System.md`.
- Compile in small steps.

