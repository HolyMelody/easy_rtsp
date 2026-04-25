# 专家看板重构与性能优化：按需触发与功能解耦执行手册

本项目旨在解决 TShark 初始化阻塞 UI 线程的问题，并将专家模式重构为“按需触发、独立控制”的高性能分析模块。

---

## 总体原则

1.  **零阻塞启动**：主窗口构造函数与 `onPlayClicked` 严禁执行任何同步的网卡扫描或进程等待操作。
2.  **按需初始化**：专家看板的功能资源（TShark 进程、网卡列表、复杂重绘）仅在用户手动点击开启后才激活。
3.  **独立控制权**：专家分析的“开始/停止”应与视频流播放状态解耦。
4.  **视图定格 (Snapshot)**：支持手动冻结 UI 更新，方便用户在海量实时数据中锁定并分析特定包。

---

## 实施阶段 0：专家页面占位与 UI 结构调整 (UI Skeleton)

**目标**：在不改变逻辑的前提下，建立新的 UI 交互入口。

### 0.1 专家看板 (Expert Analysis Tab) 改造
-   **容器调整**：在 `m_expertAnalysisWidget` 中引入 `QStackedWidget`。
    -   **Index 0 (Placeholder)**：显示“专家功能未就绪”提示页。含两个按钮：【🔍 环境自检】和【🚀 初始化专家模式】。
    -   **Index 1 (Active View)**：现有的专家表格与控制面板。
-   **控制栏新增 (Control Bar)**：在现有专家表格上方新增一个 `QHBoxLayout` 控制栏：
    -   `QComboBox* m_ifaceSelector`：网卡下拉选择。
    -   `QPushButton* m_startCaptureBtn`：开启/停止抓包。
    -   `QCheckBox* m_autoScrollCheck`：实时滚动开关（默认开启）。
    -   `QPushButton* m_freezeBtn`：冻结/恢复渲染。

### 0.2 代码改动位置
-   `src/ui/qt/RTSPAnalysisPage.h`: 新增 UI 组件变量。
-   `src/ui/qt/RTSPAnalysisPage.cpp`: 修改 `setupExpertAnalysisArea()` 函数。

---

## 实施阶段 1：剥离初始化逻辑与异步扫描 (Async Init)

**目标**：彻底消除启动时的卡死感。

### 1.1 移除同步调用
-   **任务**：从 `RTSPAnalysisPage` 构造函数和 `onPlayClicked` 中彻底移除以下代码：
    -   `EnvironmentChecker::checkAll()` (如果是同步执行的)
    -   `m_tshark->cacheInterfaceList()`
    -   `m_tshark->detectInterfaceForHost()`
    -   `m_tshark->startLiveCapture()`

### 1.2 实现异步扫描逻辑
-   **方案**：在 `RTSPAnalysisPage` 中新增槽函数 `onInitExpertMode()`。
-   **流程**：
    1.  点击按钮 -> 显示 Loading 动画 -> 调用 `m_tshark->cacheInterfaceList()` (确保该函数在内部使用 `QProcess` 的异步特性或放在子线程)。
    2.  扫描完成后，通过信号通知 UI 更新 `m_ifaceSelector`。
    3.  若 `EnvironmentChecker` 失败，在 Placeholder 页面显示详细报错和重试按钮。

---

## 实施阶段 2：数据采集独立化与视图控制 (Decoupled Control)

**目标**：让用户决定什么时候开始抓包，什么时候停止看包。

### 2.1 独立抓包开关 (`m_startCaptureBtn`)
-   **逻辑**：点击后读取 `m_ifaceSelector` 的当前项，调用 `m_tshark->startLiveCapture()`。
-   **状态同步**：视频播放停止时，**不强制**关闭 TShark（由用户决定），除非用户显式点击专家模式的停止。

### 2.2 视图滚动与冻结 (Freeze & Sync)
-   **实时滚动 (`m_autoScrollCheck`)**：
    -   在 `onTsharkPacketsBatchReceived` 中判断：若关闭，则不调用 `scrollToBottom()`。
-   **渲染冻结 (`m_freezeBtn`)**：
    -   **逻辑**：引入 `m_renderFrozen` 标志位。
    -   **行为**：若 `m_renderFrozen` 为 true，`onTsharkPacketsBatchReceived` 槽函数直接 return（数据仍在采集线程缓冲区或内存 Model 中，但 UI 表格不插入新行）。
    -   **恢复**：点击恢复时，可以选择“追赶最新”或“保持当前位置”。

---

## 实施阶段 3：复杂视图组件解耦 (Component Decoupling)

**目标**：解决 NALU 泳道图等高能耗组件的性能损耗。

### 3.1 NALU 泳道按需重绘
-   **改动文件**：`src/ui/qt/RTSPAnalysisPage.cpp` 中的 `onNaluCaptured`。
-   **策略**：
    1.  如果当前活跃 Tab 不是 `m_naluTimelineWidget`，则仅将 NALU 信息存入 `m_gopHistory`，**跳过** `updateGopBar()` 调用。
    2.  当用户切换到 NALU Tab 时，触发一次全量重绘。
-   **独立控制**：在 NALU Tab 也增加一个【暂停捕获】按钮，专门控制 `onNaluCaptured` 的逻辑。

---

## 关键技术细节

### 1. 异步处理
-   使用 `QTimer::singleShot(0, ...)` 将耗时初始化任务推迟到下一个事件循环。
-   网卡扫描应使用非阻塞方式，避免 `waitForFinished()` 在 UI 线程被调用。

### 2. UI 刷新保护
-   即使专家模式开启，也要在批量插入表格时使用：
    ```cpp
    m_expertPacketTable->setUpdatesEnabled(false);
    // 批量插入代码
    m_expertPacketTable->setUpdatesEnabled(true);
    ```

---

## 风险与规避 (Risk Table)

| 风险 | 表现 | 规避措施 |
| :--- | :--- | :--- |
| **异步竞态** | 用户在扫描未完成时点击开始抓包 | 在扫描期间禁用【开始抓包】按钮；增加状态检查。 |
| **内存溢出** | 开启抓包但不开启 UI 滚动，导致内存持续堆积 | 在内存 Model 中设置强制上限（如 10 万条），超过后自动覆盖。 |
| **环境冲突** | TShark 未安装导致的功能不可用 | Placeholder 页面必须清晰引导用户安装 Npcap/TShark，而不是直接无响应。 |

---

## 验收标准 (Definition of Done)

1.  **秒开体验**：从程序启动到视频第一帧渲染，期间鼠标无转圈，界面无冻结。
2.  **独立运行**：可以只看视频不抓包；也可以只抓包不看视频（后台运行）。
3.  **专家自愈**：手动点击【重试扫描】可以修复因为网络环境变化或 TShark 异常导致的问题。
4.  **操作流畅**：在每秒 1000+ 包的实时流下，点击专家模式的【冻结】后，界面能立即进入“静态分析状态”，滚动无滞后。
