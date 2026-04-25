---
description: 记录当前系统的回归 Bug 分析及基于 Model/View 的彻底重构提议
---

# 16-Bug-Report-and-Refactoring-Proposal

## 1. 现状问题记录 (Bug Report)

近期在解决 UI 卡顿和修复编译错误后，系统出现了多个严重的功能回归和性能瓶颈。

### 1.1 信令记录缺失状态码 (Signaling Records missing StatusCode)
- **现象**：信令记录表中能看到请求和方向，但状态码、延迟等关键数据为空。
- **根本原因**：
    - **重组逻辑脆弱**：依赖 `\r\n\r\n` 作为消息结束符，但 FFmpeg 日志（AV_LOG_TRACE）输出并不严格遵守此格式。
    - **首行匹配失败**：FFmpeg 日志行中可能包含 `[rtsp @ 0x...]` 等前缀，导致 `RTSPHeaderParser` 无法识别响应的首行。
    - **碎片化**：RTSP 响应被拆分为多行日志，重组逻辑无法稳健地跨行提取关键字段。

### 1.2 专家模式“冻结视图”失效 (Expert Mode Freeze View Failed)
- **现象**：勾选“冻结视图”后，表格依然在持续刷新。
- **根本原因**：
    - **节流路径绕过**：为了性能引入的 `onTsharkPacketsBatchReceived` 路径没有彻底阻断数据流。
    - **统计逻辑干扰**：后台统计逻辑与 UI 渲染逻辑耦合，导致更新信号始终在发出。

### 1.3 高频数据导致的系统卡顿与崩溃 (Extreme Lag and Crash)
- **现象**：运行一段时间后，程序响应极慢，甚至闪退。
- **根本原因**：
    - **QTableWidget 性能极限**：每秒处理成百上千个 RTP over TCP 交织包时，`insertRow` 和 `new QTableWidgetItem` 的开销巨大。
    - **主线程阻塞**：UI 线程被海量小操作淹没，无法响应鼠标点击或窗口重绘。
    - **内存暴涨**：`TSharkProcess` 的节流队列可能在数据产出极快时无限增长。

### 1.4 数据拼接错误 (Data Corruption in Expert Mode)
- **现象**：Info 列出现 `1214 bytesInterleaved channel...` 等异常拼接字符串。
- **根本原因**：
    - `TSharkParserWorker` 在处理流式 JSON (EK 格式) 时，对断行（chunking）的处理存在逻辑漏洞，导致不同数据包的字段发生了物理拼接。

---

## 2. 彻底重构方案 (Refactoring Proposal)

为了彻底解决上述问题，建议放弃“缝补式”修复，执行 Phase 4 深度重构。

### 2.1 引入 Model/View 架构 (Core Optimization)
- **核心组件**：实现 `PacketTableModel` (继承自 `QAbstractTableModel`)。
- **优势**：
    - **内存按需分配**：数据存储在 `std::vector` 中，UI 只渲染当前屏幕可见的行。
    - **零单元格对象开销**：消除数万个 `QTableWidgetItem` 对象的创建和销毁。
    - **解耦**：数据更新只需调用 `beginResetModel()` 或 `dataChanged()`。

### 2.2 数据源分流与过滤 (Data Reduction)
- **协议过滤**：在 `TSharkParserWorker` 层面引入过滤器，默认对 `Interleaved channel` 数据包进行“仅计数、不存储、不显示”的处理。
- **频率限制**：在 Model 层面控制更新信号的发出频率，确保 UI 刷新率不超过 20FPS。

### 2.3 信令解析升级 (Signaling Robustness)
- **行级解析器**：放弃 Buffer 重组模式。
- **正则表达式/关键词匹配**：直接在每一行日志中寻找 `RTSP/1.0 [Code]` 或 `METHOD ... RTSP/1.0`。
- **无状态匹配**：即使日志乱序，也能通过 CSeq 关联请求和响应，不再依赖连续的日志流。

### 2.4 健壮的流式 JSON 解析
- **严格分帧**：使用更健壮的算法（如括号计数或严格的 `\n` 分隔）来切分 TShark 的 EK 输出，确保不会发生跨包拼接。

---

## 3. 结论
目前的“修补”无法支撑实时高频 RTSP 流分析的性能要求。通过 Model/View 重构和数据分流，预计可降低 80% 以上的 CPU 占用，并彻底消除界面冻结和闪退问题。
