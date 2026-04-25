# 深度诊断中心 (Deep Diagnosis Center) 落地行动方案

## 1. 基础通信与协议增强 (Infrastructure)
- [ ] **[P0] 协议枚举定义**：在 `ProbeProtocol.proto` 或 `Types.h` 中完善 Type 定义。
    - `Type 10`: SUBSCRIBE_DIAGNOSIS (订阅)
    - `Type 101`: PACKET_INDEX (报文索引)
    - `Type 102`: PACKET_DETAIL (报文详情)
    - `Type 110`: MEDIA_INFO (媒体画像)
- [ ] **[P0] ProbeClient 逻辑升级**：
    - 实现 `sendSubscribeDiagnosis()` 发送 Type 10 指令。
    - 在 `onReadyRead` 中增加 Type 110 处理逻辑。
    - 确保 `PacketSummary` 结构与规范中的 `Type 101` 字段对齐（frame_id, rel_time, proto_type, payload_len）。

## 2. 高性能数据层建设 (Data Layer)
- [ ] **[P1] 实现 Circular Buffer 存储器**：
    - 创建 `PacketIndexManager` 类，内部使用 `std::deque<PacketSummary>` 或 `fixed_capacity_vector`。
    - 设置 1,000,000 条记录的硬上限，支持高效的头删尾插。
- [ ] **[P1] 开发 Virtual Table Model**：
    - 基于 `QAbstractTableModel` 实现 `ExpertTableModel`。
    - 实现 `data()` 函数，根据 `proto_type` 进行实时单元格着色（RTSP-蓝, RTP-绿等）。
    - 确保 `rowCount()` 直接映射到后端推送的索引总量。

## 3. UI 框架恢复与重构 (UI Framework)

-   ** 可以参考git提交 之前的专家模式 加快开发进度 **
- [ ] **[P1] 深度诊断 Tab 集成**：
    - 在 `RTSPAnalysisPage` 中新增 `setupDeepDiagnosisArea()`。
    - 使用 `QSplitter` 实现上（列表）下（详情+Hex）的三栏式布局。
- [ ] **[P1] 协议树视图实现**：
    - 使用 `QTreeView` 承载 `QStandardItemModel`。
    - 实现 JSON 字符串到树形结构的快速解析映射器。
- [ ] **[P2] 十六进制查看器集成**：
    - 引入或实现一个标准三栏 HexViewer 组件。
    - 实现点击列表 -> 请求详情 -> 同步刷新 Hex 视图的联动。

## 4. 性能优化 (Performance Engineering)
- [ ] **[P1] Batch Update 机制**：
    - 在 `ExpertTableModel` 中引入 30Hz 定时器。
    - 将接收到的 Type 101 数据先放入暂存队列，由定时器统一触发 `beginInsertRows`。
- [ ] **[P2] Lazy Parsing 策略**：
    - 仅在点击信号触发时执行 `Type 3` 请求和 JSON 解析。

## 5. 验收与调试 (Verification)
- [ ] **压力测试**：模拟 10,000 PPS 持续推送，观察前端内存占用（目标 < 200MB）及 UI 响应。
- [ ] **交互测试**：验证点击包索引后，详情树与 Hex 视图的同步加载速度（目标 < 30ms）。

---
*编制：Cascade (AI Assistant)*
*参考文档：@/docs/architecture/06-Deep-Diagnosis-Center-Spec.md*
*日期：2026-04-25*
