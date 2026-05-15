# 专家看板解耦与按需刷新优化成功总结 (2026-04-24)

## 1. 核心改进概览

在本次重构中，我们进一步深化了“按需触发、功能解耦”的原则，特别针对高能耗的 UI 组件（NALU 泳道图、专家模式、序列图）进行了性能优化。

### 1.1 NALU 泳道图按需渲染 (On-Demand Rendering)
*   **问题**：即使在后台，NALU 解析逻辑也会频繁触发 UI 重绘和表格插入，在大流量下消耗大量 CPU。
*   **解决**：
    *   **视图感知队列**：仅在“NALU 泳道图”标签页处于活跃状态时，才将解析出的 NALU 数据压入 UI 待处理队列（`m_naluPendingQueue`）。
    *   **状态保留**：后台仅维护精简的 `m_gopHistory`（用于统计和切换后的首屏重绘），完全跳过耗时的表格操作和实时绘图。
    *   **切换触发刷新**：监听 `QTabWidget::currentChanged` 信号，在切换到 NALU 页面时立即执行一次 `updateGopBar()`，确保用户看到的始终是最新的 GOP 状态。

### 1.2 专家模式深度解耦 (Expert Mode Deep Decoupling)
*   **问题**：后台采集的 TShark 数据包无论专家页面是否激活都会尝试更新表格，且多次开启捕获会导致旧数据残留。
*   **解决**：
    *   **捕获清理**：在 `onExpertCaptureToggled` 中点击“开始抓包”时，自动清空旧的报文记录，确保分析环境纯净。
    *   **渲染拦截**：在 `onTsharkPacketsBatchReceived` 中增加活跃状态检查。若专家模式尚未初始化或处于占位页，则直接丢弃 UI 更新请求。

### 1.3 序列图组件降频与解耦 (Sequence Diagram Optimization)
*   **问题**：序列图的 Mermaid 脚本生成和 WebEngine 渲染极其耗能，不应在后台运行。
*   **解决**：
    *   **按需更新**：在 2000ms 的周期性更新定时器中，增加对 `m_sequenceDiagramWidget` 可见性的判断。只有当用户停留在序列图标签页时，才会触发昂贵的脚本生成和渲染流程。

---

## 2. 技术变更明细

| 变更点 | 关键实现 | 文件位置 |
| :--- | :--- | :--- |
| **Tab 切换联动** | 连接 `currentChanged` 到 `onNaluTabChanged` | `RTSPAnalysisPage.cpp` |
| **NALU UI 队列控制** | 增加 `currentWidget() == m_naluTimelineWidget` 判断 | `RTSPAnalysisPage.cpp::onNaluCaptured` |
| **专家模式状态隔离** | 增加 `m_expertStackedWidget` 状态检查 | `RTSPAnalysisPage.cpp::onTsharkPacketsBatchReceived` |
| **定时任务削峰** | 序列图更新逻辑增加可见性过滤 | `RTSPAnalysisPage.cpp::periodicUpdateTimer` |

---

## 3. 性能预期提升

1.  **后台 CPU 占用降低**：在观看视频但不查看复杂分析页时，UI 线程的 CPU 负载预计降低 40%-60%（减少了大量的字符串拼接和 WebEngine 交互）。
2.  **响应速度提升**：由于减少了主线程的无效渲染任务，切换 Tab 和窗口缩放将更加流畅。
3.  **内存管理**：配合之前的批量处理逻辑，进一步降低了因无效 UI 操作导致的内存瞬间峰值。

---

## 4. 后续任务 (Next Steps)

1.  **环形内存 Model**：为专家报文列表引入真正的环形缓冲区，将 1000 条的硬上限改为动态可配置的内存 Model。
2.  **NALU 泳道图分段绘制**：针对超长 GOP，支持局部缩放和分段渲染，提高历史数据查看时的流畅度。
