# RTSP-Analyzer 阶段执行报告：音视频深度能力与 AI/RAG 分阶段落地

**日期**：2026-05-14  
**范围**：只做分析和阶段编排，不执行代码修改。  
**输出位置**：`docs_cowokr/todo/16-Phased-Execution-Report-AI-AV-Analysis.md`  
**参考文档**：
- `RTSP-Analyzer/docs/Ref/handbook/08-vall-video.md`
- `RTSP-Analyzer/docs/architecture/07-AI-Analysis-Tab-RAG-Architecture-Proposal.md`
- `docs_cowokr/todo/00-Highest_Principles.md`
- `docs_cowokr/todo/15-Code-Structure-and-Encoding-Refactor-Plan.md`

---

## 1. 结论先行

当前项目已经具备 RTSP 信令、SDP 翻译、RTP/QoS 基础统计、NALU/GOP 基础分析、深度包诊断、合规矩阵、报告导出、视频播放和性能节流基础。下一阶段不应直接追求 `08-vall-video.md` 中“穷尽音视频分析和可视化”的全量目标，也不应立即把完整 AI/RAG 服务塞进主程序。

推荐路线是：

1. **先稳固现有确定性诊断链路**：把现有数据、导出、评分、Tab 管理、上下文结构进一步收敛，保证性能、编译稳定和低耦合。
2. **音频功能后移**：当前地址/场景未实现实际音频播放链路，已有代码只覆盖音频 SDP、元数据和 `lastAudioPTS` 等轻量观测。短期只保留音频元数据识别与 A/V Sync 占位，不做音频解码、播放、质量评估。
3. **AI 分阶段推进**：先做“AI 可消费上下文导出”和“离线报告辅助”，再做独立 AI Tab，最后再接 RAG/实时查询/模型服务。AI 只能消费结构化证据，不能替代现有确定性分析。
4. **去重优先于新增**：Deep Diagnosis、Assessment、GOP Analysis、QoS、SDP Translation 已覆盖大量诊断场景。新增能力应复用这些结果，不新增平行口径。
5. **每小阶段必须可编译、可回滚、可追溯提交**：任何阶段不跨越多个高风险模块同时修改。

### 1.1 与当前重构主线的合并结论（新增）

可以合并，但必须分层合并，不可并行混改。

- **立即并入当前重构主线**：本报告 Phase 1、Phase 2（稳固诊断链路、统一上下文边界、低风险视频证据增强）。
- **延后并入**：本报告 Phase 3、Phase 4（AI Context 离线增强、AI Tab 壳层）应在 Runtime/Session/Export/Assessment 拆分稳定后接入。
- **后置执行**：本报告 Phase 5、Phase 6（外部 AI/RAG、音频播放链路）不与当前结构重构并行，避免耦合反弹和性能回退。

执行原则：先“去耦+收敛事实层”，再“接 AI 表达层”，最后“接外部服务层与音频链路”。

---

## 2. 当前项目实际状态判断

### 2.1 已实现且应保护的能力

| 能力 | 当前状态 | 后续策略 |
| :--- | :--- | :--- |
| RTSP 信令捕获与展示 | 已有 `Signaling`、序列图、影子信令报告 | 保持原口径，只优化数据边界和导出 |
| SDP 解析与翻译 | 已有 `SDPParser`、`SDPTranslator`、SDP Translation Tab | 可作为 AI/RAG 的高价值上下文 |
| RTP/QoS 基础统计 | 已有丢包、抖动、码率、RTT 等字段 | 继续巩固采样窗口和证据导出 |
| NALU/GOP 基础分析 | 已有 GOP Analysis、NALU 基础解析 | 优先补“可解释证据”，不做宏块/运动矢量 |
| Deep Diagnosis | 已有专家包表、协议饼图、详情展示 | 不新增重复“包详情 Tab” |
| Assessment | 已有合规矩阵、专家建议、导出 | 作为 AI 诊断事实输入，避免重复评分 |
| 视频播放 | 已有 `RTSPPlayerController` + `VideoRenderWidget` | 保持播放链路轻量，避免 UI 线程重计算 |
| 导出 | 已有 JSON/Markdown/Assessment 报告 | 下一步优先标准化 AI Context 导出 |
| 性能控制 | 已有包容量、刷新节流、后台线程思路 | 后续必须延续 Front-Light / Back-Heavy |

### 2.2 当前存在但不完整的能力

| 能力 | 现状 | 判断 |
| :--- | :--- | :--- |
| 音频 | SDP/媒体描述/合规矩阵/`lastAudioPTS` 有基础字段，但读循环只解视频，UI 遇到 `isAudio` 直接不显示 | 不具备真实音频播放和音频质量分析基础，后移 |
| A/V Sync | 数据模型有 `lastAudioPTS`、`lastVideoPTS`、`avSyncOffsetMs` | 没有稳定音频帧来源前，不应作为近期核心功能 |
| H.264/H.265 深度解析 | 有基础 NALU/GOP，文档建议 SPS/PPS/Slice/SEI | 可先做 SPS/PPS/VPS 元数据增强，Slice/宏块后移 |
| RTCP 深度分析 | 有 RTCPParser 和 RTT/RTCP 观测 | 可做轻量 SR/RR 证据增强，不做 XR/NACK/PLI 全套 |
| AI/RAG | 有架构方案，现有 `HttpClient` 和 JSON 导出可复用 | 先做上下文导出和接口契约，不先上模型 |

### 2.3 明确后移或暂不做的能力

| 功能 | 决策 | 原因 |
| :--- | :--- | :--- |
| 音频播放 | 后移到 P3 | 当前场景无音频功能需求，且需新增解码、重采样、音频设备、同步时钟，风险高 |
| AAC/MP3/Opus/AC-3 深度分析 | 后移到 P3/P4 | 没有稳定音频包/帧链路前价值有限 |
| PSNR/SSIM/VMAF | 后移到 P4 | 需要参考源或重型计算，易拖慢实时播放 |
| 宏块/运动矢量/残差可视化 | 后移到 P4 | 实现成本高，超出 RTSP 诊断 MVP |
| 3D GOP/3D 网络拓扑 | 暂不做 | 美观成本高、诊断收益低、性能风险高 |
| 多流 4/9/16 分屏 | 后移 | 与当前单流诊断稳定性目标冲突 |
| 长期 24/7 监控 | 后移 | 需要存储、轮转、告警、守护进程设计 |
| 预测分析 | 暂不做 | 没有足够历史数据与真实标签，容易变成伪智能 |
| 完整 AI 聊天机器人 | 不做 | 与架构原则冲突，AI 应是证据解释层，不是自由聊天 |

---

## 3. 功能重合与合并策略

### 3.1 AI 与现有诊断功能的边界

AI 不新增新的“事实计算口径”。事实仍由这些模块产生：

- `RTSPAnalyzerThread`
- `RTPParser`
- `RTCPParser`
- `NALUParser`
- `TransportHealthScorer`
- `ComplianceScorer`
- `StandardsComplianceMatrix`
- `PacketIndexManager`
- `ProbeClient`
- `ReportExporterJson`

AI 只做：

- 解释现有指标含义
- 汇总多个 Tab 的证据
- 对根因排序
- 给出下一步验证动作
- 引用知识库或历史案例

### 3.2 Tab 去重原则

| 计划中的功能 | 现有重合点 | 合并方式 |
| :--- | :--- | :--- |
| 包级交互 | Deep Diagnosis | 不新建包级 Tab，只增强筛选、详情、导出 |
| 帧类型时间轴 | GOP Analysis | 合并到 GOP Analysis，不新建 Frame Timeline Tab |
| 术语解释 | SDP Translation / Assessment / AI Learning | 短期放 AI Learning，长期可做 hover/click 解释 |
| 一键诊断 | Assessment / AI Diagnosis | 先基于 Assessment 快照输出，不重复评分 |
| 实时数据查询 | QoS/GOP/Deep/Signaling | 通过统一 `Session Context` 聚合，不让 AI 直连 UI 控件 |
| 报告问答 | Markdown/JSON 导出 | 先做“报告上下文导出”，再接 AI 服务 |

### 3.3 音频与 A/V Sync 的边界

近期只允许做低风险占位：

- 保留 SDP 音频轨解析和显示。
- 合规矩阵继续检查 audio payload mapping。
- 如果未来能稳定拿到音频 PTS，再计算 A/V Sync。

近期不允许做：

- 新增音频播放设备链路。
- 在视频读循环中强行混入音频解码。
- 把没有音频数据的 A/V Sync 展示成确定性结论。

---

## 4. 分阶段执行计划

### Phase 0：基线保护与执行纪律

**目标**：建立后续每阶段可编译、可回滚、可追溯的执行边界。

