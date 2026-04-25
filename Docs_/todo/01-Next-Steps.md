# RTSP-Analyzer 后续开发计划 (TODO List)

## 1. 协议实验室深度开发 (Phase 2: Protocol Deep Dive)
*   **[ ] RTCP 闭环计算逻辑**：
    *   接入 `RTCPParser` 实时解析 SR/RR 包。
    *   实现 RTT (往返时延) 计算公式。
    *   计算并推送累积丢包率与抖动 (Interarrival Jitter)。
*   **[ ] TCP 交织模式 (Interleaved) 完美支持**：
    *   在 `ProbeControlCenter` 中实现流式字节检查，识别 `$` 标识。
    *   支持从单个 TCP 连接中分离出交织的 RTP 数据包。
*   **[ ] FFmpeg 深度画像集成**：
    *   恢复 `third_party/ffmpeg` 环境。
    *   集成 `libavcodec` 用于 SPS/PPS NALU 的深度解析（提取宽高、Profile、Level）。
    *   在 HTML 报告中画出媒体流拓扑结构。

## 2. 后端服务化与稳健性 (Phase 3: Service Hardening)
*   **[ ] 报文溯源 (GET_DETAIL) 实现**：
    *   实现 TShark 完整 JSON 详情的按需拉取。
    *   支持通过 HTTP 端口查看特定帧的完整协议树。
*   **[ ] 多租户 Hub 支持**：
    *   优化 `ProbeControlCenter` 以支持多个 Hub 同时连接并独立控制。
    *   实现连接心跳检测与自动资源回收。
*   **[ ] 性能背压控制**：
    *   当 PPS 过高时，实现自动降采样推送策略，保护 Hub 的 UI 响应。

## 3. 可视化报告进化 (Phase 4: Visual Polish)
*   **[ ] 动态图表集成**：
    *   在 HTML 报告中引入 ECharts 或 Chart.js，展示实时的比特率与丢包率曲线。
*   **[ ] 专家诊断建议系统**：
    *   后端内置诊断规则库（如：检测到 401 后提示密码错误，检测到无 RTP 后提示防火墙问题）。
    *   在 HTML 报告显著位置展示“专家操作建议”。

---
*编制：RTSP-Analyzer 架构组*
*日期：2026-04-25*
