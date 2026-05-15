# 探针-中心联动架构与协议完整规格书 (Probe-Hub Linkage Specification)

## 1. 架构总览 (Architecture Overview)
为了彻底解决高频 RTSP 流分析中的 UI 卡顿与内存崩溃问题，本系统采用**“前线探针 (Probe) + 指挥中心 (Hub)”**的物理脱耦架构。

*   **数据平面 (Data Plane - Probe)**：专注于原始数据包的极致捕获、解析与降维。
*   **控制与视觉平面 (Control & View Plane - Hub)**：专注于评分逻辑、可视化渲染与专家交互。

## 2. 核心角色定义

### 2.1 专家探针 (RTSP-Expert-Probe)
*   **物理形态**：独立的后台 C++ 进程。
*   **核心技术栈**：Npcap, TShark Engine, Lock-free SPSC Queue, mmap (Memory-mapped files)。
*   **关键职责**：
    *   **暴力解析**：在独立进程空间内消化 TShark 的 EK JSON 输出。
    *   **持久化索引**：将逐包细节（Raw JSON）写入磁盘映射文件，内存仅保留索引。
    *   **实时降维**：将每秒数千个 RTP 包聚合为 1 条“流健康快照”。
    *   **Socket 服务**：维护一个本地高性能通讯端口（Local TCP/IPC）。

### 2.2 可视化中心 (RTSP-Analysis-Hub)
*   **物理形态**：现有的 Qt 客户端。
*   **核心工作模式**：
    *   **静默接收**：默认仅接收探针发送的“降维快照”。
    *   **虚拟视图**：基于 `QTableView`，仅在用户滚动到特定行时，向探针请求该行的“详情数据”。
    *   **评分引擎**：根据探针回传的统计摘要（Packet Loss, Jitter, Protocol Distribution）执行高层业务评分。

## 3. 联动协议设计 (Communication Protocol)

### 3.1 传输层与序列化
*   **传输层**：Local TCP Loopback (127.0.0.1:端口) 或 Windows 命名管道。
*   **序列化**：**Google Protocol Buffers (Protobuf)**。
    *   *选择理由*：比 JSON 快 20-50 倍，二进制紧凑，跨语言支持。

### 3.2 消息类型定义 (Message Definitions)

#### A. 实时摘要消息 (StreamSummary) - [探针 -> 中心, 1Hz]
包含该秒内所有流的统计结果：
*   `pps` (Packets Per Second)
*   `bps` (Bits Per Second)
*   `protocol_dist` (Map: RTP/RTCP/RTSP/Other 的占比)
*   `qos_metrics` (平均抖动, 丢包率, RTT)
*   `gop_summary` (当前 GOP 结构, IDR 间隔)

#### B. 专家包索引 (PacketIndexBatch) - [探针 -> 中心, 按需/批量]
用于填充专家模式表格：
*   `frame_number`, `timestamp`, `src_ip`, `dst_ip`, `protocol`, `info_summary`
*   *注意*：这里不传完整的解析细节，只传列表展示需要的短字段。

#### C. 数据钻取请求 (DataDrillRequest) - [中心 -> 探针, 交互驱动]
*   当用户点击表格某一行时触发。
*   请求内容：`frame_number`。
*   响应内容：完整的原始 JSON 解析树内容。

#### D. 异常警告 (AnomalyEvent) - [探针 -> 中心, 瞬时]
*   当检测到严重丢包、CSeq 不连续、或非法信令时立即推送。

## 4. 关键交互时序 (Sequence Diagrams)

### 4.1 监控循环 (Monitoring Loop)
1.  **Probe**：解析 TShark 流量 -> 写入 mmap 文件 -> 更新内部统计计数器。
2.  **Probe (每隔 1s)**：构造 `StreamSummary` Protobuf 消息 -> 发送至 Hub。
3.  **Hub**：解析摘要 -> 直接更新 QCustomPlot 曲线与评分仪表盘（UI 负载极低）。

### 4.2 细节查询 (Packet Detail Inspection)
1.  **User**：在 Hub 的专家表中点击第 1024 行。
2.  **Hub**：发送 `DataDrillRequest(frame_number=1024)`。
3.  **Probe**：根据 mmap 索引瞬间定位磁盘偏移量 -> 读取原始 JSON -> 发送响应。
4.  **Hub**：将 JSON 文本渲染进详情树（Detail Tree）。

## 5. 性能目标 (Performance Targets)

*   **UI 帧率**：始终稳定在 **60 FPS**，无视网络流量。
*   **探针吞吐量**：支持单机 **100,000+ PPS**（Packets Per Second）的实时解析。
*   **内存占用**：Hub 内存占用应恒定在 **200MB** 以内；Probe 内存占用随索引线性增长（1亿个包索引约占用 1.2GB 内存）。
*   **响应延迟**：点击包详情后的渲染延迟小于 **5ms**。

## 6. 演进路线
1.  **第一步**：定义 `.proto` 文件并生成 C++ 代码。
2.  **第二步**：创建控制台项目 `RTSP-Expert-Probe`。
3.  **第三步**：在现有的 `RTSP-Analysis-Hub` 中集成 Socket 接收逻辑，并删除旧的、笨重的 `TSharkParserWorker` 对象管理逻辑。

---
*本规格书旨在指导 RTSP 分析系统向工业级高性能架构演进。*
