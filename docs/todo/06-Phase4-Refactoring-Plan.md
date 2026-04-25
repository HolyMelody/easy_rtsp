# Phase 4: 架构解耦与“止血”重构执行计划

## 1. 目标 (Objectives)
*   **清理冗余**：彻底移除当前客户端中导致卡死的“专家模式”旧代码和 UI 控件。
*   **性能恢复**：消除 UI 线程的信号轰炸，恢复界面的流畅度。
*   **预留接口**：为未来的 `Expert-Probe` 后端预留数据联动接口（Hooks）。
*   **功能恢复**：修复信令记录（状态码缺失）和数据拼接错误，确保评估和可视化功能正常。

## 2. 待办任务清单 (Todo List)

### 2.1 UI 层精简与重构
- [ ] **移除专家模式 Tab**：在 `RTSPAnalysisPage::setupAnalysisArea` 中删掉“专家模式”标签页。
- [ ] **清理变量与控件**：移除 `m_expertPacketTable`, `m_expertAnalysisWidget` 等相关 UI 指针。
- [ ] **移除旧节流器**：删除 `m_throttleTimer` 和 `m_throttleQueue` 相关逻辑。
- [ ] **优化 QCustomPlot**：将 `replot()` 调用改为合并更新，防止高频重绘卡顿。

### 2.2 逻辑层止血
- [ ] **简化 TShark 通信**：
    - 移除 `TSharkProcess::packetReceived` 信号，不再向 UI 发送逐包详情。
    - 仅保留用于统计的汇总信号（如 `statisticsUpdated`）。
- [ ] **修复 EK 分帧逻辑**：重写 `TSharkParserWorker::processData`，引入稳健的 JSON 边界检测（解决 Bug 1.4）。
- [ ] **修复信令记录**：在 `RTSPHeaderParser` 或日志解析层支持带前缀的 RTSP 首行识别（解决 Bug 1.1）。

### 2.3 联动接口预留 (Hooks)
- [ ] **定义 `ILinkageProbe` 接口**：创建一个抽象类，定义未来接收后端摘要数据的标准方法。
- [ ] **预留数据结构**：
    ```cpp
    struct ProbeSummary {
        double pps;
        double bitrate;
        QMap<QString, double> protocolDist;
        // ... 其他评分所需指标
    };
    ```
- [ ] **改造评分引擎**：让 `ComplianceScorer` 等组件支持从 `ProbeSummary` 中提取数据。

## 3. 风险控制
*   **备份确认**：用户已手动备份，可进行破坏性删除。
*   **分步验证**：每删除一个模块，验证一次评分图表是否正常显示。

## 4. 后续步骤
1. 完成本项目（Hub）的精简。
2. 启动新项目（Probe）的开发，实现高性能抓包与数据推送。

# Phase 4 深度架构重构计划 (RTSP-Analyzer 2.0)

## 1. 核心目标
彻底解决主程序在处理大规模高频数据时的 UI 阻塞问题，通过“物理隔离”与“原生化”手段，将 RTSP-Analyzer 从一个简单的原型工具提升为工业级分析平台。

## 2. 核心架构：探针-中心 (Probe-Hub) 模式
将重负载的流量处理逻辑从 UI 进程中剥离，形成双进程架构。

### 2.1 RTSP-Expert-Probe (独立探针进程)
- **职责**：实时抓包 (Npcap)、协议解析 (TShark/Custom)、原始报文存储 (mmap)。
- **存储**：采用环形缓冲区存储最近 10w 条报文索引，海量数据持久化至本地临时文件。
- **通信**：通过 Local TCP/Unix Socket 与主程序通信，仅按需发送摘要。

### 2.2 RTSP-Analysis-Hub (主程序进程)
- **职责**：QoS 仪表盘展示、信令逻辑分析、视频渲染、探针状态管理。
- **重构点**：将“专家模式”重定义为“探针联动控制台”，实现跨进程数据钻取。

## 3. 专项重构模块

### 3.1 序列图 (Sequence Diagram) 原生化
- **现状**：基于 WebEngine + Mermaid.js。高频信令下渲染开销巨大，内存占用高。
- **重构方案**：
    - 移除 `QtWebEngine` 模块。
    - 开发基于 `QPainter` 或 `QGraphicsView` 的原生 `FlowGraphWidget`。
    - **性能预期**：渲染延迟从 500ms+ 降低至 1ms 以内，内存占用从 200MB 降至 <1MB。

### 3.2 专家数据渲染：虚拟化列表 (Virtual Table)
- **现状**：`QTableWidget` 预创建所有 Item，1w 行即导致死机。
- **重构方案**：
    - 使用 `QTableView` + 自定义 `QAbstractTableModel`。
    - **Lazy Loading**：仅在表格滚动到对应行时，才向探针进程请求详细 JSON。

### 3.3 QoS 图表：GPU 加速与数据采样
- **现状**：`QCustomPlot` 纯 CPU 绘图，多路分析时 CPU 占用高。
- **重构方案**：
    - 开启 `QCustomPlot` 的 OpenGL 渲染后端。
    - 引入“指数加权移动平均 (EWMA)”算法，对高频抖动数据进行前端预采样，降低绘图点数。

### 3.4 视频渲染：解除 UI 依赖
- **现状**：解码与显示在某些情况下会竞争主线程锁。
- **重构方案**：
    - 进一步强化视频解码线程的独立性，确保渲染帧丢弃机制，防止解码积压导致 UI 假死。

## 4. 实施阶段 (Timeline)

### Phase 4.1: 原生组件替换 (Week 1)
- [ ] 开发原生序列图组件 `NativeFlowWidget`。
- [ ] 移除项目中所有的 `QtWebEngine` 依赖。
- [ ] 优化 NALU 泳道图的批量更新频率。

### Phase 4.2: 探针通信基建 (Week 2)
- [ ] 定义 Protobuf 协议契约。
- [ ] 实现 `ProbeClient` 类，管理 Socket 连接与异步请求。
- [ ] 完善“探针联动”页面的状态机（连接、重连、心跳）。

### Phase 4.3: 数据流虚拟化 (Week 3)
- [ ] 将信令表、NALU 表全面切换为 `Model/View` 架构。
- [ ] 实现“按需加载”逻辑：点击行 -> 向探针请求 -> 弹出详情。

### Phase 4.4: 性能压测与发布 (Week 4)
- [ ] 模拟 10,000 PPS 持续抓包测试。
- [ ] 模拟 16 路 RTSP 并行分析测试。
- [ ] 完成针对 Windows 环境的最终打包优化。

---
*文档更新日期：2026-04-25*
*状态：执行中*
*   **备份确认**：用户已手动备份，可进行破坏性删除。
*   **分步验证**：每删除一个模块，验证一次评分图表是否正常显示。

## 4. 后续步骤
1. 完成本项目（Hub）的精简。
2. 启动新项目（Probe）的开发，实现高性能抓包与数据推送。
