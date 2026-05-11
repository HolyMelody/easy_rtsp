# RTSP 信令记录与序列图优化策略

## 0. 历史问题与修复记录（2026-05-11）

### Bug-1: 终端控制台输出消失
- **现象**：运行 RTSPAnalyzer.exe 后无控制台窗口，`std::cout`/`fprintf` 输出不可见
- **根因**：`CMakeLists.txt` 的 `add_executable(RTSPAnalyzer WIN32 ...)` 中 `WIN32` 标志让程序以 GUI 子系统运行，Windows 不分配控制台
- **修复**：移除 `WIN32` 标志 → `add_executable(RTSPAnalyzer src/main.cpp resources/app_icon.qrc)`
- **文件**：`RTSP-Analyzer/CMakeLists.txt:93`
- **⚠️ 防护**：**永远不要加回 WIN32 标志**。如需隐藏控制台，应在 `main.cpp` 中用 `FreeConsole()` 条件控制

### Bug-2: 首页仪表盘"后端实时流"日志永远为空
- **现象**：首页仪表盘 → 探针联动控制 → "三位一体调试视图"右侧 `m_backendLogView` 始终显示 placeholder，无任何内容
- **根因**：`m_backendLogView` 在整个代码库中**从未被写入任何内容**。只有创建和样式设置，没有任何 `append`/`setText`/`insert` 调用
- **修复**：添加日志文件追踪器（`m_logFileTailer` QTimer），每 500ms 读取 `rtsp_analyzer_debug.log` 新内容写入 `m_backendLogView`
- **文件**：`RTSPAnalysisPage.h`（新增 `m_logFileTailer`/`m_logFilePos` 成员）、`RTSPAnalysisPage.cpp` 构造函数末尾
- **⚠️ 防护**：**任何新增的 UI 日志视图必须在创建后立即建立写入机制**，否则就是死 UI

### Bug-3: avformat_open_input 在 Windows 上无限挂起
- **现象**：点击"开始分析"后 UI 卡死，`avformat_open_input` 对不可达主机永远不返回（实测 >4 分钟）
- **根因**：Windows 上 FFmpeg 的 `interrupt_callback` 在 TCP `connect()` 系统调用期间**不会被调用**，导致超时机制完全失效。这是 Windows socket 的已知限制
- **修复**：用 `std::async` + `wait_for` 包装 `avformat_open_input`，实现硬超时（12s = 10s interrupt + 2s buffer）。超时后设置 `shouldStop=true` 强制中断
- **文件**：`RTSPPlayerController.cpp:453-499`
- **⚠️ 防护**：**不要依赖 FFmpeg interrupt callback 作为唯一的超时机制**，Windows 上不可靠。必须用外部超时（`std::async`/`std::future`）兜底

### Bug-4: rtsp_flags=prefer_tcp 覆盖显式传输模式
- **现象**：用户选择 UDP 传输时，实际仍走 TCP
- **根因**：`av_dict_set(&options, "rtsp_flags", "prefer_tcp", 0)` 无条件设置，覆盖了 `rtsp_transport` 选项
- **修复**：仅在 `transport` 为 null 或空字符串（auto 模式）时设置 `rtsp_flags=prefer_tcp`
- **⚠️ 防护**：**FFmpeg 选项设置必须尊重用户显式选择**，auto 模式的默认偏好不应覆盖显式指定

### Bug-5: RTSPAnalysisPage.cpp 大括号不匹配导致编译失败
- **现象**：HEAD 版本（f235e2a）编译报 `error C2601: 本地函数定义非法`、`error C1075: 大括号不匹配`
- **根因**：从 ac8ed8f 到 f235e2a 的提交引入了未匹配的 `{}`，导致后续所有函数定义被嵌套在错误的作用域中
- **修复**：回退 `RTSPAnalysisPage.cpp/h` 到 64ff9ac（最后一个能编译的版本），再叠加必要的最小改动
- **⚠️ 防护**：**每次提交前必须执行编译验证**。大括号不匹配是 C++ 最难定位的问题之一，CI 应包含编译检查

---

## 1. 现状痛点：信令"噪音"与信息孤岛
目前信令记录功能存在"只有 `GET_PARAMETER`"或"功能无用"的感官，主要原因如下：
- **心跳刷屏**：RTSP 播放期间高频的保活心跳掩盖了关键的建连握手。
- **关键阶段缺失**：由于启动时机或过滤逻辑问题，错过了 `DESCRIBE/SETUP/PLAY` 等核心信令。
- **缺乏异常关联**：信令仅作为文本存在，没有与底层的 RTP 丢包、延迟等性能指标联动。

## 2. 优化方案：从"记录"转向"诊断"

### A. 智能过滤机制 (Noise Reduction)
- **保活折叠**：默认隐藏内容为空（无 Body）的 `GET_PARAMETER` 和 `OPTIONS` 请求。
- **状态过滤**：提供开关，仅显示包含异常状态码（如 `4xx`, `5xx`）的信令交互。
- **关键帧标记**：在序列图中自动标记出流建立的三个核心节点：
  1. **握手开始** (`OPTIONS/DESCRIBE`)
  2. **媒体协商完成** (`SETUP`)
  3. **数据开始推送** (`PLAY` 后的首个 RTP 包)

