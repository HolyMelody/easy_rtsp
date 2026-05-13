# RTSP Analyzer Architecture And Runtime Fix Summary

Last updated: 2026-05-13

## 1. Current Truth

The architecture refactor is still in progress and is not honestly "fully completed" yet.

What is now true after this round:
- the top control area was restructured again so the RTSP URL input no longer shares the first row with action buttons
- the `Deep Diagnosis` data path was repaired from startup state through capture subscription and fallback packet ingress
- close-window shutdown now enters a quiet teardown path earlier, to avoid expected stop/cancel errors surfacing as modal dialogs
- build and process-level smoke tests passed on 2026-05-13

What is not yet fully verified from the terminal side:
- final visual confirmation of the startup layout on your screen still needs your eyes
- full live-stream functional validation of `Deep Diagnosis` detail output still depends on running against your RTSP source and checking the UI

## 2. Problems Fixed In This Round

### Problem A - Top bar still overlapped at startup

Observed issue:
- the RTSP source row still placed the URL editor and action buttons in the same horizontal row
- at initial width this could still collapse into overlap, even though it looked better after analysis started

Code fix:
- `RTSPAnalysisPage_UI_SetupCore.cpp`
- the first row now contains only `RTSP Source` plus the expanding URL input
- `Start Analysis` and `Stop` were moved into the second row beside the NIC selector and live metrics
- control-bar height and field spacing were adjusted to match the new structure

Expected effect:
- startup layout should now be structurally stable instead of relying on runtime relayout

### Problem B - `Deep Diagnosis` had no data

Observed issue:
- probe linkage defaulted to checked in UI, but the runtime state flag was not initialized accordingly
- if the probe connected after page creation, capture startup could be skipped because `m_shouldBeConnected` was still `false`
- `PLAY` path also sent `START_CAPTURE` without first sending `SUBSCRIBE_DIAGNOSIS`
- when backend packet flow was absent, the page had no fallback packet feed

Code fix:
- `RTSPAnalysisPage.cpp`
  - initialize `m_shouldBeConnected` from the default checked state of the probe linkage button
- `RTSPAnalysisPage_Runtime.cpp`
  - set `m_shouldBeConnected` when analysis starts
  - send `sendSubscribeDiagnosis()` immediately before `sendStartCapture(...)`
  - mark backend packet ingress time when probe packet summaries arrive
- `RTSPAnalysisPage_Connections.cpp`
  - connect `RTSPAnalyzerThread::shadowPacketReceived` into `PacketIndexManager` as a fallback feed when probe truth is not active yet

Expected effect:
- `Deep Diagnosis` should no longer stay empty just because probe connection timing or subscription order was wrong
- probe packet summaries remain the preferred source once they are actually flowing
- analyzer shadow packets now prevent the page from being completely blank while backend truth is absent

### Problem C - Clicking the window close button could trigger error popups

Observed issue:
- expected teardown errors such as cancellation / immediate-exit style messages could still surface during normal shutdown

Code fix:
- `RTSPAnalysisPage.h`
  - added `m_isShuttingDown`
- `RTSPAnalysisPage_Events.cpp`
  - added `closeEvent(...)` to mark shutdown before teardown work begins
  - stop reconnect timer, local capture, probe capture, analyzer, and video playback during close path
- `RTSPAnalysisPage.cpp`
  - destructor now also marks the page as closing and sends probe stop when needed
- `RTSPAnalysisPage_Data.cpp`
  - suppresses benign shutdown error dialogs when the page is already closing
- `RTSPAnalysisPage_Connections.cpp`
  - suppresses benign `TShark` shutdown dialogs during close-time teardown

Expected effect:
- clicking the window close button should no longer produce the old expected-error modal path during normal shutdown

## 3. Verification Performed

Verified on 2026-05-13:

Build:
- `cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug`
- result: success

Runtime smoke:
- relaunched `build/Debug/RTSPAnalyzer.exe`
- process started successfully

Close-path smoke:
- launched the app and sent a window-close message programmatically
- `CloseMainWindow()` returned success
- the process completed shutdown afterward instead of staying permanently blocked

Residual non-blocking warnings still remain in the build/deploy chain:
- `pwsh.exe` not found during deploy helper step
- `vcpkg.applocal.log` path warning
- `VCINSTALLDIR` warning from `windeployqt`

These warnings still do not block executable generation or app launch.

## 4. Architecture Status

Completed enough to proceed:
- UI setup is more deterministic than before
- `Deep Diagnosis` startup orchestration is materially stronger
- shutdown handling is now less coupled to late destructor timing

Still not complete:
- page runtime logic is still too concentrated in `RTSPAnalysisPage_*`
- probe/session/detail orchestration still needs more extraction into dedicated controllers or presenters
- standards evidence generation has improved, but is not yet fully unified behind one declarative catalog

Conclusion:
- the project is in a better and safer state
- the architecture refactor is still ongoing, but this blocking bugfix stage is now materially complete

## 5. Next Stage Gate

Before pushing deeper into Phase 2 optimization, the current recommended gate is:
- you launch this build and visually confirm the startup top bar no longer overlaps
- you run one live RTSP session and confirm `Deep Diagnosis` table rows now appear
- you close the app once from the window close button and confirm the old popup no longer appears

If those three user-facing checks pass on your machine, Phase 2 can continue without carrying these regressions forward.
