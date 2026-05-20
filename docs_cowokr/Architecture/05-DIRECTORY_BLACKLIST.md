# Directory Blacklist

Default exclude directories/files to save tokens:

- `build/`
- `RTSP-Analyzer/build/`
- `RTSP-Analyzer - back/build/`
- `RTSP-Analyzer - back/test_hub_sim_build/`
- `.git/`, `.vs/`, `.vscode/`
- `**/*.obj`, `**/*.pdb`, `**/*.dll`, `**/*.tlog`, `**/*.recipe`
- Runtime logs and artifacts:
- `rtsp_analyzer.log`, `rtsp_analyzer_debug.log`, `live_stdout.log`, `live_stderr.log`
- Historical generated reports unless task-specific:
- `rtsp_analysis_*.md`, `rtsp_assessment_*.md`, `temp_*.txt`
- `docs_cowokr/changelog/doc_gardening_report_*.md`, `docs_cowokr/changelog/doc_compaction_report_*.md`, `docs_cowokr/changelog/repo_size_report_*.md`
- `artifacts/archive/docs_cowokr/changelog/*_report_*.md`
- Vendor and reference docs (open only if dependency-level issue):
- `RTSP-Analyzer/ffmpeg/**`
- `RTSP-Analyzer - back/ffmpeg/**`
- `RTSP-Analyzer/Reference/**`
- `RTSP-Analyzer - back/Reference/**`
- Backup and obsolete snapshots:
- `RTSP-Analyzer - back/Docs_/`
- `RTSP-Analyzer/orig_*.cpp`
- `RTSP-Analyzer/orig_*.h`
- `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage.cpp.bak`
