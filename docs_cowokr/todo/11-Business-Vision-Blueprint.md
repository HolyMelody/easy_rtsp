# RTSP Analyzer 后续新功能蓝图 (V4.0)

## 1. 前置依赖
本蓝图中的所有增强功能，默认建立在 `10-Technical-Implementation-Plan.md` 的**最简影子报告方案**已落地的前提上：
- 全生命周期信令 Shadow Log 已可导出。
- 异常点 Snapshot 已可导出。
- UI 列表已瘦身（5000）。

## 2. 核心可视化增强

### A. RTP 丢包指纹可视化 (分阶段实施方案)

#### 阶段 1：数据底座加固 (Data Awareness) - [可验证点：Expert 列表 Loss 标记]
1. **RTP 状态机升级**：在后端 `CaptureContext` 记录每个 RTP 包相对于上一个包的 `expectedSeq`，标记 `isLoss`、`isDisorder`、`isDuplicate`。
2. **内存索引扩展**：`PacketSummary` 结构体增加 2-bit 状态位，确保存储到 `PacketIndexManager` 的每条记录都携带“生存状态”。
3. **UI 反馈**：在 Expert 列表的 `Info` 字段前置显示红色 `[L]` 标签，验证数据捕获的准确性。

#### 阶段 2：微观：GOP 联动丢包密度条 (Micro Strip) - [可验证点：花屏帧与红块对齐]
1. **建立映射表**：在 `PacketIndexManager` 中建立 `FrameNo -> List<SequenceNo>` 的倒排索引。
2. **开发 LossStripDelegate**：在 GOP 树条目中绘制 100px 宽的 Canvas。
3. **亚像素绘制**：将一帧内的报文按比例映射。深绿为正常，亮红为丢失。
4. **验证逻辑**：对比视频预览区域的“花屏时刻”与 GOP 树上的“红点”是否完全同步。

#### 阶段 3：宏观：RTP 全景拓扑矩阵 (Macro Matrix View) - [可验证点：模式识别结论]
1. **全量像素映射**：开发独立视图，按 `X = seq % 100`, `Y = seq / 100` 渲染数万个报文的生存状态。
2. **交互联动**：点击矩阵中的任何一个红点，Expert 列表自动定位到物理报文详情。
3. **指纹分析引擎**：对比典型模式（散点/横条/周期缺口），在导出报告时自动生成文字诊断结论。

### B. 时延“水管图” (Latency Pipeline Model)
- **目标**：把“卡”拆解成可以量化的三段：设备内部 / 网络传输 / 客户端缓冲。
- **详细实现步骤**：
  1. **数据捕获层 (RTCP Extraction)**：
     - 从 `RTSPProbe` 捕获 `RTCP SR` (Sender Report) 报文，提取其携带的 **NTP 时间戳** 与 **RTP 时间戳** 映射对。
     - 同时记录客户端收到该包的 **本地系统时间 (Receive Time)**。
  2. **时延拆解算法 (Pipeline Decomposition)**：
     - **设备端/编码时延 (Source Delay)**：计算 `RTP Timestamp` 与 `NTP Timestamp` 的漂移，识别编码器内部的积压（例如 I 帧产生的突发延迟）。
     - **网络传输时延 (Network Latency)**：基于 RTCP 的 `LSR` (Last SR) 和 `DLSR` (Delay since Last SR) 计算往返时延 (RTT)。
     - **客户端抖动缓冲时延 (Jitter Buffer Delay)**：实时监测播放器内部 `Buffer` 的水位深度，即从“报文进入缓冲队列”到“送入解码器”的驻留时间。
  3. **可视化呈现 (Pipeline Visualization)**：
     - **水管模型**：将三段时延以“流动水管”的形式展示，水管的粗细代表瞬时码率，长度代表该段的时延。
     - **拥塞标记**：当某一段水管变成红色且“膨胀”时，直观告知用户瓶颈是在“设备出口”、“运营商骨干网”还是“本地 CPU 瓶颈导致的渲染积压”。
  4. **影子报告集成**：
     - 在导出的 Markdown 报告中生成一份“时延预算表”，明确标出各个阶段的平均时延与峰值波动。

## 3. 诊断与合规性增强

### A. SPS/PPS/VPS 静态对齐报告
- **目标**：从参数集提取 Profile/Level/VUI，形成“设备合规指纹”。
- **输出**：在报告中生成对齐结果（差异点/风险项），供 AI 直接给设备端建议。

### B. SEI 负载监测
- **目标**：在能拿到 SEI 时，用作设备端内部延迟/元数据的补充证据。

## 4. 报告形态升级
- **结构化导出**：MD +（可选）JSON 两种形式。
- **多会话对比**：同一份报告中按 URL 分章节，并提供横向对比摘要。
