# Do Not Modify List

Default files/directories to avoid editing unless explicitly required:

- `build/` and all nested output files.
- `RTSPAnalyzer/build/` and `RTSPProbe/build/`.
- `RTSPAnalyzer/ffmpeg/` and `RTSPProbe/ffmpeg/` vendor binaries/headers.
- `RTSPAnalyzer/third_party/qcustomplot/` unless plotting bug requires vendor patch.
- Historical backup files:
- `RTSPAnalyzer/orig_*.cpp`
- `RTSPAnalyzer/orig_*.h`
- `RTSPAnalyzer/src/ui/qt/RTSPAnalysisPage.cpp.bak`
- Large generated logs and report snapshots unless task requests investigation.

Rationale:
- These locations are generated, external, or archival and typically cause token waste and regression risk.
