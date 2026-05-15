# RTSP-Analyzer 2.0 执行方案 (Execution Roadmap)

## Phase 1: 主程序精简与基建 (Hub Thinning & Infrastructure) - [进行中]
**目标**：移除重量级依赖，建立与后端的通信链路。

- [x] **1.1 序列图原生化**：移除 WebEngine，实现基于 QPainter 的 `NativeFlowWidget`。
- [x] **1.2 通信基建建立**：实现 `ProbeClient` 异步 Socket 通讯类，定义三级数据交换协议。
- [ ] **1.3 环境探测迁移**：将 Npcap 和 TShark 的存在性检测完全交由 Probe 处理，Hub 仅显示 Probe 返回的状态。

## Phase 2: 大数据虚拟化呈现 (Big Data Virtualization)
**目标**：支撑百万级报文的实时显示，不造成 UI 卡顿。

- [ ] **2.1 开发 `ExpertTableModel`**：基于 `QAbstractTableModel` 实现虚拟列表，仅存储 L2 级摘要索引。
- [ ] **2.2 表格视图升级**：将现有表格切换为 `QTableView`，开启交互优化（平滑滚动、隔行变色）。
- [ ] **2.3 按需钻取逻辑**：实现“双击行 -> 请求 L3 详情 -> 弹窗解析 JSON”的交互流程。

## Phase 3: 评分与监控引擎对接 (Real-time Analytics Bridge)
**目标**：利用后端 L1 摘要驱动前端核心算法。

- [ ] **3.1 摘要流对接**：将 `PROBE_SUMMARY` 接入现有 `ComplianceScorer` 和 `TransportHealthScorer`。
- [ ] **3.2 仪表盘刷新优化**：利用后端计算好的 Jitter 和 Loss 结果，直接刷新 QCustomPlot 曲线，移除 Hub 端重复计算。

## Phase 4: 探针联动管理完善 (Probe Management & UX)
**目标**：提升跨进程交互的健壮性。

- [ ] **4.1 自动启动与重连**：实现 Hub 启动时静默检查 Probe 状态，必要时自动尝试拉起后端进程。
- [ ] **4.2 诊断指令集扩展**：在“探针联动”页面支持更多复杂指令（如：清空缓存、导出原始 PCAP）。
- [ ] **4.3 发布打包优化**：配置两进程协同部署包，精简 DLL 依赖。

---
*文档更新日期：2026-04-25*
*状态：Phase 1 执行中*