**范围**：
- 不新增业务能力。
- 清点当前工作区状态，排除构建产物和日志干扰。
- 明确每次提交只覆盖一个业务主题。
- 保持 `00-Highest_Principles.md` 的 Min-Risk、Baseline、Front-Light / Back-Heavy 原则。

**验收**：
- `git status` 中能区分源码/文档变更与构建产物变更。
- 每个后续阶段都有独立提交。
- 编译命令固定且记录到提交说明或阶段报告。

**建议提交信息**：
```text
docs(plan): define phased execution baseline
```

---

### Phase 1：现有诊断链路稳固与上下文统一

**目标**：先让现有结果更可靠、更适合导出和复用，为 AI/RAG 打基础。

**优先级**：最高。  
**是否涉及音频**：只保留音频元数据，不做音频播放。  
**是否涉及 AI**：不接模型，只定义上下文。

**范围**：
- 梳理 `RTSPSessionContext`、`RTSPDataModels`、`ReportExporterJson` 之间的数据边界。
- 设计或补齐 `Session Context` 导出格式，输出当前会话摘要、评分、异常、SDP、QoS、GOP、关键证据。
- 确保导出不会遍历全量大包导致 UI 卡顿。
- 明确影子信令、异常快照、专家包摘要的上限和裁剪规则。

**不做**：
- 不新增 AI Tab。
- 不新增模型 API。
- 不新增音频解码。
- 不重写 Deep Diagnosis 和 GOP 口径。

**性能约束**：
- 单次上下文导出应以摘要和 Top-N 证据为主。
- 全量包、长日志、原始 pcap 不进入 UI 主线程导出路径。
- UI 刷新继续节流，避免 per-packet 重绘。

**验收**：
- Debug 或 Release 至少一次完整编译通过。
- JSON/Markdown 导出不破坏原有报告。
- 播放、Dashboard、Assessment、GOP、Deep Diagnosis、Signaling、QoS、SDP Translation 可打开。

**建议提交拆分**：
```text
refactor(context): define session evidence export boundary
feat(export): add bounded session context snapshot
chore(build): verify phase 1 diagnostic baseline
```

---

### Phase 2：视频诊断必要增强

**目标**：从 `08-vall-video.md` 中选择对 RTSP 故障诊断收益最高、实现风险最低的项。

**优先级**：高。  
**是否涉及音频**：否。  
**是否涉及 AI**：只为后续 AI 提供更高质量证据。

**建议做**：
- SPS/PPS/VPS 元数据增强：Profile、Level、分辨率、关键参数、参数集来源。
- GOP 证据增强：关键帧间隔、恢复时间、异常 GOP 解释字段。
- RTP payload 轻量增强：H.264/H.265 FU-A/FU-B/STAP/AP 等关键类型识别优先，避免完整码流实验室化。
- RTCP SR/RR 证据增强：RTT、报告间隔、丢包率字段解释。
- 包序列瀑布图先不做完整视觉大件，可先做摘要数据和导出字段。

**暂不做**：
- Slice/宏块/运动矢量。
- PSNR/SSIM/VMAF。
- 3D 可视化。
- 帧级编辑/对比器。

**性能约束**：
- NALU/RTCP 增强只做线性轻量解析。
- 重解析逻辑放后端/worker 或低频路径。
- UI 只展示聚合结果，不按每个包创建复杂控件。

**验收**：
- GOP Analysis 和 Assessment 能显示新增证据，但原评分口径不被暗改。
- 报告导出包含新增字段。
- 大流下 UI 无明显卡顿回退。

**建议提交拆分**：
```text
feat(codec): enrich h264 h265 parameter evidence
feat(rtp): add bounded payload diagnostic facts
feat(rtcp): expose sr rr diagnostic summary
```

---

### Phase 3：AI Context 与离线辅助分析 MVP

**目标**：在不引入在线模型风险的前提下，把项目变成“AI 可消费”的诊断工具。

**优先级**：中高。  
**是否涉及音频**：仅标注 unavailable 或 metadata-only。  
**是否涉及 AI**：只做接口契约、上下文、离线 prompt/report，不做完整服务。

**范围**：
- 新增 `ai_context` JSON 结构设计：`session_summary`、`evidence`、`metrics`、`references`、`limitations`。
- 在导出报告中加入“AI-ready Evidence Snapshot”。
- 输出固定提示词模板或诊断任务模板，供外部 AI 使用。
- 明确隐私脱敏字段：RTSP URL、账号、IP、设备标识。

**不做**：
- 不把 API Key 写进 Qt 程序。
- 不在 UI 线程调用外部模型。
- 不做 RAG 索引和向量库。

**验收**：
- 当前会话可导出一个稳定、大小受控、脱敏的 AI 上下文。
- AI 上下文中明确列出“没有音频数据/音频未启用”的限制。
- 不影响现有报告导出和播放。

**建议提交拆分**：
```text
feat(ai-context): export bounded diagnostic evidence snapshot
docs(ai): add offline diagnosis prompt contract
security(export): redact sensitive rtsp fields in ai context
```

---

### Phase 4：独立 AI Analysis Tab 壳层

**目标**：按 `07-AI-Analysis-Tab-RAG-Architecture-Proposal.md` 新增薄 UI，但不把大模型逻辑写入主程序。

**优先级**：中。  
**是否涉及音频**：只展示当前音频支持状态。  
**是否涉及 AI**：前端壳层 + 本地上下文预览 + 接口占位。

**范围**：
- 新增独立 `AI Analysis` Tab，纳入 `m_tabRegistry`。
- UI 只包含模式选择、问题输入、上下文预览、结果展示占位、证据引用区。
- 支持“复制当前 AI Context”和“导出 AI Context”。
- 可预留 `HttpClient` 调用接口，但默认关闭在线调用。

**不做**：
- 不直接访问底层对象。
- 不在 `RTSPAnalysisPage` 中拼 prompt 或写 RAG 逻辑。
- 不阻塞播放/分析线程。

**美观约束**：
- 保持现有 Qt Widgets 风格和 `UiTheme` 体系，不引入突兀视觉体系。
- 结果展示使用卡片/分区，但避免重型 WebView 依赖扩大。
- 小屏和窄窗口下可滚动，不挤压视频播放区到不可用。

**验收**：
- 新 Tab 可隐藏/显示，不影响现有 Tab 顺序和勾选逻辑。
- 没有 AI 服务时也能正常使用上下文预览/导出。
- 编译通过，启动无新增硬依赖。

**建议提交拆分**：
```text
feat(ui): add ai analysis tab shell
feat(ai-context): preview and copy current diagnostic context
refactor(ui): keep ai tab decoupled from analysis pipeline
```

---

### Phase 5：外部 AI 服务与基础 RAG MVP

**目标**：引入独立 AI 服务，验证“确定性分析 + RAG 解释”的闭环。

**优先级**：中低，必须在 Phase 3/4 稳定后再做。  
**是否涉及音频**：否，除非后续已有真实音频数据。  
**是否涉及 AI**：正式接入。

**范围**：
- 独立服务提供 `/api/ai/diagnose` 和 `/api/ai/ask`。
- 知识库只导入项目内部高质量文档和少量协议摘要。
- 检索结果必须返回 `source_type`、`source_id`、`title`、`snippet`、`relevance_score`、`tags`。
- Qt 前端只通过 `HttpClient` 请求服务并展示结果。

**不做**：
- 不把向量库嵌入主程序。
- 不全量向量化整个代码仓库。
- 不导入无筛选博客、PDF OCR、原始 pcap。

**性能与成本约束**：
- Top-K 召回，限制上下文大小。
- 诊断请求异步执行，可取消，有超时。
- 默认低成本模型，复杂诊断才升级。
- 重复问题和相同 session context 可缓存。

**验收**：
- 无服务时前端优雅降级。
- 有服务时诊断结果必须包含结论、证据、置信度、根因排序、建议动作、引用来源。
- AI 输出不得覆盖原评分，只能作为解释。

**建议提交拆分**：
```text
feat(ai-api): call external diagnose endpoint asynchronously
feat(ai-ui): render sourced diagnosis result cards
feat(rag): add minimal project knowledge retrieval service
```

---

### Phase 6：音频与 A/V Sync 后续阶段

**目标**：只有当真实输入源有音频需求并且视频诊断主链路稳定后，再补音频。

**优先级**：低。  
**触发条件**：
- 有可复现的带音频 RTSP 地址。
- 明确要求播放声音或诊断音频卡顿/音画不同步。
- 已确认不会破坏现有视频播放稳定性。

**建议顺序**：
1. 音频流发现与 SDP 展示增强。
2. 音频 packet/frame 统计，不播放声音。
3. A/V PTS offset 计算和报告展示。
4. 音频解码与重采样。
5. 音频播放设备接入。
6. AAC/Opus/G.711 等音频质量诊断。

