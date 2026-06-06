# EasyPlayer RTSP Win

This repository contains one product split into two executables:

- `RTSPAnalyzer`: Hub/frontend UI
- `RTSPProbe`: Probe/backend capture service

## What this project does
- Captures and analyzes RTSP traffic.
- Presents playback, protocol, GOP, audio, and AI evidence views in the Hub.
- Runs probe-side capture, parsing, aggregation, and local HTML status reporting in the Probe.

## Repository Layout
- `RTSPAnalyzer/`: frontend source tree.
- `RTSPProbe/`: backend source tree.
- `build/`: the only active workspace build directory.
- `docs_cowokr/`: canonical docs and architecture contract.
- `artifacts/`: evidence, reports, and archival outputs.

## Release Readiness
Before final release, verify:
1. Debug build succeeds.
2. Mandatory maintenance scripts succeed.
3. `docs_cowokr` is synchronized with source and build metadata.
4. Evidence artifacts are available for any UI, probe, or network-facing changes.
5. `README.md` and the active docs reflect the current repo layout and runtime entry points.

## Build
From the repository root:

```powershell
mkdir build
cd build
cmake -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="E:/QT/6.11.0/msvc2022_64" ..
cmake --build . --config Debug
```

## One-Click Deployment
For a new Windows machine, extract the deployment package and run:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Start-EasyPlayer.ps1
```

From this repository, the equivalent developer entry is:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run.ps1
```

The deployment flow checks or installs CMake, MSVC Build Tools, Qt 6.11.0
MSVC 2022 64-bit, and Wireshark/TShark, then configures CMake, builds both
executables, and launches the Hub. Qt's online installer is interactive; select
`Qt 6.11.0 > MSVC 2022 64-bit` when prompted.

To create a source deployment zip:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\package-deployment.ps1 -Config Release
```

The zip is written under `artifacts/deploy/`.

## Run
- Start `RTSPProbe.exe` first if you want the backend available immediately.
- Start `RTSPAnalyzer.exe` second; it will resolve the real `RTSPProbe.exe` from the workspace outputs when available.
- The root `build/` directory is the canonical output location.
- For one-click launch from Windows Explorer, use `scripts/run.ps1` or `scripts/bootstrap-and-run.ps1` from a PowerShell session.

## Verification and Diagnostics
- Probe-side capture and long-run stability depend on Wireshark/TShark availability.
- If playback or diagnosis appears empty, confirm the Probe is armed and packet ingestion is actually occurring.
- For AI context issues, the source of truth is `docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md`.

## Docs
- `docs_cowokr/`: SSOT for architecture, governance, lessons, and task navigation.
- Keep active docs short and update impacted docs in the same change scope.

## Notes
- Do not use historical folder names such as `RTSP-Analyzer` or `RTSP-Analyzer - back` in new docs or build notes.
- Do not create additional active build trees outside the root `build/` directory.
