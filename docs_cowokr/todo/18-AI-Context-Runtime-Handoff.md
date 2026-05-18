# AI Context Runtime Handoff

## TL;DR
- Short current AI Context runtime handoff.

## Current Status
- AI Context should be previewed as a human-readable summary, not full JSON.
- `Send`, `Copy Context`, and `Export Context` should build the latest bounded JSON on demand.
- Important runtime events should append timestamped snapshots.
- The contract source of truth is [Architecture/16](/D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md).

## Next Actions
1. Keep the preview compact and readable.
2. Keep the full bounded JSON available for copy/export.
3. Append event snapshots instead of overwriting important changes.
4. Do not reintroduce a second long-form explanation layer into this handoff.

## Read First
- [Architecture/16](/D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md)
- `docs_cowokr/changelog/05-LESSONS_LEARNED.md`

## Acceptance
- Keep this file short.
