# Do Not Modify List

Default files/directories to avoid editing unless explicitly required:

- `build/` and all nested output files.
- `RTSP-Analyzer/build/` and `RTSP-Analyzer - back/build/`.
- `RTSP-Analyzer/ffmpeg/` and `RTSP-Analyzer - back/ffmpeg/` vendor binaries/headers.
- `RTSP-Analyzer/third_party/qcustomplot/` unless plotting bug requires vendor patch.
- Historical backup files:
- `RTSP-Analyzer/orig_*.cpp`
- `RTSP-Analyzer/orig_*.h`
- `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.cpp.bak`
- Large generated logs and report snapshots unless task requests investigation.

Rationale:
- These locations are generated, external, or archival and typically cause token waste and regression risk.
