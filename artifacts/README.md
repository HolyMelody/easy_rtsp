# Artifacts Guide

## Purpose
Provide fixed evidence paths for AI and CI workflows.

## Folder Contract
- `artifacts/ui/baseline/`
- `artifacts/ui/current/`
- `artifacts/logs/`
- `artifacts/metrics/`
- `artifacts/traces/`

## Filename Contract
`YYYYMMDD_<taskid>_<type>_<name>.<ext>`

## Minimum Evidence Matrix
- UI changes: 1 before/after screenshot
- Protocol/network changes: relevant log + metric snapshot
- Performance changes: metric/traces snapshot
