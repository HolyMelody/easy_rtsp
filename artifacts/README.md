# Artifacts Guide

## Purpose
Provide fixed evidence paths for AI and CI workflows.

## Folder Contract
- `artifacts/ui/baseline/`
- `artifacts/ui/current/`
- `artifacts/logs/`
- `artifacts/metrics/`
- `artifacts/traces/`
- `artifacts/archive/`

## Archive Contract
- `artifacts/archive/docs_cowokr/changelog/` stores timestamped maintenance reports that were retired from `docs_cowokr/changelog/`.

## Filename Contract
`YYYYMMDD_<taskid>_<type>_<name>.<ext>`

## Minimum Evidence Matrix
- UI changes: screenshot evidence only when useful for review; ask the user to capture and save it under `artifacts/ui/current/` or `artifacts/ui/baseline/`
- Protocol/network changes: relevant log + metric snapshot
- Performance changes: metric/traces snapshot