**性能约束**：
- 音频解码和播放必须独立线程/队列。
- 不得阻塞视频 readLoop。
- A/V Sync 结果必须标注置信度和数据来源。

**建议提交拆分**：
```text
feat(audio): collect audio stream timing facts
feat(avsync): report av pts offset when audio evidence exists
feat(audio): add optional playback pipeline behind feature flag
```

---

## 5. 编译、验证与提交策略

### 5.1 每阶段固定验证命令

建议每个小阶段至少执行：

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug
```

重要 UI 或发布前阶段执行：

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Release
```

如果构建目录与实际 CMake 配置不一致，先记录当前可用构建命令，不在功能阶段中混入构建系统大改。

### 5.2 手工验收清单

每个阶段至少确认：

- 程序可启动。
- RTSP URL 输入和 Start/Stop 可用。
- 视频区域不黑屏或不因新改动退化。
- Dashboard 可显示。
- Assessment 可显示并可导出。
- GOP Analysis 不崩溃。
- Deep Diagnosis 不因包量增长明显卡顿。
- Signaling、QoS、SDP Translation 可打开。
- 导出文件大小受控。
- 日志没有新增高频刷屏。

### 5.3 提交粒度要求

每次提交必须满足：

- 一个提交只解决一个可描述的问题。
- 提交信息包含模块前缀和目的。
- 提交前编译通过，或在提交说明中明确未编译原因。
- 不把构建产物、日志、临时文件混入业务提交。
- 不跨阶段同时提交 AI、音频、GOP、Deep Diagnosis 多个高风险模块。

推荐提交格式：

```text
<type>(<scope>): <traceable purpose>
```

示例：

```text
feat(export): add bounded ai context snapshot
refactor(ui): isolate ai tab setup from analysis page core
perf(deep): cap evidence rows in context export
fix(codec): guard h265 parameter extraction bounds
```

### 5.4 回滚策略

- UI 壳层提交必须可单独回滚，不影响分析核心。
- AI 服务调用必须有 feature flag 或配置开关，服务不可用时不影响主程序。
- 音频播放必须最后接入，并且默认关闭。
- 任何性能回退都优先回滚本阶段新增展示，而不是改动基础数据口径。

---

## 6. 性能、耦合与美观约束

### 6.1 性能红线

- UI 线程不得执行全量包遍历、模型调用、向量检索、重型图像质量计算。
- 每秒高频数据必须聚合后刷新，避免 per-packet 控件创建。
- AI Context、报告和证据导出必须有条数、大小、时间窗口上限。
- Deep Diagnosis 的包列表仍保持容量控制、分页/摘要优先。
- 日志必须采样输出，禁止每帧/每包无条件刷屏。

### 6.2 耦合红线

- `RTSPAnalysisPage` 只负责 UI 编排，不继续塞入诊断算法或 AI 编排逻辑。
- AI 服务不能直接操作 UI 控件或底层线程对象。
- RAG、模型、知识库必须独立于 Qt 主程序。
- 评分口径只能由确定性模块产生，AI 不写回评分。
- 音频功能必须与视频播放链路解耦，不能把视频稳定性作为代价。

### 6.3 美观约束

- 保持当前应用整体风格统一，不新增风格割裂的页面。
- 新增 AI Tab 使用清晰分区：问题、上下文、结果、证据。
- 结果卡片要突出证据和动作，不堆长文本。
- 错误/降级状态要明确，例如“AI 服务未配置”“当前会话无音频数据”。
- 窄窗口下优先保证视频播放和核心 Tab 可用。

---

## 7. 功能优先级总表

| 优先级 | 功能 | 决策 |
| :--- | :--- | :--- |
| P0 | 编译稳定、编码稳定、现有功能不退化 | 必须先做 |
| P0 | Session Context / Evidence Snapshot | 必须做，AI 前置条件 |
| P0 | 导出边界、性能上限、脱敏 | 必须做 |
| P1 | SPS/PPS/VPS 元数据增强 | 做，收益高 |
| P1 | GOP/RTCP/RTP 轻量证据增强 | 做，收益高 |
| P1 | AI Context 离线导出 | 做，低风险 |
| P2 | AI Analysis Tab 壳层 | 分阶段做 |
| P2 | 外部 AI API + 基础 RAG | 在上下文稳定后做 |
| P3 | A/V Sync | 有真实音频数据后做 |
| P3 | 音频解码/播放 | 后移，默认关闭 |
| P4 | PSNR/SSIM/VMAF | 长期增强 |
| P4 | 宏块/运动矢量/3D 可视化 | 暂不进入近期计划 |
| P4 | 多流/长期监控/自动化测试 | 长期产品化方向 |

---

## 8. 本次报告后的推荐下一步

建议下一次真正执行时，只启动 **Phase 1：现有诊断链路稳固与上下文统一**，不要同时做 AI Tab 或音频。

最小执行包建议：

1. 设计 `AI-ready Session Context` JSON schema。
2. 从已有 `ReportExporterJson` 和 `AssessmentSnapshot` 复用字段。
3. 加入证据数量上限、脱敏、limitations 字段。
4. 编译 Debug。
5. 提交一条可追溯提交。

推荐第一条执行提交：

```text
feat(export): add bounded ai-ready session context snapshot
```

---

## 10. Prompt Engineering（给下一轮执行 AI 的直接提示词）

本节用于“下一轮把本报告直接交给 AI 执行”。

### 10.1 系统级执行提示词（建议原样使用）

```text
你是本项目的重构执行代理。你的目标不是一次性加功能，而是在“可编译、可回滚、低耦合、性能不退化”的前提下，按阶段推进。

硬约束：
1) 严格遵循 docs_cowokr/todo/00-Highest_Principles.md 与本报告（16-Phased-Execution-Report-AI-AV-Analysis.md）。
2) 只按阶段执行：先 Phase 1，再 Phase 2；未经明确允许，不进入 Phase 3+。
3) 每个最小改动单元都必须：
   - 修改范围单一（一个主题）
   - 编译验证（至少 Debug）
   - 生成可追溯提交（提交信息包含“做了什么 + 为什么 + 验证方式”）
4) 绝不把构建产物、日志、临时文件提交进 git。
5) 若出现编译失败，先修复当前阶段，不允许跳阶段叠加新需求。

架构约束：
- RTSPAnalysisPage 继续减负，只做 UI 编排；诊断算法、导出拼装、AI 编排不得回流进大页面文件。
- AI 只能消费结构化证据，不得篡改确定性评分。
- 外部 AI/RAG 不嵌入 UI 主线程，不阻塞播放链路。

性能约束：
- UI 线程禁止重计算、全量遍历、模型调用。
- 高频数据必须聚合后刷新，导出必须 bounded（Top-N、时间窗口、大小上限）。
- 默认 Front-Light / Back-Heavy。
```

### 10.2 本仓库本轮执行提示词（可直接投喂）

```text
执行目标：
基于 docs_cowokr/todo/16-Phased-Execution-Report-AI-AV-Analysis.md，仅执行 Phase 1（现有诊断链路稳固与上下文统一）。

执行范围：
1) 设计并实现 AI-ready Session Context 导出（JSON），复用现有 ReportExporterJson / AssessmentSnapshot / 既有证据结构。
2) 增加边界控制：条数上限、时间窗口、文本长度上限、敏感字段脱敏。
3) limitations 字段必须明确未实现或证据不足项（例如 audio metadata only）。
4) 不新增 AI Tab，不接模型 API，不改音频播放链路。

提交与验证要求：
- 每个小步完成后执行 Debug 编译。
- 提交信息必须覆盖：改动模块、行为影响、性能边界、验证命令。
- 若遇到 PDB/锁问题，允许重试并记录处理方式，但不跳过编译验证。

输出要求：
最终给出：
1) 变更文件清单
2) 每次提交号与摘要
3) 编译结果
4) 剩余风险与下一步建议（仅限 Phase 2）
```

### 10.3 提交信息模板（替代阶段报告）

```text
<type>(<scope>): <what changed>; <why>; <validation>
```

示例：

```text
feat(export): add ai-ready session context snapshot with top-n evidence caps and redaction; prevent unbounded export growth; validated by Debug build
refactor(runtime): move session orchestration out of runtime unit to reduce coupling; keep behavior unchanged; validated by Debug build and smoke checks
perf(ui): batch deduction list repaint and reduce temp string churn; lower refresh overhead on large evidence sets; validated by Debug build
```

### 10.4 AI 结果验收提示词（给评审 AI/人）

