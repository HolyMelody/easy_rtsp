# RTSP-Analyzer 全局美化与现代 UI 升级方案

**状态:** 待执行 (Todo)
**执行者:** Codex / AI 协同开发助手
**基准约束:** 严格遵循 `UI_Design_System.md` ([AESTHETIC-SYNC: MINIMALIST-FAST])

在前两轮重构（AI Analysis 和 Assessment Page）取得显著成效后，现在需要将“现代、简约、响应式”的审美标准推进到整个项目的全局组件。以下为后续 UI 改造的路线图和执行标准：

---

## 1. 顶部控制栏 (Control Bar) 的“极简降噪”

**现状痛点:** 采用了 3 行的 `QGridLayout`，密密麻麻罗列了 RTSP URL、历史记录、网卡选择、操作按钮和状态，视觉噪音极大。

**重构指令:**
1.  **收纳非核心设置:** 
    *   主界面仅保留最核心的输入：**RTSP Source 输入框** 及其左侧的标签。
    *   将 `Capture NIC` (网卡选择) 和 `Recent` (历史记录) 移动到一个弹出式菜单、或是一个单独的“网络设置”弹窗/折叠面板中。
2.  **强化核心操作:**
    *   `Start Analysis` (Play) 和 `Stop` (Pause) 按钮使用 `UI_Design_System.md` 中的 `范式 B: 现代按钮`，给予主色调填充。
3.  **状态呼吸化:**
    *   移除大块的文字状态 (如 `Idle` / `Analyzing`)，改为现代化的“状态点”或“药丸标签”。例如：一个带有浅绿色背景和深绿色文字的 Badge，在 Analyzing 状态下可以加入轻微的动画或颜色呼吸效果。
4.  **指标药丸 (Metric Pills) 漂浮化:**
    *   底部的 PPS、Bitrate、Loss 等指标使用柔和的背景色（如 `#F3F4F6`）和无边框设计，让它们看起来像悬浮的信息胶囊，不再像刻板的表格单元格。

---

## 2. 标签页 (QTabWidget) 的现代导航化

**现状痛点:** 原生 `QTabWidget` 带有笨重的老式灰色边框，TabBar 看起来像 Windows 7 时代的产物，无法融入轻量化的卡片布局。

**重构指令:**
1.  **消除边界 (Border-less):** 
    *   通过 QSS 隐藏 `QTabWidget::pane` 的边框和背景，使其完全融入主界面的背景底色 (`#F3F4F6` 或 `#FFFFFF`)。
2.  **苹果/谷歌风 TabBar:**
    *   非激活状态的 Tab 背景透明，文字使用中灰色 (`#6B7280`)。
    *   激活状态的 Tab 背景也透明，文字加黑加粗 (`#111827`)，并在下方添加一条 2px 粗的品牌色下划线 (`#0F6CBD`)，作为视觉重心指示。
    *   取消各个 Tab 之间的分割线。

---

## 3. 全局数据表格 (Data Tables) 的“呼吸感”

**影响范围:** Signaling (信令)、GOP Analysis (NALU Timeline)、Deep Diagnosis (Expert Table)

**重构指令:**
1.  **应用统一 QSS:** 所有 `QTableWidget` 必须套用 `UI_Design_System.md` 中的 `范式 C: 清爽的数据表格`。
2.  **视觉减负:**
    *   彻底**隐藏所有垂直网格线**。
    *   水平分隔线颜色调至极淡（如 `#E5E7EB`）。
    *   增大行高 (Row Height >= 32px)，让数据不再拥挤。
3.  **徽章化 (Badge) 显示关键信息:**
    *   对于具有“状态”属性的列：
        *   HTTP/RTSP Method (如 `DESCRIBE`, `PLAY`): 使用浅蓝色底色 + 蓝色文字的圆角胶囊。
        *   Status Code (如 `200 OK`, `401 Unauthorized`): 使用浅绿色或浅红色底色。
        *   Level (如 `Warning`, `Error`): 使用警示色系胶囊。
    *   *(注: 需在 C++ Delegate 或 Item 渲染层实现此效果，而非纯纯贴文字)*

---

## 4. QoS 图表 (CustomPlot) 的专业定制

**现状痛点:** `QCustomPlot` 默认的刻度框、纯色线条让图表显得专业但不高级。

**重构指令:**
1.  **线条优化:**
    *   将折线图切换为平滑曲线 (Smooth Spline) 如果 QCustomPlot 版本支持，或至少确保开启了最高级别的抗锯齿 (`setAntialiased(true)`)。
    *   增加线条的宽度 (Weight = 2)。
2.  **渐变填充 (Gradient Fill):**
    *   图表曲线下方的区域不要留白，应填充对应的极淡的主色调渐变（从曲线颜色的 20% 透明度过渡到底部的完全透明）。
3.  **精简坐标轴:**
    *   隐藏图表右侧和顶部的轴线 (Axis Rect Box)。
    *   将背景的网格线调浅、变细 (甚至改为虚线)。

---

## 5. 视频预览区 (Video Render) 的沉浸式打磨

**重构指令:**
1.  **圆角容器:** 尽管视频流本身是直角的，但承载它的 `QFrame` (`m_videoContainer`) 必须应用 `8px` 的圆角和微边框，以与周围的现代卡片风格统一。
2.  **半透明 Overlay:** 如果在视频画面上方有任何叠加的数据显示（如分辨率、帧率），应弃用纯色背景，改用黑色带有 `50%` 透明度的毛玻璃效果底框。

---

**[执行前自检（Codex 必读）]:**
在进行上述任何一项修改时，请回想我们的**核心原则：少即是多。** 当你试图添加一条边框或改变背景色时，问问自己：**“这会让界面看起来更干净、更快吗？”** 如果答案是否定的，请删掉它。使用 Margin/Padding 来代替线框分隔。
