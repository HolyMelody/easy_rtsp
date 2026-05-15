# RTSP Analyzer Fix Summary

Last updated: 2026-05-13

## 1. Canonical Build Path

From this round onward, the only build/output path used for compile and run verification is:

- `D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build`

Verified runtime target:

- `D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build\Debug\RTSPAnalyzer.exe`

The repo-local `RTSP-Analyzer\build` is no longer used for validation.
That duplicate inner build directory has now been removed, leaving the top-level `build` as the only build path in use.

## 2. Fixed Problems

### A. Button overlap around `RTSP Source`

Files:

- `src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp`
- `src/ui/qt/RTSPAnalysisPage_UI_SetupDeep.cpp`

Changes:

- rebuilt the top control bar as a stable grid instead of a brittle fixed-height row
- separated `RTSP Source`, NIC selector, action buttons, status, and metric pills into independent layout cells
- removed fixed layout assumptions that were sensitive to DPI/font scaling
- normalized deep-diagnosis toolbar parenting and sizing so its controls do not bleed into other UI regions

Result:

- startup screenshot from the actual built executable shows the top control area without overlap

Screenshot artifact:

- `RTSP-Analyzer/artifacts/rtspanalyzer_mainwindow.png`

### B. `Deep Diagnosis` protocol hierarchy parsing failed for most packets

Files:

- `src/ui/qt/RTSPAnalysisPage_Connections.cpp`
- `src/ui/qt/RTSPAnalysisPage_Runtime.cpp`
- `src/ui/qt/RTSPAnalysisPage.h`

Changes:

- restored the missing `RTSPAnalysisPage_Connections.cpp` unit
- added real `TSharkProcess::packetsReceivedBatch` ingestion into the expert table pipeline
- cached local tshark detail JSON for both backend frame ids and UI frame ids
- fixed UI-frame to backend-frame mapping via `m_uiFrameToBackendFrame`
- changed expert-row selection to use `ExpertTableModel::getPacket()` instead of reading the visible cell text
- when probe detail is needed, requests now use the real backend frame id instead of the UI display id
- retained the tolerant JSON parsing/repair logic already present in `RTSPAnalysisPage_Runtime.cpp`
- fixed the hidden sequence corruption bug where UI refresh code was incorrectly calling `getNextSequence()` just to read totals

Expected runtime effect:

- rows shown in `Deep Diagnosis` now have matching detail-cache entries or a correct backend detail request path
- protocol tree rendering no longer fails simply because the UI row id and probe frame id diverged

### C. Debug/shutdown exit problem

Files:

- `src/ui/qt/RTSPAnalysisPage.cpp`
- `src/ui/qt/RTSPAnalysisPage_Events.cpp`

Changes:

- close path now explicitly stops tshark, video playback, analyzer activity, probe capture, probe reconnect, and probe socket linkage
- probe signals are disconnected during shutdown
- added explicit `QCoreApplication::exit(0)` / `quit()` on close
- added a Windows-only forced-exit fallback after close to prevent the previously observed stuck process state

Result:

- verified by sending `WM_CLOSE` directly to the real Qt window titled `RTSP Protocol Analyzer`
- process exits with code `0`

## 3. Verification Performed

Date:

- 2026-05-13

Build:

- `cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug`
- result: success

UI verification:

- launched `D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build\Debug\RTSPAnalyzer.exe`
- enumerated process windows and captured the real Qt main window
- confirmed the top control area is not overlapped in the captured window

Shutdown verification:

- posted `WM_CLOSE` to the Qt main window `RTSP Protocol Analyzer`
- result: process exited successfully with `EXITCODE=0`

Residual non-blocking deployment warnings:

- `pwsh.exe` not found in deploy helper step
- `VCINSTALLDIR` warning from `windeployqt`

These warnings did not block executable generation or runtime launch.
