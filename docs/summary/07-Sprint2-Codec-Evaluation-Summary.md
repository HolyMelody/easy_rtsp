# 阶段性总结：Sprint 2 - Codec 内容评估与深度分析

## 1. 愿景对齐 (Vision Alignment)

根据 `@/docs/architecture/03-core-guide-and-vision.md` 的核心宗旨：**“看透协议，读懂流媒体”**，Sprint 2 的核心目标是从“传输协议层”深入到“视频内容层”，实现真正的**全链路质量评估**。

### 核心价值
- **从“包到达率”到“内容质量”**：RTSP/RTP 分析只能告诉你“包是否准时到了”，但 Codec 评估告诉你“这些包组成的画面是否稳定”。
- **针对专业人员的微观诊断**：通过 GOP 稳定性、I/P 大小比例、NALU 合规性等指标，定位编码器配置问题或网络导致的微观失真。

---

## 2. Sprint 2 完成的功能 (Completed Features)

### 2.1 UI 双面板“全链路评分”仪表盘
- **架构重构**：在“评估仪表盘”标签页实现了双翼布局模式。
- **左翼：传输协议评分 (Transport Health)**：
    - 展示网络层指标（丢包率、抖动、RTT、平滑度）。
    - 聚焦于“包是否准时到达”。
- **右翼：码流内容评分 (Codec Health)**：
    - 展示视频编码层指标（GOP 稳定性、I/P 帧大小比、NALU 合规性）。
    - 聚焦于“画面是否稳定合规”。
- **价值**：用户可以一眼区分故障源头——是“网不好”还是“编码器配置不对”。

### 2.2 GOP 稳定性实时监测
- **功能**：实时计算 GOP 间隔时长、帧数，并生成稳定性评分（0-100）。
- **算法**：移动平均 + Jitter Ratio（当前 GOP 与平均 GOP 的偏差率）。
- **报警**：当 Jitter Ratio > 50% 时，自动生成 `GOP_JUMP` 异常并触发 UI 警告。
- **UI 展示**：在 NALU 泳道图中新增“GOP 稳定性”状态条，动态配色（绿/橙/红）。

### 2.2 Codec 健康度评分系统
- **数据模型**：新增 `CodecScore` 结构体，包含：
    - `gopStability`：GOP 一致性评分
    - `iFrameRatioScore`：I/P 大小比例健康度
    - `naluCompliance`：SPS/PPS 完整性检查
    - `timingSmoothness`：PTS/DTS 抖动（预留）
- **评分逻辑**：`CodecScorer` 类实现多维度加权计算（GOP 40%, I/P 30%, NALU 20%, Timing 10%）。
- **报告集成**：导出的 Markdown 报告中新增“1.3 Codec Health (Video Content)”章节，展示评分和专家洞察。

### 2.3 UI 交互优化
- **GOP 占比图增强**：
    - 实现了**鼠标滚轮无级缩放**（最高 100 倍）。
    - 实现了**左键拖拽平移**，可查看历史帧细节。
    - 修复了“拖尾”和“暗色分割线”视觉问题，改用 QPainter 硬边缘绘制。
- **传输质量口径修正**：明确区分“网络层丢包 (RTP Seq)”与“应用层丢帧 (FPS Deficit)”，并在 UI 中分别展示。

---

## 3. 遇到的问题与解决方案 (Problem & Solution)

### 3.1 GOP 稳定性指标未显示
- **现象**：用户反馈 UI 中缺少“GOP 稳定性”标签。
- **根因**：虽然在代码中定义了 `m_gopStatusLabel`，但未通过 `layout->addWidget()` 添加到界面布局中。
- **解决**：在 `setupNaluTimelineArea` 中显式插入该标签，并设置默认占位文本和绿色背景块，确保数据到达前即可见。

### 3.2 GOP 波动异常诊断
- **现象**：用户观察到 GOP 长度在 5-20 帧之间剧烈波动。
- **诊断**：通过导出的报告分析，发现存在 `GOP_JUMP` 异常，且 QoS 样本中出现了码率“断崖式”波动（Index 94 码率骤降至 23.3 Kbps，Jitter 飙升至 87ms）。
- **结论**：这是典型的**网络微秒级阻塞（Micro-bursting）**导致的参考帧丢失，编码器主动插入 I 帧重置解码状态。
- **建议**：关闭摄像头的“场景切换检测”，强制固定 GOP；或优化网络环境（从 WiFi 切换到有线）。

---

## 4. 技术架构演进 (Architecture Evolution)

### 4.1 数据模型扩展
- 在 `RTSPDataModels.h` 中新增：
    - `GOPMetrics`：GOP 统计与异常类型。
    - `CodecScore`：Codec 健康度评分。
- 符合架构指南中的“模块化解析”原则，所有协议解析逻辑独立于 UI 线程，通过标准化数据结构传递。

### 4.2 报告系统升级
- `ReportExporterMd` 新增 `generateCodecSection` 方法。
- 支持在导出的 Markdown 报告中展示 Codec 评分，并附带“专家洞察”注释（当评分 < 70 时）。
- 符合架构指南中的“报告系统”愿景，默认导出 MD，未来可扩展 PDF。

---

## 5. 与 Sprint 1 的衔接 (Sprint 1 Continuity)

### 5.1 复用 Sprint 1 基础设施
- **NALU 解析**：复用 Phase 1 实现的 NALUParser，从中提取帧类型和大小数据用于 Codec 评分。
- **元数据提取**：复用 Phase 1 实现的 `StreamMetadata`，作为 Codec 评估的上下文信息。
- **环境自检**：复用 Phase 1 实现的 TShark/Npcap 检测，为未来的“深度协议透视”预留接口。

### 5.2 Sprint 1 遗留问题修复
- **帧大小报告异常**：Sprint 1 修复的“691200 字节固定错误”在 Sprint 2 得到验证，报告中的 NALU 大小数据准确。
- **编译路径问题**：Sprint 1 解决的 FFmpeg 头文件路径问题在 Sprint 2 中保持稳定。

---

## 6. 下一步规划 (Next Steps)

### 6.1 TShark 深度报文预览 (Future)
- **目标**：点击信令表格行时，调用 TShark 解析原始报文并以树状结构展示。
- **价值**：实现架构指南中的“专家层”功能，提供 Wireshark 级别的协议位域解析。

### 6.2 Jitter Buffer 漏斗模型 (Future)
- **目标**：动态展示 RTP 包从网络波动到平滑输出的过程。
- **价值**：实现架构指南中的“网络传输模拟”愿景，可视化 A/V Sync 质量调整。

---

## 7. 总结 (Summary)

Sprint 2 成功实现了从“协议传输层”到“视频内容层”的跨越。通过 GOP 稳定性监测和 Codec 健康度评分，工具现在不仅能诊断“网络是否通”，还能诊断“画面是否稳”。这一演进完全符合“看透协议，读懂流媒体”的核心愿景，并为后续的 TShark 深度集成和 Jitter Buffer 可视化奠定了数据基础。
