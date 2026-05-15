# RTSP-Analyzer 专家模式重构与架构恢复方案 (2026-04-25)

## 1. 任务概述
根据《前端 UI 进程瘦身与重构指令》，本项目将原有的“专家模式”重构为**“深度诊断中心 (Deep Diagnosis Center)”**。重构的核心目标是将繁重的协议解析任务下放到后端的 Probe 进程，通过轻量级二进制协议实现前后端解耦。

## 2. 架构演进：从“专家”到“联动诊断”

### 2.1 旧架构 (退化前)
- **模式**：本地 TShark 解析模式。
- **缺点**：前端进程启动 TShark，实时解析成千上万的 JSON 数据。
- **后果**：在大流量场景下导致 UI 线程阻塞、内存溢出，最终在重构中由于稳定性差被移除。

### 2.2 新架构 (深度诊断中心)
- **后端 (Probe)**：承担所有抓包、过滤及多层协议解析工作。
- **前端 (Hub)**：仅作为展示终端。
    - **轻量级推送**：接收 `Type 101 (PACKET_INDEX)`，仅包含序号、时间、IP、协议、长度、简述。
    - **虚拟化表格**：前端 UI 仅存储索引，支持万级 PPS 的滚动而不卡顿。
    - **异步拉取详情**：仅在用户点击具体行时，发送 `Type 3 (GET_DETAIL)` 请求，后端返回指定包的完整协议树（JSON）。

## 3. UI 恢复与重命名方案

## 3. 详细 UI 交互设计 (Interaction Details)

### 3.1 深度诊断中心 (Deep Diagnosis Center) 布局
- **多级分栏结构**：采用 `QSplitter` 嵌套布局。
    - **上层 (60% 高度)**：**实时报文流水 (Packet Stream)**
        - 基于 `QAbstractTableModel` 的虚拟化实现。
        - 仅显示：`No.`、`Time`、`Source`、`Destination`、`Protocol`、`Length`、`Info`。
        - **着色规则**：RTSP (蓝色), RTP (绿色), RTCP (橙色), Error (红色)。
    - **下层 (40% 高度)**：左右分栏。
        - **左侧 (50% 宽度)**：**协议解析树 (Protocol Tree)**
            - `QTreeView` 结构，支持层级折叠。
            - 包含节点：Frame -> Ethernet -> IP -> UDP -> RTP -> NALU Header。
        - **右侧 (50% 宽度)**：**十六进制原始数据 (Hex View)**
            - 标准的三栏式显示（偏移量 | 16进制 | ASCII 字符）。

### 3.2 深度交互流程 (Critical Path)
1. **订阅模式**：
   - 前端启动时发送 `Type 10 (SUBSCRIBE_DIAGNOSIS)`。
   - 后端 Probe 以流式推送 `Type 101` 报文头，前端以 **Circular Buffer (循环缓冲区)** 模式存储最近 1,000,000 条记录。
2. **点选溯源 (Click-to-Fetch)**：
   - 用户点击表格行 -> 触发 `selectionChanged` -> 发送 `Type 3 (GET_DETAIL, frame_id)`。
   - 后端响应 `Type 102 (PACKET_DETAIL, JSON)`。
   - 前端快速解析 JSON 并通过 `QStandardItemModel` 渲染解析树，同步定位 Hex 视图中的字节区间。

## 4. 后端联动协议增强 (Protocol Extension)
严格执行 `Probe-Hub-Linkage-Proposal.md` 协议，并增加以下字段：
- **Type 101 (PACKET_INDEX)** 结构增强：
  - `quint64 frame_id`
  - `double rel_time`
  - `quint8 proto_type` (1:RTSP, 2:RTP, 3:RTCP, 0:Other)
  - `quint16 payload_len`
- **Type 3 (GET_DETAIL)** 请求/响应：
  - 前端请求：`frame_id`
  - 后端响应：
    - `protocol_tree`: 结构化 JSON 字符串。
    - `raw_data`: Base64 编码或二进制流。

  - **Type 110 (MEDIA_INFO)**（可选）
    - 用于推送编码画像信息（如 SPS/PPS 提取的宽高、Profile 等），避免与 `Type 102` 语义冲突。

## 5. 性能保障技术 (Performance Engineering)
1. **Zero-Copy List**: UI 列表仅持有 `std::deque<PacketSummary>`，使用 `Qt::ItemDataRole` 动态格式化。
2. **Batch Update**: 推送数据不再逐条插入，而是采用 `QTimer` 以 30Hz 频率批量刷新视图区域。
3. **Lazy Parsing**: 仅在用户点击时才对该包的 JSON 协议树进行完全解析和渲染。

## 6. 验收目标
- **流畅度**：10k PPS 场景下拖动滚动条无卡顿。
- **内存控制**：百万级包索引常驻内存不超过 200MB。
- **响应速度**：点击包到显示完整协议树时间 < 30ms。

---
*编制：Cascade (AI Assistant)*
*日期：2026-04-25*
