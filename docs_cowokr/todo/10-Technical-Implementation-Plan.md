# RTSP Analyzer 影子报告实施方案 (进度同步)

## 当前状态：已完成前两步，正在处理紧急 Bug

---

### [已完成] 第一步：UI 性能锁死 (容量控制)
- **改动**：`PacketIndexManager` 容量限制为 5,000 条。
- **现状**：UI 不再因报文过多而卡死，滚动流畅。

### [已完成] 第二步：信令影子日志 (Shadow Logging)
- **改动**：新增 `m_signalingShadowLog` 变量，实时劫持 RTSP 文本。
- **现状**：即使 UI 丢弃旧报文，全量信令仍保存在内存中备查。

---

### [持续排查中] 专项：视频播放、数据损毁与冻结逻辑深度修复

**1. 视频播放连接卡死 (2026-05-08 已修复)**：
- **原因**：`avformat_open_input` 同步执行导致 UI 线程阻塞。
  - 异步连接：`RTSPPlayerController` 内部改用后台线程启动连接。
  - 强制超时：引入 `AVIOInterruptCallback` 实现 5s 物理强超时，不再依赖不可靠的 `stimeout` 选项。
  - 逻辑松耦合：修复了 `proceedWithPlay` 中对抓包工具 (TShark/Npcap) 的强依赖，确保即使没有抓包环境，视频播放也能启动。

**2. 数据损毁/异常率虚高问题**：
- **尝试方案**：
  - 在 `RTSPPlayerController::readLoop` 中显式过滤 `AVERROR(EAGAIN)` 和 `AVERROR_EOF` 错误码。
- **现象**：在网络环境良好的情况下，界面显示的损坏计数依然会随播放时间增加。

**3. “冻结视图”逻辑修正 (2026-05-08 手动修复)**：
- **操作**：
  - 重构了 `ExpertTableModel::setFrozen` 逻辑：先记录 `frozenRowCount` 和 `frozenOffset`，再执行物理克隆。
  - 完善了筛选模式下的克隆逻辑，确保索引映射正确。
  - 添加了 `forceRefresh()` 调用，确保 View 在固化瞬间立即更新。
- **现象**：视图跳动问题得到初步遏制，点击冻结后数据源已物理断开。

**4. 协议详情树交互优化 (2026-05-08 新增)**：
- **改动**：
  - 支持多选：设置 `ExtendedSelection` 模式。
  - 复制增强：实现 `Ctrl+C` 事件过滤器和右键菜单（支持“复制选中行”和“全选复制”）。
  - 健壮性：增加了 `m_probeClient` 连接状态检查，并在 JSON 解析失败时提供可视化错误提示并展示原始数据。

**5. 影子报告与异常快照系统 (2026-05-08 实现)**：
- **全量信令影子日志 (Signaling Shadow Log)**：
  - **实现**：在 `onSignalingRecordCaptured` 中增加 `m_signalingShadowLog` 缓冲区，将每一次 C->S 和 S->C 的原始报文（包括 Header 和 Body）异步追加。
  - **价值**：解决了 UI 列表由于性能限制只能显示有限条目导致的证据丢失问题。
- **异常现场快照 (Anomaly Snapshot)**：
  - **实现**：重写 `onAnomalyDetected` 槽函数。当探测到 NAT 拦截、认证失败或 GOP 严重异常时，立即调用 `m_expertModel->getRowText()` 抓取当前 Expert 列表底部的最后 5 条报文摘要。
  - **存储**：快照以 Markdown 列表格式存入 `m_anomalySnapshots` 循环队列（保留最近 20 条）。
- **集成导出**：
  - **实现**：修改 `onExportMarkdown`，在常规报告生成后，利用 `mdContent +=` 将上述影子日志和快照作为“底层证据章节”追加到文件末尾。

---

### [下一步] 第三步：异常现场快照 (Anomaly Snapshot)
**目标**：记录异常瞬间的协议栈切片。
1. **实现逻辑**：当 `anomalyDetected` 触发时，抓取 `m_expertModel` 最后 5 条摘要。
2. **价值**：提供“案发现场”证据。

### [下一步] 第四步：影子报告集成导出
**目标**：将影子数据（信令全量、异常快照）写入 Markdown。
1. **实现逻辑**：修改 `onExportMarkdown` 追加末尾章节。
2. **价值**：生成具备“黑匣子”证据的影子报告。

---

## 预期结果
- **准确性**：丢包、损坏、乱序数值回归真实。
- **稳定性**：冻结即死，绝不跳动。
- **报告质量**：包含“影子数据”，彻底解决历史证据丢失问题。
