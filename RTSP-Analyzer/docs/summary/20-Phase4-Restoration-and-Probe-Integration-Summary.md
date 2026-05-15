# Phase 4 恢复与探针联动集成总结 (2026-04-25)

## 1. 任务背景
在 Phase 4 重构过程中发生了 UI 退化事故，需要恢复 commit `6801c50` 的稳定状态（不含专家模式），并在此基础上集成 NativeFlowWidget 及 Probe（探针）联动管理功能。

## 2. 遇到的问题及尝试的方法

### 问题 A：信令记录/序列图方向及方法缺失
*   **现象**：PLAY 之后的消息（如 Keep-alive 的 GET_PARAMETER）显示为空白，没有方向（C->S/S->C）和方法名。
*   **尝试 1**：调整 `RTSPHeaderParser` 解析逻辑。无效，因为原始日志行未能进入解析器。
*   **根因分析**：FFmpeg 的部分日志（特别是 Keep-alive）不带 `Sending:` 或 `Incoming:` 前缀。原逻辑只依赖这些前缀来触发消息组装。
*   **正确方法**：
    1.  修改 `RTSPAnalyzerThread` 消息组装逻辑，增加对“裸行”（Bare Lines）的识别，通过匹配 RTSP 方法关键字（OPTIONS, GET_PARAMETER 等）或 `RTSP/` 响应头来强制启动组装。
    2.  针对部分 FFmpeg 版本完全不打印请求行的情况，增加“孤立 Header（CSeq/Session）”检测，并自动合成虚拟请求行以确保上下文完整。

### 问题 B：探针联动 UI 文字重叠与缺失
*   **现象**：新添加的探针控制台 tab 中，状态标签、按钮和标题发生重叠，且饼图（饼图）缺失。
*   **尝试 1**：在同一个 QHBoxLayout 中挤入所有组件。导致在小窗口下发生重叠。
*   **正确方法**：
    1.  **UI 布局重构**：将 Header 改为两行布局（第一行标题+状态，第二行操作按钮），并为按钮和状态标签设置固定宽度（`setFixedWidth`）。
    2.  **自定义组件**：新建 `ProtocolPieWidget` 类，使用 `QPainter` 绘制甜甜圈图（Donut Chart）并添加自动百分比图例。

### 问题 C：表格选中态“透明”/看不见
*   **现象**：NALU 泳道图和信令表在选中行时，部分单元格（如带有颜色的文字）在蓝色背景下看不见，或者背景呈现透明色（交替行颜色干扰）。
*   **尝试 1**：使用 `setStyleSheet` 设置 `::item:selected` 背景色。部分生效，但带颜色的文字依然被覆盖。
*   **根因分析**：
    1.  `QTableWidgetItem::setForeground()` 的优先级高于 Stylesheet 选中态文字颜色。
    2.  `setAlternatingRowColors(true)` 的交替背景规则与选中态背景冲突。
*   **正确方法**：
    1.  **移除硬编码颜色**：移除所有 `setForeground()` 调用，将颜色提示存储在 `Qt::UserRole` 中。
    2.  **自定义委托**：实现 `ColorHintDelegate`，在 `paint` 函数中判断：选中时强制使用白色文字+深蓝背景；未选中时才应用 `UserRole` 的逻辑颜色。
    3.  **强化 CSS 规则**：在样式表中同时设置 `::item:selected` 和 `::item:selected:alternate`，确保交替行下选中背景依然是深蓝色（#0078D4）。

### 问题 D：NALU 泳道图无法全选/按行复制
*   **现象**：之前功能正常的 NALU 表格突然无法按行选中，且 Ctrl+C 无效。
*   **根因分析**：重构过程中遗漏了 `setSelectionBehavior(SelectRows)`、`setSelectionMode(ExtendedSelection)` 以及事件过滤器 `installEventFilter(this)` 的安装。
*   **正确方法**：补齐表格配置，并重构 `eventFilter` 使其泛化支持多个 QTableWidget 实例。

## 3. 当前状态总结
1.  **UI 稳定性**：事故退化已完全修复，CSS 样式及布局比例恢复正常。
2.  **功能集成**：
    *   **NativeFlowWidget**：原生序列图渲染已上线。
    *   **探针联动**：L1 监控摘要（PPS/码率/丢包/抖动）及协议分布饼图展示正常。
    *   **Keep-alive 追踪**：信令解析器现在能完美捕获并显示 FFmpeg 的所有保活包。
3.  **代码质量**：通过 Delegate 和 Palette 解决了长期困扰的表格选中态视觉问题。

---
*记录人：Cascade (AI Assistant)*
*日期：2026-04-25*
