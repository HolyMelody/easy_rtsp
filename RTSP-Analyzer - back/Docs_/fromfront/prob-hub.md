# RTSP-Analyzer 探针-中心联动技术方案 (Probe-Hub Spec)

## 1. 方案背景
为了解决单进程架构在处理高频（10,000+ PPS）网络包时的 UI 卡顿与内存崩溃问题，本方案建议采用“双进程隔离”架构。
- **Hub (主程序)**：负责 UI 渲染、视频播放及专家建议展示。
- **Probe (探针进程)**：负责高性能 Npcap 抓包、TShark 报文解析、数据持久化。

## 2. 通信协议规范
协议采用 **TCP + 自定义二进制帧** 封装（预留 Protobuf 接口），确保在 Windows 环境下实现高吞吐、低延迟的跨进程通信。

### 2.1 传输层
- **地址**：Local Loopback (127.0.0.1)
- **端口**：默认 9999 (可配置)
- **封包格式 (Frame)**：
  ```
  [ 4 Bytes: Total Length ] [ 4 Bytes: Message Type ] [ N Bytes: Payload ]
  ```

### 2.2 消息类型定义
| Type ID | 消息名称 | 方向 | 核心字段描述 |
| :--- | :--- | :--- | :--- |
| **0** | HEARTBEAT | Hub <-> Probe | 确认双端存活，Probe 需回复 ACK |
| **1** | START_CAPTURE | Hub -> Probe | 指令：启动抓包。Payload: `rtsp_url` |
| **2** | STOP_CAPTURE | Hub -> Probe | 指令：停止抓包。 |
| **3** | GET_DETAIL | Hub -> Probe | 指令：按需查询报文详情。Payload: `frame_number` |
| **100** | PROBE_SUMMARY | Probe -> Hub | 实时监控 (1Hz)。Payload: `pps`, `bps`, `jitter`, `loss_rate` |
| **101** | PACKET_INDEX | Probe -> Hub | 轻量报文摘要。Payload: `frame_number`, `timestamp`, `proto`, `info` |
| **102** | PACKET_DETAIL | Probe -> Hub | 报文详情回传。Payload: `frame_number`, `raw_json_content` |

## 3. 后端 (Probe) 核心职责
后端需要实现以下高并发逻辑：

1.  **静默采集**：使用 Npcap 捕获流量，仅针对 `rtsp_url` 中的 IP/Port 进行过滤。
2.  **数据降维**：
    -   **摘要推送**：每秒仅发送 1 条 `PROBE_SUMMARY` 给前端更新图表。
    -   **索引推送**：对于原始报文，仅推送 `PACKET_INDEX`（约 100 字节/条），用于前端虚拟表格占位。
3.  **大文件分卷存储**：原始 TShark 解析出的巨量 JSON 必须存储在后端本地磁盘（建议用内存映射文件 mmap 提升性能）。
4.  **按需拉取 (On-Demand)**：只有当前端用户点击表格行时，后端才根据 `frame_number` 从磁盘/缓存中检索完整的 JSON 细节并发送。

## 4. 异常处理 (Reliability)
- **背压控制**：若 TCP 发送队列积压，后端应主动丢弃旧的报文索引（Packet Index），优先保证监控摘要（Summary）的下发。
- **自动退出**：若 Hub 进程意外退出（TCP 断开），后端应自动停止 TShark 进程并清理临时文件。

## 5. 预期性能指标
- **吞吐量**：支持单路 50Mbps 以上流量实时监控。
- **资源占用**：Hub 进程内存始终保持在 150MB 以下，CPU 占用 < 5%。
- **响应速度**：点击报文后，详情展示延迟应 < 50ms。

---
*编制：RTSP-Analyzer 架构重构组*
*日期：2026-04-25*