```text
请仅从以下维度验收本次提交：
1) 是否保持可编译与可运行（至少 Debug）
2) 是否降低耦合（职责是否外移、边界是否更清晰）
3) 是否控制性能风险（是否存在 unbounded 遍历/渲染/导出）
4) 是否保持事实层一致（评分与证据口径是否未被 AI 逻辑污染）
5) 提交信息是否足够回溯（改动范围、原因、验证是否齐全）

若不满足任一项，给出“必须修复项”，禁止进入下一阶段。
```

---

## 11. AI 友好代码与接口约束（新增）

为保证下一轮 AI 持续开发稳定，新增以下规范：

1. **命名稳定**：导出字段命名一旦发布，不随意重命名；新增字段向后兼容。
2. **事实层与解释层分离**：`evidence_facts` 与 `ai_explanation` 分开存储。
3. **限制不确定表达**：当证据不足时必须输出 `limitations`，不得给确定性结论。
4. **引用可追溯**：AI 输出引用必须指向来源模块/字段（如 `sdp`, `qos`, `gop`, `assessment`）。
5. **边界先于能力**：先实现 bounded schema，再扩展字段；先保性能，再加视觉。
6. **默认可降级**：无 AI 服务、无音频数据、无 RTCP 时，功能应优雅降级而非报错。

---

## 12. 最终需求冻结（本次最后更新）

本节以“用户最新明确需求”为准，作为下一轮执行的唯一高优先级目标补充。

### 12.1 新增刚性需求

1. **独立 AI Tab 必须落地**  
   - 必须有单独 `AI Analysis` Tab。  
   - 不与现有 Dashboard/Deep/Assessment 混在同一 UI 容器。  
   - 纳入现有 `m_tabRegistry`，支持显示/隐藏与优先级排序。

2. **AI 厂商与 API 配置可自定义且可持久化**  
   - 配置项至少包含：`vendor/provider`、`base_url`、`model`、`api_key`、`timeout_ms`、`temperature(可选)`。  
   - 必须支持保存、加载、更新、删除配置。  
   - 默认启用“本地安全存储策略”（敏感信息不明文写入可导出报告）。  
   - 无配置或配置失效时，AI Tab 必须显示明确降级提示，不影响主分析链路。

3. **RTSP 地址历史记录（最近 5 次）**  
   - 输入框需保存最近 5 条有效 RTSP URL。  
   - 去重策略：相同 URL 提升到顶部，不重复占位。  
   - 重启后可恢复。  
   - 必须提供清空历史操作。

4. **面向完整音视频分析实验室演进**  
   - 当前阶段先完成“架构与能力底座”：可扩展 AI、可持续导出证据、低耦合。  
   - “完整实验室”能力采用阶段化，不得一次性混改引发性能或稳定性回退。

### 12.2 对既有阶段计划的覆盖说明

- Phase 4（AI Tab 壳层）从“建议”提升为“必须执行”。  
- Phase 3（AI Context）与 Phase 4 合并实施时，仍需保持“先事实层、后表达层”顺序。  
- Phase 5（外部 AI 服务）在完成配置持久化后可提前做 MVP，但必须带 feature flag。  
- Phase 6（音频/A-V Sync）仍后置，不与 AI Tab 首次落地并行开发。

### 12.3 追加验收标准（必须全部满足）

1. 程序启动后，AI Tab 可见且可用（即使未配置服务）。  
2. 可新增至少 2 组不同厂商配置并切换。  
3. API 配置重启后仍在；敏感字段不出现在普通导出报告。  
4. RTSP 输入历史严格保留最近 5 条、去重正确、可清空。  
5. AI 功能异常时不影响：播放、Dashboard、Assessment、Deep Diagnosis。  
6. Debug 编译通过，且本阶段提交可独立回滚。

### 12.4 下一轮执行建议（直接给 AI）

按以下顺序执行，不可跳步：

1. `feat(settings): add persisted ai provider configuration store`
2. `feat(ui): add standalone ai analysis tab with provider selector and status`
3. `feat(input): add recent 5 rtsp url history with dedupe and clear action`
4. `feat(ai-context): connect ai tab to bounded session context preview/export`
5. `chore(build): phase validation with debug build and smoke checks`

每一步都必须：小步提交、编译验证、记录风险与回滚点。

---

## 13. 可视化成熟路线（性能优先 + 美观一致）

本节定义“完整音视频分析实验室”的可视化实施边界，避免只追求炫而牺牲稳定性。

### 13.1 可视化目标分层

1. **L1（近期必须）**：专业化整理现有视图  
   - 统一配色、字体层级、间距、卡片分组、状态标签语义。  
   - 保证 Dashboard / GOP / Deep / Assessment / AI Tab 的视觉语言一致。  
   - 所有关键结论必须可回溯到证据来源字段。

2. **L2（中期增强）**：多视图联动  
   - 时间轴、包表、GOP、QoS、信令表之间可联动定位。  
   - 点击异常点可跳到对应证据区（包详情/协议片段/评分项）。

3. **L3（后期实验室形态）**：对比与回放  
   - 会话对比（A/B 流、前后版本、不同网络条件）。  
   - 关键指标同步回放，辅助教学和故障复盘。

### 13.2 视觉与交互约束（必须执行）

1. **风格统一**：新增页面复用现有 `UiTheme` 与组件风格，不引入割裂设计。  
2. **信息分层**：先结论后证据，先摘要后明细，避免首屏信息爆炸。  
3. **结果可解释**：任何评分/结论附近必须有“依据入口”（来源字段或引用）。  
4. **降级可见**：无数据/服务异常/证据不足时明确显示状态，不做沉默失败。  
5. **窄屏可用**：小窗口下保持关键操作可达，允许滚动但不挤坏主分析区。

### 13.3 性能红线（可视化专项）

1. 禁止 per-packet 创建复杂控件；高频数据统一批处理刷新。  
2. 图表刷新限频（固定帧率或阈值触发），避免无上限重绘。  
3. 大数据表必须分页/窗口化/摘要化，禁止 UI 线程全量遍历。  
4. 视图切换懒加载，非可见 Tab 不做重计算。  
5. 导出与 AI 上下文预览必须 bounded（条数、长度、时间窗上限）。

### 13.4 可视化验收标准（阶段门禁）

进入下一阶段前，至少满足：

1. 连续运行与切换主要 Tab 时无明显卡顿或冻结。  
2. 关键图表在高包量下仍可交互（滚动、选择、切换）。  
3. AI Tab、Assessment、Deep Diagnosis 在无服务/无数据时表现一致且可理解。  
4. Debug 编译通过，且本阶段可单独回滚。  
5. 手工验收通过“美观一致性检查”（字体、颜色、间距、状态语义统一）。

### 13.5 推荐提交主题（可视化）

```text
refactor(ui-theme): unify analysis tab visual tokens and spacing scale
feat(ui-linkage): add evidence-linked navigation across qos/gop/deep views
perf(ui): batch chart refresh and cap high-frequency repaint
feat(ui-empty): add explicit degraded/empty/loading states for analysis tabs
```

---

## 14. 启动故障复盘与下一步 UI 决策（2026-05-14 更新）

本节记录本轮落地 AI Tab、AI 配置、RTSP 历史后出现的启动不可见问题，以及后续必须执行的控制项和 UI 方案。后续 AI 或人工继续开发时，必须先阅读本节，避免重复踩坑。

### 14.1 启动不可见问题复盘

**现象**：

- 用户启动 `D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build\Debug\RTSPAnalyzer.exe` 后看不到界面。
- 进程曾经存在但 `MainWindowHandle` 为 `0`，没有 `MainWindowTitle`。
- 日志多次停在 `RTSPAnalysisPage` 构造阶段，例如：
  - `Initialized with 0 tabs`
  - 后续修复后出现 `Initialized with 3 tabs`，但仍没有进入 `main()` 中的窗口显示日志。
- 最终有效验证日志为：
  - `Initialized with 9 tabs`
  - `Window visible: true winId: ... geometry: ...`
  - 进程检查显示 `MainWindowHandle` 非 0，标题为 `RTSP Protocol Analyzer`。

**根因判断**：

1. **Tab 注册链路存在空结果风险**  
   AI Tab 接入后，`m_tabRegistry` 与 `updateTabVisibility()` 的可见性计算存在启动期空 widget / controller 状态不完整风险，导致 `QTabWidget` 最终 0 个 Tab。  
   空 Tab 容器不是唯一根因，但会放大“无界面”表现。

2. **构造函数里执行了过重启动逻辑**  
   `RTSPAnalysisPage` 构造函数不仅创建 UI，还执行了：
   - `setupConnections()`
   - `initializeLogTailer()`
   - `updateEnvironmentStatus()`
   - `reconnectProbeSignals()`
   - `loadPersistentSettings()`
   - `m_probeClient->connectToProbe("127.0.0.1", 9999)`

   这些逻辑可能触发文件读取、环境扫描、网络连接、设置解析、信号连接和后台交互。它们在 `main()` 调用 `analysisPage.show()` 之前执行，一旦其中任一步阻塞或耗时，窗口就不会及时创建真实句柄。

