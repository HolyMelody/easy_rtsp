# RTSP-Analyzer 专家模式全局架构设计规范 (Global Architecture Master Plan)

## 1. 架构总览 (System Vision)
本项目采用 **“双进程隔离、按需计算、跨进程联动”** 的现代化架构，旨在将传统繁重的网络协议分析工具改造为高性能、交互流畅的工业级分析平台。

### 1.1 核心分层设计
*   **探针端 (Probe - Backend)**：高性能、静默、硬核。基于 C++/Qt，负责 Npcap 抓包、TShark 解析、协议状态机、数据降维与磁盘持久化。
*   **中心端 (Hub - Frontend)**：高响应、美观、智能。负责 UI 渲染、图表绘制、视频预览（可选）及用户交互。
*   **通信桥梁 (The Bridge)**：基于 TCP Loopback 的自定义二进制协议。

---

## 2. 后端核心架构组件 (Backend Infrastructure)

### 2.1 捕获与解析引擎 (Capture & Parse Engine)
*   **动态过滤**：根据前端下发的 `rtsp_url`，实时应用 BPF (Berkeley Packet Filter) 过滤非目标流量。
*   **TShark 集成**：通过 `TSharkProcess` 异步读取标准输出，解析原始报文。
*   **交织模式处理器**：独立实现 TCP Interleaved ($ Header) 解帧器，确保在 TCP 传输模式下也能精准剥离 RTP/RTCP 包。

### 2.2 数据处理中心 (Data Processing Center)
*   **降维摘要器 (Summarizer)**：将原始报文聚合为 1Hz 的 QoS 指标（PPS, BPS, 丢包率）。
*   **协议实验室 (Protocol Lab)**：
    *   **RTCP 计算引擎**：实时计算 RTT、抖动、音视频同步偏移。
    *   **NALU 追踪器**：识别 I/P 帧及 SPS/PPS 关键序列。
*   **会话状态机 (Session State Machine)**：追踪 RTSP 交互完整生命周期，识别时序异常。

### 2.3 存储管理系统 (Storage & Retrieval)
*   **分卷持久化 (Rolling Storage)**：支持大规模抓包数据的分文件存储，防止单文件过大。
*   **双级索引机制**：
    *   **L1 (Memory)**：最近 10,000 条报文摘要常驻内存，确保极速滚动。
    *   **L2 (mmap)**：历史报文通过内存映射文件索引，实现毫秒级随机访问。

---

## 3. 联动协议规范 (Inter-Process Communication)

### 3.1 传输层定义
*   **方式**：TCP 127.0.0.1:9999
*   **包头格式**：`[4 Bytes: Magic Num] [4 Bytes: Total Length] [4 Bytes: Message Type] [Payload]`

### 3.2 核心指令集
*   **Hub -> Probe**：`START_CAPTURE(URL)`, `STOP_CAPTURE`, `GET_DETAIL(ID)`, `SET_FILTER(BPF)`
*   **Probe -> Hub**：`PROBE_SUMMARY` (1Hz), `PACKET_INDEX` (High Freq), `PACKET_DETAIL` (On-Demand), `ANOMALY_EVENT`

---

## 4. 关键交互流程设计 (Key Workflows)

### 4.1 开启专家模式流程
1.  用户切换至“专家看板” Tab。
2.  Hub 发送 `GET_ADAPTERS` 指令。
3.  Probe 返回网卡列表 -> 用户选择 -> 发送 `START_CAPTURE`。
4.  Probe 启动 Npcap 和 TShark，开始推送 `PROBE_SUMMARY`。

### 4.2 报文溯源流程
1.  用户在 Hub 的百万行表格中点击第 500,000 行。
2.  Hub 发送 `GET_DETAIL(500000)`。
3.  Probe 定位到磁盘文件偏移，读取 JSON，发送 `PACKET_DETAIL`。
4.  Hub 弹出详情面板，显示格式化后的协议树。

---

## 5. 性能与可靠性约束 (SLA)
*   **响应延时**：跨进程请求响应时间 < 50ms。
*   **内存控制**：Hub 内存占用必须恒定，不受抓包时长影响；Probe 内存通过 Rolling Buffer 自动回收。
*   **鲁棒性**：Hub 退出时，Probe 必须自动清理临时文件并关闭子进程（TShark）。

---
*编制：RTSP-Analyzer 架构重构组*
*审核：项目专家组*
*日期：2026-04-25*
