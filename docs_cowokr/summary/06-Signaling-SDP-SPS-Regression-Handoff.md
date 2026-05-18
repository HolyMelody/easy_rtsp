# Signaling / SDP / SPS Regression Handoff

## TL;DR
- This handoff records the diagnostic contract for signaling, SDP, and live SPS summaries.
- Keepalive traffic is background state by default.
- AI context must consume bounded semantic summaries, not raw dumps.

## Current Status
- The active fix path centers on semantic signaling labels, bounded SDP translation, live SPS fingerprint summaries, and keepalive-aware sequence rendering.
- The contract source of truth is [Architecture/16](/D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/docs_cowokr/Architecture/16-Device-Side-Encoding-Diagnostic-Data-Contract.md).
- This summary is intentionally short; detailed history belongs in the architecture contract and task notes.

## Key Fixes
- Signaling now exposes semantic labels and state rows instead of raw-only display.
- SDP translation favors a bounded semantic excerpt over full raw text.
- Live SPS fingerprint state is surfaced as `new`, `stable`, or `changed`, with SDP match context.
- Sequence diagram rendering de-emphasizes keepalive traffic.
- AI context includes bounded `signaling_summary`, `sdp_summary`, and `sps_summary` fields.

## Remaining Work
- Validate live runtime behavior in the UI.
- Confirm protocol distribution does not collapse into RTP-only semantics when RTSP/SDP/RTCP facts exist.
- Keep future updates in compact snapshot form.

## Acceptance
- Semantic view is primary.
- Raw excerpts are bounded and clearly marked.
- AI context stays compact.
- New evidence should update the contract, not expand this handoff.