### B. 序列图交互增强 (Visual Insight)
- **耗时可视化**：在序列图的线条旁标注请求响应的 RTT（往返耗时），一眼识别慢速响应。
- **异常高亮**：
  - **红色线条**：表示返回了错误状态码。
  - **黄色虚线**：表示超过 1s 未收到响应（怀疑超时）。
- **双向跳转**：点击序列图中的任何交互线段，底部的"专家报文列表"自动定位到该原始包。

### C. 业务联动逻辑 (Logic Linkage)
- **影子信号对齐**：将信令阶段与播放器内核的 `on_play` / `on_stop` 信号对齐。
- **断流根因分析**：如果发生断流，自动回溯最后 3 条信令。如果是 `TEARDOWN`，则是主动停止；如果是 `GET_PARAMETER` 失败，则是网络连接断开。

### D. 主页首页仪表盘：功能按需开启 (On-Demand Activation)
- **模块化控制面板**：在首页仪表盘增加"分析引擎控制"区域，以 Tab 或 Checkbox 形式列出可选模块：
    - **评估仪表盘** (默认启用)：核心 QvE/QoS 指标。
    - **信令分析与序列图** (可选)：捕获 RTSP 交互。
    - **专家报文列表** (可选)：实时解析原始包详情。
    - **性能监控曲线** (可选)：CPU/内存/网络带宽。
- **"一键启用"宏按钮**：
    - 提供 **[全量深度诊断]** 一键按钮，自动开启所有分析模块。
    - 提供 **[极简评估模式]** 按钮，一键关闭所有高负载的解析任务，仅保留评估仪表盘，适合性能压测。
- **默认策略**：系统初始化时默认仅勾选"评估仪表盘"，避免在大流量下因全量解析导致 UI 卡顿。

## 3. 实现路线图 (Roadmap)
1. **[Quick Win]** 修改 `PacketIndexManager` 的解析器，增加对重复心跳的抑制逻辑。
2. **[UI Update]** 在序列图界面增加"显示/隐藏心跳"过滤勾选框。
3. **[Feature]** 实现信令与报文列表的 `Selection-Linkage`（选择联动）。

## 4. 预期目标
将信令功能从"冗余的日志查看器"升级为**"RTSP 建连故障的首选定位工具"**。

## 5. 开发安全准则（防止新功能破坏已有功能）

### 5.1 编译守则
- **每次提交前必须编译通过**：`cmake --build . --config Debug --target RTSPAnalyzer`
- **大括号匹配**：修改 `RTSPAnalysisPage.cpp` 等大文件时，用 Python 脚本验证 `{}` 匹配（排除 `R"(...)"` 原始字符串）
- **增量修改**：优先用 `edit`/`multi_edit` 做最小改动，避免整文件重写引入大括号错误

### 5.2 FFmpeg 使用守则
- **双重超时**：`interrupt_callback` + `std::async::wait_for` 缺一不可，Windows 上 interrupt callback 不可靠
- **选项不覆盖**：`rtsp_flags`/`rtsp_transport` 等选项不得无条件设置，必须尊重用户显式选择
- **资源释放**：`avformat_open_input` 失败后必须 `av_dict_free`；硬超时后 `formatCtx` 可能不一致，置空跳过清理

### 5.3 UI 日志守则
- **写入即验证**：新增 `QTextEdit`/日志视图时，必须同步建立写入机制（信号连接或文件追踪），否则就是死 UI
- **日志防溢出**：日志 QTextEdit 必须限制 `blockCount`（建议 ≤2000），超出时删除旧内容
- **高频过滤**：`ProbeClient RECV FrameHeader` 等高频日志必须过滤，避免刷屏

### 5.4 构建系统守则
- **不恢复 WIN32 标志**：`CMakeLists.txt` 的 `add_executable` 不加 `WIN32`，控制台可见性是调试刚需
- **LNK1168 处理**：链接失败时先 `Stop-Process -Name RTSPAnalyzer`，再重新编译

## 6. Tab 按需激活与优先级重排机制（核心诉求 - 修正版）

### 6.1 现状痛点
- **资源浪费**：GOP 分析和深度诊断（专家报文）在后台始终运行，占用大量 CPU/内存，即便用户未查看对应 Tab。
- **UI 冗余**：启动后 Tab 栏过长，包含许多不常用的辅助工具（如 SDP 翻译、QoS 图表），干扰核心评估工作。
- **缺乏控制**：用户无法手动“启动”或“关闭”特定分析引擎。

### 6.2 核心诉求（最高准则）
1.  **极简启动**：系统启动时，Tab 栏**默认仅显示**：`[首页仪表盘]` 和 `[评估仪表盘]`。
2.  **完全手动激活**：GOP、深度诊断、信令记录等高级功能必须由用户在首页控制区**手动勾选** Checkbox 后，对应的 Tab 才动态插入。
3.  **按重要程度重排**：Tab 顺序必须反映诊断的优先级（结果导向 > 过程分析 > 静态参考）。

