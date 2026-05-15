# Post-Migration Recovery And Cleanup

## Status
Monorepo migration is completed. Root repository now contains full history of:
- `RTSP-Analyzer`
- `RTSP-Analyzer - back`

Temporary backup directories still exist:
- `RTSP-Analyzer_local_backup`
- `RTSP-Analyzer-back_local_backup`

These backups contain pre-migration stashes from subrepos.

## Recovery (If Needed)
Use backup repos only for comparison/recovery of pre-migration uncommitted work.

Frontend backup:
```powershell
cd D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\RTSP-Analyzer_local_backup
git stash list
git stash show -p "stash@{0}"
```

Backend backup:
```powershell
cd D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\RTSP-Analyzer-back_local_backup
git stash list
git stash show -p "stash@{0}"
```

Apply selectively to monorepo paths (recommended), do not bulk-copy blindly.

## When It Is Safe To Delete Backups
Delete backup directories only after:
1. You confirm no required patch remains in backup stashes.
2. Monorepo branch is pushed and validated.
3. Team confirms rollback point is no longer needed.

## Suggested Finalization Commit Order
1. `chore(monorepo): import subrepo history via subtree`
2. `chore(harness): add hooks, sync/check scripts, governance docs`
3. `docs(architecture): update manifest and operational guides`
