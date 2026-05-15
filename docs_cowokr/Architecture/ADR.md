# Architecture Decision Records

## ADR-001: Frontend/Backend Split
- Date: 2026-05-15
- Status: Accepted
- Decision: Keep analyzer UI and probe service as separate projects.
- Reason: isolate capture privileges/process concerns from UI responsiveness and simplify deployment modes.

## ADR-002: Qt + CMake + C++20 Baseline
- Date: 2026-05-15
- Status: Accepted
- Decision: Use Qt6 with CMake and C++20 for both projects.
- Reason: common toolchain, shared utility code, and consistent Windows build path.

## ADR-003: Probe Push + Hub Pull/Control
- Date: 2026-05-15
- Status: Accepted
- Decision: Hub sends capture commands; probe pushes summary/index/detail frames.
- Reason: near-real-time dashboard requirement and simpler frontend polling model.

## ADR-004: Wire Contract via Protocol Header + QDataStream Payload
- Date: 2026-05-15
- Status: Accepted
- Decision: retain explicit message type framing and QDataStream serialization.
- Reason: predictable cross-module integration in Qt stack and easy incremental extension.

## ADR-005: Keep Vendor FFmpeg as Bundled Dependency
- Date: 2026-05-15
- Status: Accepted
- Decision: continue bundled ffmpeg binaries/headers for local reproducible build.
- Reason: reduce environment drift and simplify runtime deployment.