3. **本机环境增加了诊断干扰**  
   当前机器环境中观察到：
   - Debug 构建偶发 PDB 锁：`RTSPAnalyzer.pdb`、`rtsp_analyzer_core.pdb` 写入失败，需要关闭运行中的 `RTSPAnalyzer.exe` 或删除旧 PDB 后重试。
   - `windeployqt` 阶段提示 `pwsh.exe` 不存在，但不影响最终 exe 链接。
   - PowerShell 运行同步 exe 时，Conda profile 输出曾出现编码异常。这不是主程序根因，但会干扰命令行输出判断。
   - 日志输出路径不唯一：根目录、`build\Debug`、`RTSP-Analyzer` 下都存在历史 `rtsp_analyzer.log`，排查时必须按 `LastWriteTime` 找最新日志。

### 14.2 已尝试方法与结论

| 尝试 | 结果 | 结论 |
| :--- | :--- | :--- |
| 编译 Debug | 通过，但程序无界面 | 编译通过不等于窗口可见，必须补充启动验收 |
| 修复 `updateTabVisibility()` 空 widget | 部分改善 | 必须保留空指针保护，但不是全部根因 |
| 增加 Tab fallback 重建 | 从 `0 tabs` 改善到 `3 tabs` / `9 tabs` | 有必要，避免空白容器 |
| 在 `main()` 中 `showNormal()`、`raise()`、`activateWindow()` | 单独不足 | 如果构造函数未返回，`show()` 根本执行不到 |
| 临时置顶再取消置顶 | 单独不足 | 只能解决窗口被压到后面，不能解决构造阻塞 |
| 将重启动逻辑延迟到窗口显示后 | 有效 | 主窗口先创建真实句柄，再分阶段初始化后台能力 |

### 14.3 最终解决办法

当前有效修复原则：

1. **构造函数只做轻量 UI 构建和必要对象创建**  
   不在构造函数内执行网络连接、外部环境扫描、日志 tailer、设置重载等可能阻塞操作。

2. **窗口先显示，再分阶段初始化**  
   `RTSPAnalysisPage` 构造完成后，`main()` 先执行 `show()`。后台初始化通过 `QTimer::singleShot()` 分段延迟：
   - 约 1s 后连接信号
   - 约 1.5s 后启动日志 tailer
   - 约 2s 后扫描环境
   - 约 2.5s 后重连 Probe 信号
   - 约 3s 后加载持久化设置
   - 约 3.5s 后连接 Probe

3. **启动验收不能只看编译**  
   每次 UI 启动相关修改后，必须至少检查：
   - `MainWindowHandle != 0`
   - `MainWindowTitle == RTSP Protocol Analyzer`
   - 日志出现 `Window visible: true`
   - 日志出现 Tab 数量大于 0

4. **提交记录要保留启动问题链路**  
   本轮与启动修复直接相关的提交包括：
   - `fa56120 fix(ui-tabs): skip null tab widgets...`
   - `e10b076 fix(startup-ui): add fallback tab reconstruction...`
   - `7ded08b fix(window): enforce foreground visibility...`
   - `39f08f8 fix(startup): defer heavy page initialization...`

### 14.4 Dashboard / Engine Controls 调整要求

当前 Dashboard 的 `Engine Controls` 应继续作为“启动负载控制中心”，但默认策略必须调整：

1. **必须把 AI Analysis 加入 Engine Controls**
   - 新增 `Show AI analysis` 控制项。
   - AI Tab 应纳入 `m_tabRegistry`，由该控制项控制显示/隐藏。
   - 不应把 AI Tab 固定为 always visible，因为 AI Context 预览、配置加载、未来模型服务都会增加启动负担。

2. **所有可选分析页默认不勾选**
   - `Show signaling records`
   - `Show sequence diagram`
   - `Show deep diagnosis`
   - `Show GOP analysis`
   - `Show QoS charts`
   - `Show SDP translation`
   - `Show AI analysis`

3. **默认只保留最低负载核心页**
   - 建议默认可见：`Dashboard`、`Assessment`。
   - 其他页面由用户按需开启。
   - 开启 Tab 时再做懒加载或低频刷新，非可见 Tab 不做重计算。

4. **启动性能约束**
   - AI Context 不应在程序启动时主动构建完整 JSON。
   - AI 配置可以加载 provider 列表，但 API Key、上下文预览和报告快照应在用户打开 AI Tab 或点击刷新时再处理。
   - Deep Diagnosis、QoS 图表、Sequence Diagram 默认不刷新，避免空数据阶段也占用启动路径。

### 14.5 AI Analysis UI 美化方案分析

当前 AI Analysis UI 是 Qt Widgets 快速壳层，满足“可用”和“可回滚”，但视觉层级粗糙、控件密集、缺少专业诊断产品的阅读节奏。下一阶段应先做 Widgets 内部专业化改造，不建议立即切 QML。

#### 14.5.1 QML 方案评估

**优点**：

- 更适合做现代化布局、动画、响应式面板和富交互。
- 后续若要做聊天式结果流、引用卡片、证据 hover、时间轴联动，QML 表达能力更强。
- 视觉升级空间大。

**当前不建议立即采用的原因**：

- 当前主程序是 Qt Widgets 架构，核心 UI 已经大量依赖 `QWidget`、`QTableView`、`QTextEdit`、`QCustomPlot`、自定义 Widgets。
- 引入 QML 需要额外处理 Widgets/QML 混合嵌入、数据模型桥接、样式统一、部署依赖和输入焦点问题。
- 当前机器构建环境已有 PDB 锁、`windeployqt` 警告、日志路径混乱等问题，不适合同时扩大 UI 技术栈。
- 本阶段核心目标是稳定、低负载、可回滚。QML 会提高回归面。

**结论**：

短期不切 QML。QML 可作为 L3 实验室形态候选，但必须等启动稳定、Tab 懒加载、AI Context 边界稳定后再做独立原型。

#### 14.5.2 推荐短期方案：Widgets + UiTheme 专业化重做

短期应保留 Qt Widgets，并按现有 `UiTheme` 风格做结构化重排：

1. **AI Tab 信息架构**
   - 顶部：Provider 状态条，只显示当前 provider、model、连接状态、超时。
   - 左侧窄栏：配置列表与操作（新增、保存、删除、测试连接）。
   - 中部：问题输入与诊断模式选择。
   - 右侧或下方：AI Context 摘要预览，不直接显示大段 JSON。
   - 底部：结果区，分为“结论 / 证据引用 / 下一步动作 / 限制”。

2. **控件策略**
   - API Key 默认隐藏，只在编辑配置时显示。
   - Base URL / Model / Timeout 放进可折叠配置区，避免首屏表单压迫。
   - Context 预览默认展示摘要，例如：
     - session status
     - score summary
     - top anomalies
     - data limitations
   - 完整 JSON 只通过“复制/导出”提供。

3. **视觉策略**
   - 复用 `UiTheme`，不要新建突兀配色。
   - 避免大面积表单堆叠，使用明确的分区和状态标签。
   - 结果区优先用轻量分组，不做重 WebView。
   - 空状态必须清楚：`No provider configured`、`No active session`、`AI service disabled`。

4. **性能策略**
   - 只有 AI Tab 可见时才刷新 context 摘要。
   - Context JSON 构建必须 bounded，不能遍历全量包。
   - 在线调用必须异步、可取消、有超时，默认关闭。

#### 14.5.3 中期方案：Widgets 主体 + 可选富文本结果渲染

如果后续 AI 结果需要更漂亮的 Markdown、引用卡片和代码块，可考虑：

- 继续使用 Widgets 管理整体页面和生命周期。
- 只在结果区引入轻量富文本渲染。
- 不把整个 AI Tab 改成 WebView 或 QML。

这种方案风险低于全量 QML，且更容易保持与 Dashboard / Assessment / Deep Diagnosis 的风格一致。

### 14.6 下一轮执行建议（只做低风险 UI 调整）

下一轮不应再扩展 AI 服务调用，先做启动负载和 UI 控制收敛：

1. `fix(startup): keep optional analysis tabs disabled by default`
2. `feat(ui): add ai analysis checkbox to dashboard engine controls`
3. `refactor(ai-ui): restyle ai analysis tab with UiTheme sections`
4. `perf(ai-context): build context preview only when ai tab is visible or requested`
5. `chore(startup): add window-handle smoke validation notes`

每一步验收：

- Debug 编译通过。
- 启动后 3 秒内可见主窗口。
- 默认只显示 Dashboard / Assessment。
- 勾选 AI Analysis 后才显示 AI Tab。
- 日志必须出现 `Window visible: true` 和非 0 Tab 数。

