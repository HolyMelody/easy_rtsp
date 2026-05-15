# Build And Debug

## Frontend Build (RTSP-Analyzer)
1. Configure with CMake and Qt6 path.
2. Build target `RTSPAnalyzer`.
3. Runtime deploy via post-build `windeployqt` and ffmpeg dll copy.

Key file:
- `RTSP-Analyzer/CMakeLists.txt`

## Backend Build (RTSP-Analyzer - back)
1. Configure with CMake and Qt6 path.
2. Build target `RTSPProbe`.
3. Runtime deploy via post-build `windeployqt` and ffmpeg dll copy.

Key file:
- `RTSP-Analyzer - back/CMakeLists.txt`

## Runtime Entry
- Frontend: `RTSP-Analyzer/src/main.cpp`
- Backend: `RTSP-Analyzer - back/src/probe/main_probe.cpp`

## Debug Priority
1. Check executable local logs (`rtsp_analyzer.log`, debug logs).
2. Confirm probe TCP/HTTP ports are open.
3. Validate tshark availability and permission (backend requires elevated rights on Windows).
4. Validate frame serialization contract (`Protocol.h`, probe send/receive, frontend parser).

## Known Environment Assumptions
- Windows + MSVC 2022 toolchain.
- Qt 6.11.0 path present in CMake.
- TShark/Wireshark installed for backend capture.