### 6.3 Tab 注册表与优先级定义

| 优先级 (顺序) | Tab 显示名称 | 对应功能模块 | 默认状态 | 重要性说明 |
| :--- | :--- | :--- | :--- | :--- |
| 1 | **首页仪表盘** | 环境检测/联动控制/日志 | ✅ 始终显示 | 系统核心入口 |
| 2 | **评估仪表盘** | QvE/QoS 核心评分 | ✅ 默认开启 | **最重要结果产出** |
| 3 | **GOP 深度诊断** | 帧级 NALU 可视化 (GOP Bar) | ❌ 默认关闭 | 直观定位卡顿/花屏 |
| 4 | **深度诊断** | 专家报文/协议树/Hex | ❌ 默认关闭 | 底层协议细节排查 |
| 5 | **序列图** | RTSP 信令时序图 | ❌ 默认关闭 | 建连/握手故障定位 |
| 6 | **信令记录** | 原始信令文本日志 | ❌ 默认关闭 | 协议合规性核对 |
| 7 | **QoS 图表** | 码率/丢包/抖动趋势图 | ❌ 默认关闭 | 网络波动趋势分析 |
| 8 | **SDP 翻译** | SDP 会话描述解读 | ❌ 默认关闭 | 静态参数配置核对 |

### 6.4 联动逻辑需求

#### A. 动态 UI 插入
- **Checkbox 勾选**：计算目标 index（遍历注册表，统计当前已显示的 priority 较小的项数量），调用 `insertTab`。
- **Checkbox 取消**：调用 `removeTab`，但**不销毁** Widget 实例（保留数据状态以便再次开启）。

#### B. 后台引擎节能模式（核心价值）
- **GOP Tab 隐藏时**：暂停 NALU 解析器和 GOP Bar 的 UI 重绘频率。
- **深度诊断隐藏时**：将 TShark 批处理解析频率降为 0，停止协议树和 Hex 视图的数据更新。
- **宏按钮行为**：
    - 🚀 **全量深度诊断**：一键开启所有 Checkbox，按优先级顺序插入所有 Tab。
    - 🍃 **极简评估模式**：一键关闭所有 Checkbox，Tab 栏回归至仅有“首页”和“评估”。

### 6.5 开发安全准则补充
- **Tab 索引稳定性**：动态插入时必须严格遵循优先级顺序，不可出现 Tab 位置随机跳动。
- **Checkbox 同步**：Checkbox 的勾选状态必须始终与 Tab 的可见性保持绝对一致。
- **内存安全**：`removeTab` 不释放 widget 内存，但在析构函数中必须确保所有已创建（无论是否显示）的 widget 被正确销毁。

## Phase 4: Bug Fixes & Stability Restoration (2026-05-11)

### 1. Source Code "Encoding Collision" Fix
- **Problem**: Cascading `C2001` (newline in constant) and `C2143` errors due to malformed Chinese characters in `RTSPAnalysisPage.cpp`.
- **Root Cause**: MSVC compiler misinterprets UTF-8 (no BOM) files when they contain non-ASCII characters, causing quote `"` closure failure.
- **Solution**: 
    - Forced a "hard cleanup" by replacing all garbled string lines with English equivalents via PowerShell regex.
    - Verified all string literals are correctly closed.

### 2. Linker Error (LNK2019) Resolution
- **Problem**: 4 unresolved external symbols after code cleanup.
- **Fix**: Re-implemented missing critical member functions in `RTSPAnalysisPage.cpp`:
    - `reconnectProbeSignals()`
    - `onProbeSummaryReceived()`
    - `onAutoReconnectTick()`
    - `renderDetailTree()`
- **Outcome**: Binary successfully linked to `RTSPAnalyzer.exe`.

## Phase 5: Architectural Debt & Refactoring Plan (Urgent)

### 1. The "Monolithic File" Problem
- **Current State**: `RTSPAnalysisPage.cpp` exceeds 4000 lines.
- **Bottlenecks**:
    - Mixing UI layout, data models, network clients (TShark/Probe), and scoring logic.
    - High cognitive load for debugging; compile times are increasing.
    - Risk of regressions during small UI tweaks.

### 2. UI Encoding & Character Issues
- **Issue**: Static Chinese strings in UI frequently become garbled.
- **Strategic Fix**:
    - **Externalize Strings**: Move all UI text to Qt Translation files (`.ts` / `.qm`).
    - **Header Pruning**: Remove inline implementation in headers to avoid re-encoding risks.

### 3. Proposed Refactoring Roadmap (Phase 4.0 Refactor)
- **Componentization**: Split `RTSPAnalysisPage` into:
    - `AnalysisDashboard`: Overall scoring and dashboard UI.
    - `LinkageController`: Managing `ProbeClient` and `TSharkProcess`.
    - `ProtocolInspector`: Deep packet analysis and JSON tree view.
    - `SignalingFlow`: Sequence diagrams and interaction logs.
- **Data Centricity**: Move all state management to a separate `SessionContext` class.

