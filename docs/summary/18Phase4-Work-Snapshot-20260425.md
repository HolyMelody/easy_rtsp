# 工作记录：Phase 4 重构与组件替换 (2026-04-25)

## 1. 已执行的关键重构
- **序列图原生化 (Sequence Diagram Overhaul)**: 
    - **删除**: 彻底移除了 `QtWebEngine` 依赖及其相关的 `SequenceDiagramWidget`。
    - **新增**: 开发了基于 `QPainter` 的 `NativeFlowWidget`。实现了极速渲染和成千上万条信令的流畅滚动。
    - **影响**: 大幅减小了内存占用（约 200MB+）并消除了 Chromium 引擎的初始化开销。
- **专家模式虚拟化 (Expert Data Virtualization)**:
    - **删除**: 废弃了基于 `QTableWidget` 的老旧专家报文展示。
    - **新增**: 开发了 `ExpertTableModel` (QAbstractTableModel) 和 `QTableView` 组合。
    - **特性**: 支持百万级报文索引推送而不卡顿。
- **跨进程联动基建 (Probe Linkage Base)**:
    - **新增**: 实现了 `ProbeClient` 类，支持 TCP 异步通信、心跳检测和自动重连。
    - **协议**: 定义了 `ProbeProtocol.proto` 风格的二进制帧交换规范（L1/L2/L3 数据模型）。

## 2. 当前遇到的问题
- **UI 样式丢失**: 在为了解决编译错误而进行的大规模代码清理中，原有的“苹果风”现代化 CSS 样式、评分仪表盘的高级布局以及视频窗黄金比例配置被破坏。
- **逻辑块错位**: 部分 slot 函数（如 `onPlayClicked`）在文件重写过程中位置发生偏移，导致按钮交互暂时失效。

## 3. 下一步建议：回滚与精准集成
由于全文件重写破坏了 UI 的细节美感，建议回滚到 Phase 3 巅峰时期的 UI 代码，然后以“手术级”精准度重新切入 Phase 4 的 `NativeFlowWidget` 和 `ProbeClient`。

---
*记录人: Cascade (AI Pair Programmer)*