### 14.7 本轮执行记录：Dashboard 低负载与 AI UI 修正（2026-05-14）

本轮继续执行 14.4 / 14.5 的低风险方案，仍然保持 Qt Widgets，不引入 QML。

#### 14.7.1 已执行代码调整

1. **AI Analysis 纳入 Dashboard Engine Controls**
   - 新增 `Show AI analysis` 复选框。
   - `AI Analysis` Tab 不再固定显示，改由 `m_enableAiCheck` 控制。
   - 默认启动只显示 `Dashboard` 和 `Assessment`，日志验证为 `Initialized with 2 tabs`。

2. **所有可选分析默认关闭**
   - Signaling、Sequence Diagram、Deep Diagnosis、GOP、QoS、SDP、AI 均默认不勾选。
   - `Enable Full Diagnostics` 会一次性打开全部可选页。
   - `Disable Optional Views` 会关闭全部可选页。

3. **AI Analysis 页面 Widgets 美化**
   - 改成滚动页，避免小窗口下控件被压缩。
   - 增加顶部状态条：`AI service not configured`。
   - 分区为 `Provider Configuration`、`Diagnosis Request`、`Evidence Snapshot`、`AI Result`。
   - Provider 输入保留单一可编辑 ComboBox，避免“Name 输入框”和实际保存字段不同步。
   - 删除最后一个 provider 后清空 Base URL、Model、API Key，并恢复默认 timeout / temperature，避免旧配置残留。

#### 14.7.2 发现的新 UI 问题

用户反馈：`RTSP Source` 左上角附近出现乱码/错位，并看到 `AI analysis` 按钮。

复盘原因：

- `Engine Controls` 原来使用两行 `QHBoxLayout`。
- 第二行横向放入 GOP、QoS、SDP、AI、Hide keep-alive 5 个复选框。
- 当右侧 Dashboard 面板宽度被 Splitter 压缩时，Qt 横向布局没有自动换行，控件会挤压或视觉溢出。
- 溢出后看起来像跑到了顶部 `RTSP Source` 区域，造成“左上角乱码/按钮错位”的现象。

最终解决：

- 将 `Engine Controls` 改为稳定的两列 `QGridLayout`。
- `Show AI analysis` 固定在 Engine Controls 内部第 4 行第 1 列。
- Preset 按钮单独放到下一行，并设置 `QSizePolicy::Maximum`，避免按钮挤占复选框布局。

自动化验证坐标：

- `RTSP Source`：`26,45,92,42`
- `Engine Controls`：`932,485,845,217`
- `Show AI analysis`：`948,618,108,20`

结论：`Show AI analysis` 已位于 `Engine Controls` 分组内部，不再覆盖顶部 Source 控制条。

#### 14.7.3 构建和启动验证

验证命令：

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer
```

结果：

- Debug 构建通过。
- `pwsh.exe` 未找到、`VCINSTALLDIR is not set`、OpenSSL backend 跳过是当前环境部署警告，不阻断 exe 生成。
- 启动验证：
  - `MainWindowHandle != 0`
  - `MainWindowTitle = RTSP Protocol Analyzer`
  - `Responding = True`
  - 日志出现 `Window visible: true`
  - 日志出现 `Deferred startup scheduled work complete`

#### 14.7.4 后续防错规则

1. Dashboard 中新增 Engine Controls 项时，不再使用横向堆叠 `QHBoxLayout`。
2. 超过 3 个选项必须使用 `QGridLayout` 或可换行容器。
3. 新增 Tab 控制项必须同时验证：
   - 默认不勾选。
   - 默认不出现在 TabBar。
   - 勾选后出现在 TabBar。
   - 控件坐标落在所属 GroupBox 内。
4. 提交前必须关闭 `RTSPAnalyzer.exe`，避免 PDB 锁导致下一次构建失败。

### 14.8 AI Analysis 可用闭环与 UI 美化记录（2026-05-14）

本轮在前述启动稳定和低负载约束下，继续推进 AI Analysis 的实际可用闭环与界面重排。

#### 14.8.1 已完成能力

1. **Provider 连通性测试**
   - 新增 `Test Connection`。
   - Base URL 按 OpenAI-compatible 规则规范化到 `/v1`。
   - 优先测试 `/v1/models`。
   - 当 `/v1/models` 返回 `404/405` 时，fallback 到 `/v1/chat/completions` 做最小 ping。
   - 解决 `https://vip-sg.freemodel.dev/models` 返回 404 但 CC Switch 可用的问题。

2. **AI 诊断请求执行**
   - `Run Offline Prompt` 已改为 `Run Analysis`。
   - 使用 `/v1/chat/completions` 发送诊断上下文和用户问题。
   - 请求异步执行，不阻塞 UI。
   - 分析请求最小超时提高到 60000 ms，避免 15 秒本地 abort 导致 `Operation canceled`。
   - 增加 `max_tokens = 900`，避免响应无限变长。

3. **AI 答案复制**
   - 新增 `Copy Answer`。
   - 复制 `AI Result` 当前内容到剪贴板。
   - 空结果时给出状态提示。

4. **AI 页面美化**
   - 按 `17-ai_analysis_ui_plan.md` 的主侧栏方案重排。
   - 左侧 Sidebar：`Evidence Snapshot`、`Provider Configuration`。
   - 右侧 Main Workspace：`AI Result` 作为主要阅读区，底部为浮动感输入区。
   - 移除原先 2x2 GroupBox 堆叠感，改用 QFrame 卡片和轻量 QSS。
   - 保持 Qt Widgets，不引入 QML。

#### 14.8.2 当前 AI 可见数据范围结论

当前 AI **不能获取全部视频数据、全部数据包、完整网络抓包和完整解码帧数据**。

当前 `buildAiContextSnapshot(false)` 提供的是 bounded 诊断摘要，主要包含：

- 目标 RTSP URL（敏感信息会脱敏）。
- 当前状态文本。
- QoS 样本数量。
- GOP 样本数量。
- 最近最多 20 条异常快照。
- 最多 4000 字符的 signaling shadow excerpt。
- 明确限制：音频只有 metadata，没有音频 decode/playback pipeline。

因此，当前 AI 适合回答：

- RTSP 信令是否正常。
- SDP / codec / transport 配置是否可疑。
- 当前摘要中的异常、QoS/GOP 概览。
- 基于已有证据的下一步排查建议。

当前 AI 不适合声称已经完整分析：

- 全量 RTP packet。
- 全量 video frame / NALU 时间线。
- 完整网络抓包。
- 完整 FFmpeg 解码日志。
- 音频播放或音频解码质量。

该限制是有意保留的：避免启动和请求路径过重，避免把大量包/帧数据直接塞进 LLM。后续如果要提升覆盖范围，应做“摘要聚合层”，而不是直接导出全量数据。

#### 14.8.3 本轮提交

RTSP-Analyzer 子仓库：

- `369293b feat(ai-ui): add manual provider connection test`
- `1834aac fix(ai-ui): align provider connection test with openai compatible paths`
- `701cf2e feat(ai-ui): run chat completion analysis from diagnostic context`
- `4d78445 fix(ai-ui): avoid premature analysis request timeout`
- `bae90b2 feat(ai-ui): add copy answer action`
- `aa1c10c refactor(ai-ui): restyle analysis tab as sidebar workspace`

