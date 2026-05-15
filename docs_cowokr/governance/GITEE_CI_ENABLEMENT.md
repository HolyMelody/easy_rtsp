# Gitee CI Enablement Checklist

## Goal
Ensure remote branch protection is real and cannot be bypassed locally.

## Steps
1. Open repository settings in Gitee.
2. Enable pipeline for this repository.
3. Ensure workflow file exists:
- `.gitee/workflows/docs-sync-gate.yml`
4. Configure branch protection on `master`:
- require successful pipeline before merge/push (if available in your plan)
5. Verify pipeline runs on push:
- must execute `scripts/sync_architecture.ps1`
- must execute `scripts/check_docs_sync.ps1`
6. Optional hardening:
- add `scripts/check_large_files.ps1` to pipeline

## Manual Verification
After enabling:
1. Push a test commit with docs unsynced.
2. Confirm pipeline fails.
3. Fix docs and push again.
4. Confirm pipeline passes.
