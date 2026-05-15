# 深度诊断模块修复过程详细总结

## 1. 核心问题定义
在 RTSP 分析器的“深度诊断”模块中，数据流已经到达 Hub 端（ProbeClient 收到 PACKET_INDEX），但 UI 层面的 QTableView 无法渲染数据，表现为表头存在但内容区域空白，并伴随 UI 操作卡顿。

---

## 2. 详细故障排查过程

### 阶段一：数据链路层排查 (Data Flow)
*   **现象**：PacketIndexManager 的计数器正常增长，日志显示 ProbeClient 正在解析数据。
*   **阻碍**：ExpertTableModel 的槽函数 onPacketAdded 从未被触发。
*   **根因分析**：
    1.  **元类型未注册**：PacketSummary 结构体在 main.cpp 中缺失 qRegisterMetaType。由于信号发射是在底层线程，而接收在 UI 线程，对于未注册的自定义类型，Qt 的事件循环会直接丢弃该信号投递。
    2.  **线程亲和性**：确认了连接类型必须强制使用 Qt::QueuedConnection 以保证 UI 线程安全。
*   **尝试方法**：在 main.cpp 补齐注册，并在 connect 时显式指定连接类型。

### 阶段二：UI 渲染与布局排查 (Layout & Rendering)
*   **现象**：信号链路打通后，View 依然不显示。
*   **阻碍**：
    1.  **高度压缩**：QTableView 在 QVBoxLayout 中被挤压，导致渲染高度可能为 0。
    2.  **QSS 样式干扰**：全局样式表可能将 TableView 的文字颜色设为透明。
*   **尝试方法**：
    - 使用暴力 CSS (background: white; color: black;)。
    - 引入 QSplitter 替换 QVBoxLayout，确保表格拥有独立的展示区域。

### 阶段三：性能与交互排查 (Performance)
*   **现象**：数据进入 View 时，界面发生严重卡顿。
*   **根因分析**：
    - **重绘频率过高**：每秒数百个包触发的信号导致 beginResetModel() 被频繁调用。
*   **方案演进**：
    1.  **增量更新方案**：尝试使用 beginInsertRows，但在滑动窗口移动时仍需全量重置。
    2.  **最终方案：拉模式 (Pull-based Sync)**：由 UI 线程通过 500ms 定时器主动拉取数据状态并触发 reset。彻底解耦了数据频率与渲染频率，保证了流畅度。

---

## 3. 最终代码变更总结

### main.cpp
- 添加了 nccs::PacketSummary 的元类型注册。

### ExpertTableModel.cpp
- 修改信号连接为 Qt::QueuedConnection。
- 移除了内部 processBatchUpdates 对 View 的主动触发。
- 强制 data() 返回明确的前景色 (Qt::black) 和背景色 (Qt::white)。

### RTSPAnalysisPage.cpp
- 使用 QSplitter 重构布局。
- 实现 500ms 定时刷新逻辑。
