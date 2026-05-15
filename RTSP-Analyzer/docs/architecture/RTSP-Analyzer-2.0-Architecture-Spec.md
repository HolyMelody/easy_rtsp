# RTSP-Analyzer 2.0 联动架构设计规范 (Probe-Hub Architecture)

## 1. 总体设计原则
为了应对高频、高吞吐的流媒体分析场景，系统采用 **“前轻后重，按需拉取”** 的分体式架构。

### 1.1 核心角色定义
- **Frontend (Hub)**: 基于 Qt 6 开发。负责视频渲染、QoS 实时仪表盘、信令时序图绘制、以及专家数据的交互呈现。
- **Backend (Probe)**: 基于 Npcap/TShark 开发的独立进程。负责高性能报文截获、全量协议解析、历史数据持久化（mmap + 磁盘分卷）。

## 2. 三级数据交换模型 (Data Exchange Levels)
这是解决 UI 性能瓶颈的核心机制：

| 数据级别 | 发送频率 | 传输内容 (Payload) | 前端用途 |
| :--- | :--- | :--- | :--- |
| **L1: Summary** | 1 Hz | 聚合统计 (PPS, BPS, Jitter, Loss) | 实时更新仪表盘与 QoS 曲线，负载极低。 |
| **L2: Index** | 实时推送 | 报文摘要 (Frame#, Timestamp, Protocol, Summary) | 填充虚拟化表格。每条索引约 100 字节。 |
| **L3: Detail** | 按需查询 | 完整解析 JSON (TShark 原始数据) | 用户点击/双击特定行时，由后端即时检索并回传。 |

## 3. 通信与交互逻辑 (Inter-Process Communication)

### 3.1 传输基建
- **底层通道**：TCP Loopback (127.0.0.1:9999)。
- **序列化**：二进制帧封装（4字节长度 + 4字节类型 + 载荷）。
- **生命周期**：
  - Hub 启动时自动扫描 Probe 端口。
  - Hub 退出时下发指令告知 Probe 停止采集。
  - Probe 断连后 Hub 进入“静默监听”模式并尝试自动重连。

### 3.2 专家联动工作流 (Expert Linkage Workflow)
1. **指令下发**：Hub 向 Probe 下发 `START_CAPTURE(url)`。
2. **静默解析**：Probe 开启 Npcap 过滤，解析后的原始详情写入本地 mmap 缓存，不发给前端。
3. **摘要同步**：Probe 每秒同步 L1 数据给 Hub，更新评分引擎。
4. **占位加载**：Probe 实时同步 L2 索引给 Hub，Hub 的虚拟化表格增加行，但不创建 UI Item。
5. **深度钻取**：用户双击 Hub 表格行 -> 请求 L3 详情 -> Probe 从缓存/磁盘读取 -> 弹出详情对话框。

## 4. 前端 (Hub) UI 架构升级
- **虚拟化列表**：废弃 `QTableWidget`，采用 `QTableView` + `QAbstractTableModel`，支持百万行级数据的顺滑滚动。
- **原生绘图**：序列图、GOP 图表全面回归 `QPainter` 原生绘制，确保 60FPS 的操作响应。

---
*文档版本：v2.0*
*更新日期：2026-04-25*