验证命令：

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer -- /m:1
```

验证结果：

- Debug 构建通过。
- `pwsh.exe` 未找到、`vcpkg.applocal.log` 路径、`VCINSTALLDIR is not set` 仍属于当前构建环境警告，不阻断 exe 生成。

#### 14.8.4 后续建议

下一阶段不应直接把“所有数据包/所有视频帧”塞给 AI，而应补一个 bounded context builder：

1. `session_summary`：URL、状态、duration、codec、resolution、fps。
2. `score_summary`：Assessment / Compliance / Transport / Codec 分数。
3. `qos_summary`：最近窗口的 loss、jitter、bitrate、RTT、packet totals。
4. `gop_summary`：最近 GOP 长度、IDR 数、稳定性。
5. `signaling_summary`：方法序列、状态码、关键 header、失败点。
6. `sdp_summary`：video/audio media、payload type、control URL、warnings。
7. `top_anomalies`：按严重度排序的 bounded 异常。
8. `limitations`：清楚声明未包含全量 packet/frame/audio decode。

---

### 14.9 本轮执行记录：播放卡顿与 Debug 稳定性优化（2026-05-14）

本轮按“小步编译、适时 git”执行，只处理长时间运行后视频解码/显示卡顿和日志刷屏问题，不扩展 AI 或音频功能。

#### 14.9.1 已执行代码调整

1. **视频输出限速到显示节奏**
   - `RTSPPlayerController::readLoop()` 仍持续解码和统计，但 RGB 转换/Qt 帧回调最多约 15 FPS。
   - 避免 2560x1440 HEVC 每帧都做 RGB24 转换、跨线程拷贝、QImage 拷贝和 QLabel 缩放。

2. **复用 RGB buffer**
   - 原逻辑每个显示帧 `av_malloc` / `av_free` 一次。
   - 现改为按需扩容复用，降低长时间播放的堆分配抖动和碎片压力。

3. **降低 `sws_scale` 成本**
   - 实时显示路径从 `SWS_BICUBIC` 改为 `SWS_FAST_BILINEAR`。
   - 这是显示预览路径，不改变诊断统计口径。

4. **UI 只在新帧或尺寸变化时重绘**
   - `VideoRenderWidget` 增加 dirty 标记。
   - Timer 可以高频检查，但无新帧时不再重复 `QPixmap::fromImage()` 和 `scaled()`。

5. **Probe 高频日志采样**
   - `ProbeClient` 对 `FrameHeader` / `QDataStream` 接收日志改为前 5 条 + 每 500 条采样。
   - 避免每包 `qDebug()` 写入 `rtsp_analyzer.log`，减少磁盘 I/O、log tailer 压力和 UI 抖动。

6. **Qt Debug 日志降低同步 flush**
   - `customMessageHandler()` 对 debug 日志改为每 100 条 flush，一般 warning/error 仍立即 flush。
   - 避免高频 debug 日志把 UI 和分析线程拖慢。

#### 14.9.2 编译与启动验证

验证命令：

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer
```

结果：

- Debug 构建通过。
- 中间出现一次 Windows `min/max` 宏与 `std::min/std::max` 冲突，已修复为 Windows 安全写法。
- `pwsh.exe` 未找到、`VCINSTALLDIR is not set`、OpenSSL backend 跳过仍是当前环境部署警告，不阻断 exe 生成。
- 启动烟测通过：`MainWindowHandle != 0`、`MainWindowTitle = RTSP Protocol Analyzer`、`Responding = True`。

#### 14.9.3 发现并规避的问题

- 编译前存在一个不响应的 `RTSPAnalyzer.exe`，会导致 PDB/EXE 锁和编译超时。
- 日志显示运行期间 `ProbeClient` 高频输出包头日志，这是长期卡顿和日志膨胀的重要诱因。
- 后续性能优化应继续优先处理“高频路径少做事”：包级 UI 刷新、日志、图表刷新、AI Context 预览都必须 bounded。

#### 14.9.4 下一步建议

1. 增加播放统计面板里的 dropped-display-frame 计数，区分“解码帧”和“显示帧”。
2. 对 Deep Diagnosis / Probe 包表做更严格的批量刷新和可见页懒刷新。
3. 长流压测时记录 10 分钟以上的 CPU、内存、日志增长和 UI 响应状态。
4. 不在 Debug 长流压测时开启全部可选 Tab；默认继续只保留 Dashboard / Assessment。

---

### 14.10 本轮执行记录：AI Context 运行时、Chat 验证与模型发现（2026-05-14）

本轮继续按“小步编译”推进 AI Analysis 的可用性问题，重点处理 `/models` 通过但 `/chat/completions` 401 的误判、AI Context 可读性、运行时信息和模型选择体验。

#### 14.10.1 已执行代码调整

1. **模型输入控件升级**
   - 将 `m_aiModelInput` 文本框替换为可编辑 `QComboBox`。
   - 保留手动输入特殊模型 ID 的能力。
   - 在模型下拉旁新增 `Refresh` 按钮，用当前 Base URL/API Key 请求 OpenAI-compatible `/v1/models`。
   - 解析 `data[].id` 并填充模型列表，当前手动输入值不会被丢失。

2. **配置联动**
   - Provider 配置保存当前选中模型。
   - 同步保存已发现模型列表 `models`。
   - 切换 Provider 或下次启动加载配置时，自动恢复模型下拉内容和当前模型。

3. **连接验证修正**
   - `Test Connection` 不再把 `/models` HTTP 200 当作最终成功。
   - 现在 `/models` 结果只作为诊断信息，随后必须执行最小 `/chat/completions` ping。
   - 当 `/models` 成功但 chat 失败时，UI 会明确提示 chat endpoint failed，避免 Run Analysis 时才暴露 401。

4. **AI Context 预览**
   - 将 `Evidence Snapshot` 重命名为 `AI Context`。
   - 侧栏预览改为人类可读摘要，包含 Session、Data Sources、Key Evidence、Limitations。
   - `Copy Context` / `Export Context` 仍使用完整 bounded JSON。

5. **运行时与事件时间线**
   - 顶部指标增加 `Runtime`，显示当前 RTSP 会话运行时长。
   - AI Context 增加 active URL、running 状态、started_at、elapsed 时间。
   - 增加 bounded event timeline，记录 session start/stop、SDP parsed、connection status、anomaly、AI request/response/failure。
   - 高频 info 事件做 10 秒节流，事件总量限制为 200 条。

#### 14.10.2 编译验证

验证命令：

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer -- /m:1
```

验证结果：

- Debug 构建通过。
- 仍存在当前环境既有警告：`pwsh.exe` 未找到、`VCINSTALLDIR is not set`、OpenSSL backend 跳过、部分 PDB 警告。
- 这些警告不阻断 `RTSPAnalyzer.exe` 生成。

#### 14.10.3 后续建议

1. 将模型刷新按钮进一步替换为标准 reload icon，仅保留 tooltip，减少文字占位。
2. 增加模型刷新成功后的自动保存提示，避免用户忘记点击 Save。
3. 对 `/models` 返回的 owner/capability 字段做可选展示，区分 chat model、embedding model 和 rerank model。
4. 增加真实 Provider 的 UI 级回归验证：models 200 + chat 401、models 404 + chat 200、models 200 + chat 200 三种路径。

---

### 14.11 本轮执行记录：AI Context 预览滚动保护（2026-05-14）

用户反馈 AI Context 自动刷新会抢占滚轮，导致无法下拉查看其它内容；同时摘要预览看起来比之前 JSON 少，容易误以为发送给 AI 的数据也变少。

已调整：

1. AI Context 自动预览刷新最多 5 秒一次。
2. 当用户把 AI Context 滚动条拉离底部时，自动刷新会跳过，不再 `setPlainText()` 重置滚动位置。
3. AI Context 预览顶部增加说明：侧栏是 condensed summary，Send / Copy Context / Export Context 使用完整 bounded JSON。
4. Debug 构建验证通过。

结论：

- 侧栏显示变少是预览摘要化，不是发送给 AI 的完整上下文变少。
- `HTTP 401 Unauthorized - Invalid token` 是服务商 chat endpoint 鉴权失败，说明当前 API key 或模型权限对 `/v1/chat/completions` 不可用；这与本地是否构建出 AI Context 是两件事。

---

### 14.12 本轮执行记录：聊天清理、沉浸聊天与 401 诊断文案（2026-05-14）

用户反馈聊天记录需要一键清理，并希望 AI Analysis 能进入只保留对话区的沉浸聊天模式；同时当前 Provider 出现 `/models` 成功但 `/chat/completions` 401。

已调整：

1. Chat History 顶部在 `Export Chat History` 旁新增 `Clear` 按钮。
2. `Clear` 会清空当前对话并同步清空本地 `QSettings` 持久化聊天记录。
3. Chat History 顶部新增 `Immersive` 按钮。
4. 进入沉浸聊天后隐藏顶部控制栏、左侧视频区域、AI Context/Provider 侧栏，并自动切到 AI Analysis 页。
5. 再次点击 `Exit Immersive` 恢复原布局。
6. `/models` 成功但 chat 401 的提示改得更直接：这是当前 API key 或选中模型没有 `/v1/chat/completions` 权限，不是本地 AI Context 缺失。

验证：

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer -- /m:1
```

结果：

- Debug 构建通过。
- 一次构建失败是因为运行中的 `RTSPAnalyzer.exe` 锁住输出 exe，关闭进程后重跑通过。

---

### 14.13 本轮执行记录：全局沉浸模式与视频预览暂停优化（2026-05-14）

用户确认沉浸模式更适合作为全局工作区能力，而不是只属于 AI Chat；同时要求沉浸时隐藏视频但继续保证诊断数据。

已调整：

1. 将 `Immersive` 从 AI Chat Header 移到顶部公共控制栏。
2. 沉浸模式进入后只隐藏左侧视频区域，不再隐藏 AI Tab 内部的 AI Context、Provider Configuration 和 Chat History。
3. 进入沉浸时自动切到 AI Analysis 页，退出时恢复左右分栏。
4. 顶部公共指标区去掉重复的 `PPS / Bitrate / Loss / Jitter`，只保留跨页面必要的 `Runtime`。
5. 视频隐藏时调用 `VideoRenderWidget::setPreviewSuspended(true)`：
   - 停止视频预览刷新 timer。
   - 跳过 UI 线程里的 `QImage.copy()`、`QPixmap::fromImage()` 和缩放显示。
   - 不停止 RTSP 播放、解码、Probe、QoS、GOP/NALU、AI Context 数据采集。

