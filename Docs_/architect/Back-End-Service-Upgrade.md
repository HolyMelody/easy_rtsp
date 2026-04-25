# RTSP-Analyzer 后端 Probe 引擎服务化升级指令

**状态：紧急**
**目标：将后端从“离线报告生成器”转型为“高性能实时服务中心”，为前端专家模式提供算力支持。**

## 1. 核心问题
目前的后端仅支持静态 HTML 导出，缺乏实时推送能力，无法支撑前端专家模式的高并发请求。

## 2. 重构任务清单
- **[ ] 建立 TCP 协议服务器**：
    - 废弃基于 `QTcpSocket` 的简易 HTTP 逻辑。
    - 实现 `ProbeTcpServer` 类，支持多客户端长连接。
    - 严格实现二进制帧解析器（FrameParser），处理粘包/半包问题。帧格式：`TotalLength(uint32) | MsgType(uint32) | Payload(Binary)`。
- **[ ] 报文推送管线与内存管理**：
    - **零拷贝设计**：抓包原始数据到解析后的 JSON 转换需尽量减少内存拷贝。
    - **实时索引推送 (Type 101)**：每条 RTP/RTCP 仅推送摘要（FrameNo, TS, Proto, Length, Info），Payload 大小控制在 128 字节内。
    - **聚合监控指标 (Type 100)**：后台启动 1Hz 定时器，计算滑动窗口内的指标：PPS, Mbps, Jitter, Packet Loss, RTCSR/RR 统计。
- **[ ] 高性能磁盘索引数据库 (LSM-Tree 思路)**：
    - **写入**：采用 Append-only 模式，将 TShark 解析的原始完整 JSON 顺序写入二进制文件 (`.raw`)。
    - **索引**：同时在内存中维护 `FrameNo -> FileOffset` 的偏移映射表。
    - **查询 (Type 3)**：根据 `frame_number` 直接 `fseek` 到偏移量读取，实现 O(1) 复杂度的随机访问。
    - **清理**：实现环形存储逻辑，当数据量超过 2GB 或 100 万条时，自动覆盖旧数据。
- **[ ] 并发流控与背压 (Back-pressure)**：
    - **发送队列限制**：为每个连接维护一个带上限的 `QQueue<QByteArray>`。
    - **优先级降级**：当队列超过 1000 条时，主动停止发送 `Type 101` (Index)，仅保留 `Type 100` (Summary) 和 `Type 0` (Heartbeat)。
    - **多线程解耦**：抓包(Thread A) -> 解析(Thread Pool) -> 存储(Thread B) -> 发送(Thread C)。

## 3. 详细技术实现规格 (Technical Spec)
| 模块 | 推荐组件/技术 | 关键参数 |
| :--- | :--- | :--- |
| **网络库** | QtNetwork (QTcpServer/QTcpSocket) | 启用 `LowDelayOption`, `KeepAliveOption` |
| **存储** | 内存映射文件 (QFile::map) 或 RocksDB | 写入延迟应 < 1ms |
| **解析** | TShark -T ek (NDJSON格式) | 利用多核并行解析 NDJSON 文本 |
| **线程模型** | QThreadPool + 信号槽 (QueuedConnection) | 最大工作线程数 = CPU核心数 - 1 |

## 4. 验收指标 (KPI)
- **极速检索**：在 100 万条记录中检索单条详情耗时 < 10ms。
- **稳定性**：专家模式连续运行 24 小时，后端内存增长斜率趋近于 0。
- **吞吐量**：在 Windows 环境下，环回地址通信速率不低于 500Mbps。

---
*编制：重构组*
*日期：2026-04-25*
