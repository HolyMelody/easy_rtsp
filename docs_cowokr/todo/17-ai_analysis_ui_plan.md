# AI 分析选项卡 (AI Analysis Tab) 深度美化与重构方案

**状态:** 待执行 (Todo)
**执行者:** Codex / AI 协同开发助手
**基准约束:** 遵循 `UI_Design_System.md` ([AESTHETIC-SYNC: MINIMALIST-FAST])

## 1. 现状分析与痛点 (Pain Points)

当前 `setupAiAnalysisArea()` 的实现在视觉和交互上存在以下严重问题，这与现代“AI 助手”的体验背道而驰：
1. **视觉重心错乱:** “提供商配置”占据了上方 50% 的核心视区。用户配置 API 通常只做一次，不应一直挤占主界面空间。
2. **“表单式”的陈旧感:** 输入框、输出框、上下文框被粗笨的 `QGroupBox` 强行分割。看起来像上世纪 90 年代的数据库录入软件。
3. **空间利用率低:** 提问和结果区域割裂。
4. **【核心问题】缺失真实对话感 (No Chat History):** 点击发送后，用户的提问还留在输入框里，而 AI 的回答直接替换掉之前的输出。无法实现“我一句你一句”的连贯上下文聊天体验。
5. **【核心问题】上下文数据深度不足 (Shallow Context):** 目前喂给 AI 的 Evidence Snapshot（上下文）只包含表层的评分和概要，并没有真正拉取到**数据包协议层细节、深层 NALU 数据、GOP 结构**等硬核业务数据，导致 AI 举例时“无米之炊”。

---

## 2. 全新架构设计 (Architecture Redesign)

摒弃现有的“上下左右 2x2 网格”布局，彻底重构为**“主副双栏式 (Main-Sidebar)”** 布局。

### 📌 左侧栏: 辅助信息与配置 (Sidebar)
*宽度: 约占据总宽的 30%*
*   **上下文/证据快照 (Evidence Snapshot):** 作为默认展开的核心辅助信息。必须展示将发给 AI 的**深层协议数据**（不仅仅是分数）。
*   **服务配置 (Provider Configuration):** 作为一个折叠面板或位于侧边栏底部的精简区域。采用极简表单样式。

### 📌 右侧主栏: AI 交互对话区 (Main Chat Workspace)
*宽度: 约占据总宽的 70%*
*   **主输出区 (Chat History View):** 将原来的只读 `QTextEdit` 彻底升级为**对话流视图 (QTextBrowser 或支持 HTML 的视图)**。
    *   **样式必须像 Web 端:** 用户的消息靠右（或带特定背景色），AI 的消息靠左（或无背景色），形成标准的对话流 (Chat UI)。
*   **悬浮式输入台 (Floating Input Bar):** 位于主区域底部。**带圆角阴影的宽幅胶囊型输入框**。
    *   将 “Run Analysis” 改为发送图标 (Send Icon)。
    *   将原有的 “Copy Context” 等按钮重构为 **“Export Chat History” (导出聊天记录)**，放置在对话区的右上角或输入框旁边。

---

## 3. 组件级美化细节指引 (Component Details)

### 3.1 Header (顶部状态栏)
*   移除边框。保留纯白背景，底部加一条极其微妙的 `1px solid #F3F4F6` 分隔线。
*   **状态标签 (m_aiStatusLabel):** 改为更现代的“药丸”样式 (Pill Badge)。
    ```css
    QLabel#AiStatus {
        background-color: #FEF2F2; color: #EF4444;
        border-radius: 12px; padding: 4px 12px;
        font-weight: 600; font-size: 12px;
    }
    ```

### 3.2 侧边栏与输入控件
*   用 `QFrame` 替代 `QGroupBox`，添加 `#F9FAFB` 底色和 `#E5E7EB` 圆角微边框。
*   将 `m_aiQuestionInput` 美化为一个大尺寸的输入坞，Focus 时触发 `#0F6CBD` 边框高亮。

---

## 4. 逻辑补丁与深度数据注入 (Logic & Data Patch)

这是本次重构的**核心业务逻辑**，请务必在 C++ 逻辑代码中严格实现：

