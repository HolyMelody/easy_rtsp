# EasyPlayer RTSP Win

This repository contains one product split into two executables:

- `RTSPAnalyzer`: Hub/frontend UI
- `RTSPProbe`: Probe/backend capture service

## Layout

- `RTSPAnalyzer/`: frontend source tree
- `RTSPProbe/`: backend source tree
- `build/`: the only active workspace build directory
- `docs_cowokr/`: canonical docs and architecture contract

## Build

From the repository root:

```powershell
mkdir build
cd build
cmake -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="E:/QT/6.11.0/msvc2022_64" ..
cmake --build . --config Debug
```

## Run

- Start `RTSPProbe.exe` first if you want the backend available immediately.
- Start `RTSPAnalyzer.exe` second; it will resolve the real `RTSPProbe.exe` from the workspace outputs when available.

## Notes

- Do not use historical folder names such as `RTSP-Analyzer` or `RTSP-Analyzer - back` in new docs or build notes.
- Do not create additional active build trees outside the root `build/` directory.
