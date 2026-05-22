# Build And Debug

## Product Layout
- One repository, one workspace build tree, two executables.
- `RTSPAnalyzer` is the Hub/frontend UI.
- `RTSPProbe` is the Probe/backend capture service.

## Build Rule
1. Use the repository root `build/` directory only.
2. Do not keep nested active build trees under `RTSPAnalyzer/` or `RTSPProbe/`.
3. The root `CMakeLists.txt` is the canonical build entry for the whole product.

## Frontend Build
1. Configure from the repository root.
2. Build target `RTSPAnalyzer`.
3. Runtime deploy is handled by post-build `windeployqt` and FFmpeg DLL copy.

Key file:
- `RTSPAnalyzer/CMakeLists.txt`

## Backend Build
1. Configure from the repository root.
2. Build target `RTSPProbe`.
3. Runtime deploy is handled by post-build `windeployqt` and FFmpeg DLL copy.
4. If `RTSPProbe.exe` cannot be resolved from the root workspace build outputs, deep-diagnosis features must fail fast instead of looping on localhost reconnects.

Key file:
- `RTSPProbe/CMakeLists.txt`

## Runtime Entry
- Frontend: `RTSPAnalyzer/src/main.cpp`
- Backend: `RTSPProbe/src/probe/main_probe.cpp`

## Naming Rule
- Use `Hub` for the frontend analysis UI and `Probe` for the backend capture service in docs, logs, and build notes.
- Avoid labels like `main app`, `back app`, `Qt app`, or legacy folder names when they can be mistaken for the wrong executable.

## Debug Priority
1. Check executable local logs (`rtsp_analyzer.log`, debug logs).
2. Confirm probe TCP/HTTP ports are open.
3. Validate tshark availability and permission on the backend.
4. Validate the wire contract (`Protocol.h`, probe send/receive, frontend parser).

## Known Environment Assumptions
- Windows + MSVC 2022 toolchain.
- Qt 6.11.0 path present in CMake.
- TShark/Wireshark installed for backend capture.