### 4.1 沉浸式对话流交互逻辑 (Chat Flow Logic)
在用户点击“Send (Run Analysis)”或按下 Enter 键时，必须执行以下连贯动作：
1. **获取内容:** 读取 `m_aiQuestionInput` 中的用户文本。
2. **上屏显示 (User Message):** 立即将用户的提问作为一条新的记录，**追加 (Append)** 到上方的聊天记录区 (`Chat History View`)，格式渲染为“用户提问”。
3. **清空输入:** **立刻清空 `m_aiQuestionInput`**，让其恢复为空白状态，等待下一次输入。
4. **加载状态:** 在聊天区追加一个“AI 正在思考...”的提示或动画。
5. **获取回包上屏 (AI Message):** 收到大模型的流式或完整回复后，将结果**追加**到聊天记录区，形成“我一句你一句”的完整对话链。

### 4.2 深度视频数据获取 (Deep Context Injection)
在组装 Prompt 发送给 AI 之前，必须在原来的 Context 收集逻辑中**深度打孔**：
*   **抓取底层结构:** 不要只发送 `RTSPAnalysisPage_Assessment.cpp` 里的评分总结。
*   **具体要注入的数据:** 
    *   拉取 `RTSPAnalyzer` 核心类中的 `m_videoData` / `m_gopData` / `m_protocolHeaders` 等原始内存数据或解析结果。
    *   在 Evidence 中附带最近 N 帧的 NALU 详细序列（包含 Type、Size、PTS）。
    *   附带具体的 SDP 协商原始文本 (SDP raw string)。
*   **目的:** 确保大模型在被问到“为什么视频卡顿”时，能从上下文中直接看到“由于 GOP 间隔超过 5 秒 (IDR 帧缺失)”这样**带实际数据包**的证据。

---

## 5. 给 Codex 的重构步骤 (Execution Steps)

1. **结构破拆:** 删掉原有的 `topRow` 和 `bodyRow`，改为左 (`30%`) 右 (`70%`) 分栏。
2. **迁移与降级组件:** 将 `Provider Config` 塞入左侧，去掉笨重的边框。
3. **重写 UI 控件:** 引入 `QTextBrowser` 替换现有的 `AI Result` 框，实现 Append 机制。修改 Send 按钮逻辑。
4. **打通数据链路:** 在触发 `onAiRunAnalysis` 时，去底层数据模型获取 GOP、NALU 等真材实料的视频分析数据，并拼接到 Context 中。
5. **重命名功能:** 将复制按钮改为 “Export Chat History”，并实现导出整个 QTextBrowser 内容的功能。

---

## 6. 评估页面 (Assessment Page) 深度重构方案

**现状痛点:** 布局过于拥挤，合规矩阵 (Compliance Matrix) 表格被上下两侧的 GroupBox 挤压，视觉重心分散。

### 6.1 架构调整: 仪表盘化布局 (Dashboard Architecture)

1.  **KPI 核心指标行 (Top KPI Row):**
    *   不再使用纵向的大卡片。改为一排 **4 个紧凑型指标卡 (Metric Cards)**：
        *   卡片 1: 总体评分 (Overall Score) - 突出显示。
        *   卡片 2: 信令得分 (Signaling)。
        *   卡片 3: 传输得分 (Transport)。
        *   卡片 4: 编解码得分 (Codec)。
    *   使用 `QHBoxLayout` 并在 `UiTheme` 中定义 `metricCardStyle()`。

2.  **合规矩阵主视图 (Main Compliance Matrix):**
    *   移除 `QGroupBox` 边框。
    *   **最大化纵向空间:** 在 `QVBoxLayout` 中将此区域的 Stretch Factor 设为最大 (e.g., `stretch: 5`)。
    *   应用 `UI_Design_System.md` 中的 `范式 C (Clean Data Table)`。
    *   增加行高，取消垂直网格线，让数据易于扫描。

3.  **专家建议与操作区 (Insights & Actions):**
    *   将 “专家修复建议 (Expert Remediation)” 与 “操作按钮 (Export/Copy)” 整合在一个底部的横向区域或侧边栏中。
    *   建议将建议列表 (`m_deductionList`) 放在右侧或底部，并限制其最大高度，确保不挤占中间表格的空间。

### 6.2 视觉增强

*   **评分颜色动态化:** 总体分数根据得分区间显示颜色（80+ 翠绿, 60-80 琥珀色, <60 柔和红）。
*   **表格标签化:** 状态列 (Status) 不再只显示文字，改用圆角小标签 (Tags)，如绿色背景的 "Pass" 和红色背景的 "Fail"。

---

## 7. 给 Codex 的补充重构步骤 (Assessment Page)

