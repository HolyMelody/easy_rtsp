# Lessons Learned Ledger

Use one entry per incident/fix so future agent runs avoid repeat failures.

## Entry Template
- Lesson ID: LL-YYYYMMDD-XXX
- Date:
- Task/Scope:
- Symptom:
- Root Cause:
- Fix:
- New Guardrail Added:
- Verification Evidence (paths):
- Agent Tool-Call Notes:
- Environment Judgment: DEV_LOCAL | PROD_LIKE_REPO | PROD_ENV
- Production Risk Decision: Low | Medium | High
- Reuse Instruction for Next Agent:
- Related Commit(s):

---
- Lesson ID: LL-20260515-001
- Date: 2026-05-15
- Task/Scope: Monorepo migration + repository slimming + harness hardening
- Symptom: push failed due to oversize repository and remote rejection; repeated hook spawn/index.lock friction
- Root Cause: build artifacts/log binaries were versioned; nested gitlinks and local shell/hook compatibility issues
- Fix: subtree import to single repo; history rewrite to remove binary/log/build artifacts; large-file gate; hook wrapper hardening
- New Guardrail Added: check_large_files + repo_size_check + DoD acceptance gate + per-run mandatory scripts
- Verification Evidence (paths): docs_cowokr/changelog/repo_size_report_20260515_110201.md; docs_cowokr/governance/ACCEPTANCE_GATE.md
- Agent Tool-Call Notes: used history rewrite and force push with explicit backup branch and post-gc verification
- Environment Judgment: PROD_LIKE_REPO
- Production Risk Decision: High
- Reuse Instruction for Next Agent: never version build outputs; run all mandatory scripts before commit/push; check recent lessons first
- Related Commit(s): f64eb5d,77cbdbb,fd613a9,40f4bba

---

- Lesson ID: LL-20260515-002
- Date: 2026-05-15
- Task/Scope: AI Context evidence schema, AI result source blocks, export field/unit alignment
- Symptom: mandatory Debug build failed before business commits because `avcodec.lib` was missing, then failed again when post-build copied absent FFmpeg DLLs
- Root Cause: `third_party/ffmpeg/lib` contained `.def` import definitions but no generated MSVC `.lib` files; `third_party/ffmpeg/bin` runtime DLLs are intentionally untracked/absent
- Fix: CMake now generates MSVC import libs from `.def` files under the build tree and only adds FFmpeg DLL copy steps when the DLL exists
- New Guardrail Added: build graph tolerates missing untracked FFmpeg import libs while still warning about missing runtime DLLs
- Verification Evidence (paths): docs_cowokr/todo/16-Phased-Execution-Report-AI-AV-Analysis.md; build/Debug/RTSPAnalyzer.exe
- Agent Tool-Call Notes: used local `lib.exe` once to confirm `.def` files were valid, then moved the import-lib generation into CMake; used `git reset --soft HEAD~1` once to split an over-broad local commit without losing changes
- Environment Judgment: DEV_LOCAL
- Production Risk Decision: Medium
- Reuse Instruction for Next Agent: if FFmpeg link fails on Windows, inspect `third_party/ffmpeg/lib/*.def` and CMake import-lib generation before adding binary `.lib` files to git; keep runtime DLLs outside commits unless policy changes
- Related Commit(s): 30e82b0,9d21ac5,aa5ce78,202c39b
