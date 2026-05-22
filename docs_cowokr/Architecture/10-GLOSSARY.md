# Glossary

- RTSP: Real Time Streaming Protocol, signaling/control plane for media sessions.
- SDP: Session Description Protocol payload in RTSP signaling.
- RTP: Real-time Transport Protocol for media packets.
- RTCP: RTP control protocol for quality/statistics feedback.
- NALU: Network Abstraction Layer Unit (H.264/H.265 payload unit).
- GOP: Group of Pictures, keyframe and dependent frame interval unit.
- Probe: backend capture/analyze process executable (`RTSPProbe`).
- Hub: frontend side control/visualization executable (`RTSPAnalyzer`).
- Product: one repository/product split into Hub/frontend + Probe/backend executables.
- CaptureContext: backend per-stream session runtime object.
- PacketIndex: lightweight row-level packet summary for UI lists.
- ProbeSummary: periodic aggregate metrics payload (pps, bitrate, loss, jitter, etc.).
- QDataStream Frame: serialization format used for backend/frontend message exchange.
- TShark: packet capture/parsing tool from Wireshark used by backend.
- QoS: quality metrics including loss, jitter, throughput-related indicators.
