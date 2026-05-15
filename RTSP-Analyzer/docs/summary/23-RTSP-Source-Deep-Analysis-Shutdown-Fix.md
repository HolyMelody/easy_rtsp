# RTSP Source / Deep Analysis / Shutdown Fix Report

Date: 2026-05-13

## Scope

This fix covers three reported issues:

1. RTSP Source control bar buttons overlapped in the UI.
2. Deep Analysis protocol hierarchy failed to parse most live packets.
3. Debug errors appeared during application shutdown.

## Fix Summary

### 1. RTSP Source button overlap

Root cause: the control bar used a dense grid layout and later forced a fixed height during `showEvent()`. When font metrics, DPI, translated text, or window width changed, the URL field and action buttons could compete for the same vertical/horizontal space.

Fix:

- Replaced the grid control layout with explicit rows: URL row, action row, and metrics row.
- Removed fixed-height behavior during show events and kept a minimum-height layout contract instead.
- Added minimum label widths and layout size constraints so the panel expands instead of overlapping children.

### 2. Deep Analysis protocol hierarchy parsing

Root cause: live TShark capture emitted `-T json`, which is multi-line/array-oriented JSON, while the live parser consumes one JSON object per line. Most packets were skipped before reaching the protocol tree.

Fix:

- Switched live TShark capture output to `-T ek -x`, which is line-delimited packet JSON.
- Kept raw hex extraction enabled for the hex view.
- Hardened array field parsing against empty arrays.
- Added a summary fallback detail tree when full local/probe packet details are missing or delayed, so selecting a row still shows frame/IP/RTP/status information instead of an empty or disconnected-only view.

### 3. Shutdown debug errors

Root cause: shutdown paths could skip `stopAnalysis()` after clearing state, force-terminate analyzer threads, and leave TShark worker threads or RTSP player read threads joinable.

Fix:

- `closeEvent()` now stops and waits for the analyzer before clearing analysis state.
- Removed forced analyzer `terminate()` from normal page/thread destruction paths.
- Added a `TSharkProcess` destructor that stops capture and joins its worker thread.
- Fixed `RTSPPlayerController::stop()` to join an active read thread even when `isPlaying` was false after a failed connection attempt.
- Added probe shutdown guards to avoid reconnect timers and socket/process callbacks firing while the application is closing.

## Verification

Build command:

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug -- /m:1
```

Result: build completed successfully and produced `build/Debug/RTSPAnalyzer.exe`.

Notes:

- Initial parallel Debug build exposed MSVC PDB writer contention (`C1041`). The project already includes `/FS` for MSVC; rebuilding regenerated the project and completed successfully.
- `windeployqt` emitted a non-fatal warning about `VCINSTALLDIR` and skipped OpenSSL plugin deployment. This is unrelated to the three reported fixes.