1.  **KPI 重构:** 修改 `setupScoreDashboard`，使用 4 个 `QFrame` 替代原有的 `summaryCard` 和 `detailCard`。
2.  **表格释放:** 调整 `mainLayout` 的 stretch，确保 `m_complianceTable` 获得至少 60% 的垂直空间。
3.  **按钮精简:** 将操作按钮移至右上角或底部工具栏，使用 `premiumButtonStyle`。
4.  **样式注入:** 为 `m_complianceTable` 设置 `setObjectName("ModernTable")` 并应用 QSS。

---

## 8. 执行记录：AI Analysis 重构进展（2026-05-14）

**当前状态:** AI Analysis Tab 核心重构已完成；Assessment Page 美化尚未执行。

### 8.1 已完成：AI Context 深度增强

提交：

```text
7cf1e18 feat(ai-context): add bounded deep diagnostic summary
```

完成内容：

1. 将 AI Context 升级为 `ai_context.v2`。
2. 增加 bounded deep summary，不直接塞全量 packet、payload 或视频帧。
3. 新增以下 AI 可消费证据：
   - `score_summary`
   - `qos_network_summary`
   - `sdp_summary`
   - `gop_video_diagnostics`
   - `packet_protocol_layer_summary`
   - `deep_analysis_summary`
4. GOP/NALU 证据包含最近 NALU 序列、类型、size、PTS、video frame no、keyframe、compliance 状态。
5. Packet/protocol 证据包含最近窗口协议分布、truth source 分布、RTP seq gap、damaged/critical packet、关键异常包和最近包摘要。
6. SDP 证据包含 media stream 摘要、关键 attributes 和 raw SDP excerpt。
7. QoS/network 证据包含最近样本、窗口平均/最大 loss、jitter、bitrate、RTT、demux/decoded/corrupt 计数。

边界：

- 不包含全量 packet 列表。
- 不包含 packet payload / hex dump 全量。
- 不包含完整 pcap。
- 不包含完整视频帧或解码图像。
- 音频仍声明为 metadata only。

### 8.2 已完成：ChatGPT 式对话 UI 与持久化

提交：

```text
f451ca9 feat(ai-ui): persist chat-style analysis history
```

完成内容：

1. 将原 `AI Result` 替换为 `QTextBrowser` 聊天历史视图。
2. 用户点击 Send 或在输入框按 Enter 时：
   - 立即追加用户消息。
   - 立即清空 `m_aiQuestionInput`。
   - 追加 `AI is thinking...` 临时消息。
   - 收到响应后移除临时消息并追加 AI 回复。
3. `Shift+Enter` 保留换行。
4. 聊天记录按时间顺序保存在本地 `QSettings("NCCS", "RTSPAnalyzer")` 的 `ai/chat_history_json`。
5. 启动 AI Tab 时自动加载并渲染历史聊天。
6. 将 `Copy Answer` 改为 `Export Chat History`。
7. 支持导出聊天记录为 HTML / Markdown / Text。
8. 继续保留 `Copy Context` 和 `Export Context`，用于 AI evidence snapshot 调试和外部复核。

### 8.3 构建验证

验证命令：

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer -- /m:1
```

结果：

- Debug 构建通过。
- 当前环境仍存在既有部署警告：
  - `VCINSTALLDIR is not set`
  - `qopensslbackendd.dll` skipped
- 这些警告不阻断 `RTSPAnalyzer.exe` 生成。

### 8.4 未完成：Assessment Page 美化

本轮未执行第 6、7 节的 Assessment Page 深度重构。

待完成项：

1. KPI Row 改为 4 个紧凑 metric cards。
2. Compliance Matrix 去 GroupBox 边框并释放纵向空间。
3. 表格应用 Clean Data Table 风格，增加行高、弱化网格线。
4. Status 列改为 Pass/Fail 圆角标签。
5. 总体分数按区间动态着色。
6. Expert Remediation 与导出/复制操作区整合。

### 8.5 当前工作区注意事项

RTSP-Analyzer 当前仍有未提交改动，但不属于本轮 AI Analysis 两个提交：

- `docs/Ref/handbook/07-Phase-2-Architecture-Roadmap.md`
- `src/ui/qt/RTSPAnalysisPage.h`
- `src/ui/qt/RTSPAnalysisPage_Connections.cpp`
- `src/ui/qt/RTSPAnalysisPage_Session.cpp`
- `src/ui/qt/RTSPAnalysisPage_UI_SetupCore.cpp`
- 未跟踪文档与 `src/ui/qt/RTSPAnalysisPage.cpp.bak`