验证：

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer -- /m:1
```

结果：

- Debug 构建通过。
- 当前环境仍有既有部署警告：`pwsh.exe` 未找到、`VCINSTALLDIR is not set`、OpenSSL backend 跳过；不阻断 exe 生成。

---

### 14.14 本轮执行记录：顶部公共指标与遮盖修复（2026-05-14）

用户反馈 `Loss / Bitrate / Jitter` 仍应与 `Runtime` 放在同一公共区域，同时顶部部分内容存在遮盖，四个数据的样式需要统一。

已调整：

1. 顶部公共指标恢复为同一组 pill：
   - `Runtime`
   - `Loss`
   - `Bitrate`
   - `Jitter`
2. 四个指标统一宽度、内边距、左右对齐方式和 value 区域宽度。
3. `Recent` 历史下拉和 `Capture NIC` 下拉增加最大宽度，避免挤压右侧按钮和状态。
4. `Live Status` badge 增加可用宽度，降低状态文本被截断/遮盖的概率。

验证：

```powershell
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug --target RTSPAnalyzer -- /m:1
```

结果：

- Debug 构建通过。
- 仍有既有部署警告：`pwsh.exe` 未找到、`VCINSTALLDIR is not set`、OpenSSL backend 跳过、PDB 警告；不阻断 exe 生成。

---

## 9. 最终判断

`08-vall-video.md` 是长期能力池，不是近期执行清单。`07-AI-Analysis-Tab-RAG-Architecture-Proposal.md` 的方向正确，但必须先落到“结构化上下文”和“证据可溯源”上。当前项目最需要的不是堆新功能，而是把已有诊断能力变成稳定、可导出、可复用、可解释的事实层。

音频功能当前应后移；AI 功能应分阶段推进；所有新增能力都必须围绕现有确定性分析结果编排，避免重复评分、重复 Tab 和重型 UI。

---

## 15. 交接状态（给下一位 Agent，2026-05-15 更新）

> 本节是“直接执行视图”。下一位 agent 可以先读本节，再按“15.4 下一步执行清单”推进。

### 15.1 已完成（当前仓库状态）

1. **Phase 0 / 执行纪律与基线治理：已完成**
   - 单仓收敛已完成（子仓历史已导入主仓）。
   - `docs_cowokr` 已作为文档 SSOT。
   - 已建立并落地提交前门禁脚本与 hooks。

2. **Phase 1 / 上下文统一与导出边界：已完成（MVP）**
   - AI Context 已形成 bounded 输出思路并落地到 UI/导出链路。
   - 报告链路与上下文快照已可用于 AI 消费，不走全量包导出。

3. **Phase 2 / 视频诊断必要增强：部分完成**
   - GOP/NALU/RTCP/QoS 证据增强已推进（见 14.x 执行记录）。
   - 仍未进入重型视频质量评估（PSNR/SSIM/VMAF）和宏块级分析（符合本报告“后移”策略）。

4. **Phase 3 / AI Context 与离线辅助：已完成（MVP）**
   - 已有可复制/导出的 AI Context。
   - 已有运行时、事件时间线、限制声明（limitations）等可解释字段。

5. **Phase 4 / AI Analysis Tab 壳层：已完成**
   - AI Analysis Tab 已落地并可启用/禁用。
   - 已完成 UI 重排、沉浸模式、聊天清理/复制、连接测试与模型列表刷新。
   - 已处理 `/models` 成功但 chat 失败的文案与判定路径。

6. **Harness 工程闭环：已完成（v2）**
   - 强制脚本：`check_large_files`、`sync_architecture`、`check_docs_sync`、`doc_gardening`、`repo_size_check`。
   - 文档治理与中英文 Playbook 已落地。
   - 仓库历史已瘦身并强推成功，防止大文件回弹规则已生效。

### 15.2 未完成（明确后续项）

1. **Phase 2 深化（可做）**
   - 进一步标准化 video evidence 的字段口径（尤其导出一致性）。
   - 增补更多“诊断可解释字段”而不引入重型计算。

2. **Phase 5 / 外部 AI 服务与 RAG：未完成**
   - 当前仍以本地上下文和 OpenAI-compatible 调用为主。
   - 未完成独立 RAG 服务的稳定上线与治理。

3. **Phase 6 / 音频与 A/V Sync：未完成**
   - 音频播放链路、音频解码质量分析仍未进入执行。
   - 仅保留 metadata / 占位与限制声明。

4. **Gitee 远端强门禁：部分受限**
   - 由于 `Gitee Go` 付费限制，远端“必过流水线”不可完全依赖。
   - 当前以本地强门禁为主，远端通过流程约束补足。

### 15.3 风险与约束（下一位 Agent 必读）

1. 不要把 `build/`、日志、二进制重新纳入版本控制。
2. 禁止绕过大文件门禁脚本，防止仓库体积再次爆炸。
3. AI 结果仍是解释层，不可覆盖确定性评分口径。
4. 音频链路仍属后置，除非用户明确给出真实音频需求和验收标准。

### 15.4 本轮执行清单（2026-05-15 已关闭）

1. `[x]` `feat(ai-context): normalize evidence schema for export and ui preview parity`
   - 已新增 `evidence_schema`、`evidence_summary` 和结构化 signaling evidence。
   - AI Context 侧栏预览改为读取同一套 evidence summary，避免 UI 预览与导出 JSON 字段漂移。
2. `[x]` `feat(ai-ui): add explicit confidence/source blocks in diagnosis result cards`
   - AI 回复卡片新增本地生成的 Confidence 与 Sources 区块。
   - 来源基于当前 bounded AI Context，不让 AI 输出覆盖确定性评分口径。
3. `[x]` `refactor(export): align markdown/json/ai-context field names and units`
   - JSON 导出新增 `schema_version`、`unit_conventions` 和 snake_case 兼容字段。
   - Markdown 报告补充统一单位说明，QoS/packet/NALU 表头显式标注单位。
4. `[x]` `docs(todo): update phase progress and close completed check items in this file`
   - 本节已更新为已关闭状态，并记录本轮提交与验证。

每次提交前必须执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_large_files.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/sync_architecture.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_docs_sync.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/doc_gardening.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/repo_size_check.ps1
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug
```

提交约束：
- 一个 commit 只允许一个业务主题。
- 任一检查或编译失败时，禁止 push。

### 15.5 本轮提交与验证记录（2026-05-15）

本轮严格按 15.4 推进，同时先处理一个阻断门禁的前置构建问题：当前本地 `third_party/ffmpeg/lib` 只有 `.def`，没有 `.lib`，且 `third_party/ffmpeg/bin` 缺少运行时 DLL。为保证 Debug 构建门禁可执行，CMake 已改为从 `.def` 生成 MSVC import libs，并仅在 DLL 存在时复制运行时 DLL。

已提交：

```text
30e82b0 fix(build): tolerate generated ffmpeg import libs
9d21ac5 feat(ai-context): normalize evidence schema for export and ui preview parity
aa5ce78 feat(ai-ui): add explicit confidence source blocks in diagnosis result cards
202c39b refactor(export): align markdown json ai context field names and units
9c6bd26 docs(governance): record feedback closure guardrails
<this commit> docs(todo): update phase progress and close completed check items
```

每个提交前均执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_large_files.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/sync_architecture.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_docs_sync.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/doc_gardening.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/repo_size_check.ps1
cmake --build D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\build --config Debug
```

验证结果：

- `check_large_files.ps1`：通过。
- `sync_architecture.ps1`：已更新架构 manifest，条目数 190。
- `check_docs_sync.ps1`：通过。
- `doc_gardening.ps1`：已生成巡检报告。
- `repo_size_check.ps1`：通过，`size-pack` 当前约 401.65 MiB。
- Debug 构建：通过，生成 `build/Debug/RTSPAnalyzer.exe`。

已知环境警告：

- `pwsh.exe` 未找到、`VCINSTALLDIR is not set`、OpenSSL backend 跳过仍为当前环境部署警告，不阻断 Debug 构建。
- 当前仓库不包含 FFmpeg runtime DLL；如果要直接启动 `RTSPAnalyzer.exe`，仍需补齐 `third_party/ffmpeg/bin/avcodec-62.dll`、`avformat-62.dll`、`avutil-60.dll`、`swscale-9.dll`、`swresample-6.dll` 或让运行环境能解析这些 DLL。
