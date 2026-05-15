# Monorepo Migration (Keep Subrepo History)

## Goal
Convert current root repo + two nested repos into one repository while preserving commit history of:
- `RTSP-Analyzer`
- `RTSP-Analyzer - back`

## Current State
- Root tracks both folders as gitlink entries (mode `160000`).
- Nested repos still exist with independent history.

## Strategy
Use `git subtree` import from local nested repos into root prefixes.

## Precondition
- Root repo must be clean (`git status` empty).
- Nested repos must be accessible with valid `.git`.

## Automated Script
- `scripts/migrate_to_single_repo_with_history.ps1`

## Execution
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/migrate_to_single_repo_with_history.ps1
```

## What It Does
1. Verifies clean root and nested repos.
2. Adds temporary local remotes to nested repos.
3. Removes gitlink entries from root index.
4. Commits gitlink removal.
5. Imports full history via subtree into path prefixes.
6. Renames nested `.git` to `.git.subrepo.bak` for rollback safety.
7. Removes temporary remotes.

## Post-Checks
- `git log --oneline -- RTSP-Analyzer`
- `git log --oneline -- "RTSP-Analyzer - back"`
- `git ls-files --stage RTSP-Analyzer` should no longer show mode `160000`.

## Rollback Idea
If needed, restore from backup branch or move `.git.subrepo.bak` back in nested directories.
