# Harness 工程落地手册（中文版，可复用）

## 目标
在任意项目里建立可持续的 AI/Harness 闭环，保证：
- 代码与文档一致
- 大文件不回流污染仓库
- 每次 agent 执行都有可追溯产物

## 总体原则
1. 文档单一事实源（SSOT）：统一到一个 docs 根目录。
2. 规则写成脚本和门禁，不靠记忆。
3. 每次 agent 执行都跑全套检查，不按周、不按里程碑。
4. 注释策略：少而准，默认英文，强调意图与约束。
5. 文档上下文控制：长文必须压缩为“执行视图 + 历史归档”双层结构。

## 标准目录建议
- `docs_cowokr/Architecture/`
- `docs_cowokr/governance/`
- `docs_cowokr/changelog/`
- `artifacts/ui/`
- `artifacts/logs/`
- `artifacts/metrics/`
- `artifacts/traces/`

## 每次 Agent 执行的强制流程
在提交/推送前，必须依次执行：
1. `scripts/check_large_files.ps1`
2. `scripts/sync_architecture.ps1`
3. `scripts/check_docs_sync.ps1`
4. `scripts/doc_gardening.ps1`
5. `scripts/repo_size_check.ps1`

并且：
- 相关文档必须在同一改动范围内同步更新。
- 不允许用“只改代码不改文档”绕过架构变化。
- 对非 trivial 问题，必须在 `docs_cowokr/changelog/LESSONS_LEARNED.md` 回填复盘条目。
- 独立脚本尽量并行跑，不要一条一条慢跑。
- 只有存在真实依赖时才串行，例如先 `sync_architecture` 再 `check_docs_sync`。
- 编译门禁保留最小有效范围，但不要把必须执行的编译拆成多次微小运行。

## 需求发起规范（给 Agent）
日常任务不用填复杂角色表，默认按 `代理` 执行。

只有以下高风险任务才需要你明确写 `全权代理`：
1. 改治理规则
2. 改 `hooks`
3. 改仓库结构
4. 删除目录
5. 历史重写

其余任务直接发需求即可，默认依赖 `git` 做兜底回滚。

建议使用模板：
- `docs_cowokr/governance/templates/TASK_INPUT_TEMPLATE.md`

## 代码与文档关系（实用规则）
1. 只改实现细节、不影响对外行为：
- 以 Git commit 追溯为主
- 文档可不改或仅改 changelog

2. 影响架构/流程/模块边界/协议/使用方法：
- 必须同时更新文档
- 必须更新 `file_manifest.json` 与相关架构文档

3. 高价值实践：
- commit message 引用文档路径
- 文档可选引用关键 commit id
- 形成代码 <-> 文档双向追溯

## 单人开发最简执行法
- 不直接 `git push`
- 固定先跑 5 个脚本再提交推送
- 发现仓库体积异常，优先清理历史中的二进制与构建产物

## 验收清单
- [ ] hooks 生效（pre-commit/pre-push）
- [ ] 大文件门禁可拦截
- [ ] docs 同步门禁可拦截
- [ ] 每次 agent 执行都生成巡检与体积报告
- [ ] 架构文档可用于下一个项目复用
- [ ] 每个任务收口必须符合 `docs_cowokr/governance/ACCEPTANCE_GATE.md`
- [ ] 每个非 trivial 问题都完成反馈闭环记录（工具调用、环境判断、风险决策、复用指令）
- [ ] 注释策略执行到位（只写高价值注释，源代码注释默认英文）
- [ ] 长文已执行压缩/拆分（CURRENT + HISTORY），交接默认指向执行视图
- [ ] 已明确并维护“不可压缩清单”，压缩时不丢失工具调用、环境判断、风险决策、验收结论、迁移结论等高价值事实

---

## 本项目实战约束全集（强制）

以下条款来自本项目实战，后续 agent 必须遵守。

### A. 执行与提交强制流程（每次 agent 执行都必须）

在 commit / push 之前，必须按顺序执行：

1. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_large_files.ps1`
2. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/sync_architecture.ps1`
3. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check_docs_sync.ps1`
4. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/doc_gardening.ps1`
5. `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/repo_size_check.ps1`
6. `cmake --build D:\\WJH\\Learn\\EasyPlayer\\EasyPlayer-RTSP-Win\\build --config Debug`

任何一步失败：禁止 commit、禁止 push。

执行效率要求：
- 独立检查脚本可以并行执行时就并行执行。
- 只在有前后依赖时才串行执行。
- 不要把本可以一次跑完的检查拆成多次单条命令。
- 编译只保留必要次数和最小有效范围，不做重复微编译。

### B. Git 提交粒度与追溯规则

1. 一个 commit 只允许一个业务主题（禁止“代码+架构+UI+AI+构建”混杂提交）。
2. 影响架构/流程/边界/协议/使用方法时，必须同步更新文档。
3. 文档变更要与代码变更同一提交范围，禁止“后补文档”。
4. commit message 建议引用文档路径；文档可选引用关键 commit id，形成双向追溯。

### C. 文档与代码关系（硬规则）

1. 仅实现细节变更且不影响外部行为：
- 以 Git 提交追溯为主
- 文档可不改或只改简短 changelog

2. 影响架构、流程、模块边界、协议、使用方法：
- 必须更新 `docs_cowokr/Architecture/file_manifest.json`
- 必须更新相关 `Architecture/*.md` 与治理文档

3. 需求发起必须结构化：
- 使用 `docs_cowokr/governance/templates/TASK_INPUT_TEMPLATE.md`
- 缺少范围或验收标准时，不得直接进入实现

4. 任务发起最简法：
- 不必列出所有目标文件。
- 只要说清楚“目标是什么”“什么丢了/变了”“按什么规则放回去”。
- 例如：`后端旧的执行计划文档遗失了，请重写项目框架，并按治理规则放到正确的 docs 目录。`
- agent 应自动依据 `DOC_POLICY` 和 `TASK_NAVIGATION` 推断落点。
- 如果任务涉及架构、流程或目录结构，必须同步更新 `file_manifest.json` 和相关治理/架构文档。

### D. 仓库体积与大文件防回弹

1. 禁止把构建产物、日志、二进制、抓包再次纳入版本库历史。
2. `.gitignore` 与 `check_large_files.ps1` 必须长期生效。
3. 若仓库体积异常增长，优先处理历史污染（必要时重写历史）。
4. 每次 agent 执行都生成 `repo_size_report`，并落在 `docs_cowokr/changelog/`。

### E. UI / 观测证据要求

1. 涉及 UI 变更，必须产出截图证据到 `artifacts/ui/`。
2. 涉及网络/性能/探测链路，必须提供日志或指标证据（`artifacts/logs|metrics|traces`）。
3. AI 输出必须带证据引用，不得覆盖确定性评分口径。

### F. AI 与功能边界

1. AI 是解释层，不是事实计算层。
2. 当前音频链路后置：无明确业务需求和验收标准时，不进入音频播放/音频质量分析大改。
3. 新能力优先复用现有 Deep/Assessment/GOP/QoS/SDP 结果，禁止平行口径重复建设。

### G. 平台限制与应对（单人开发）

1. 如无 Gitee Go / 远端强门禁，默认采用“本地 hooks 强门禁”。
2. 不依赖周周期；改为“每次 agent 执行都执行全套门禁”。
3. 禁止常态化使用 `--no-verify`；仅在工具兼容故障排障时临时使用并记录原因。
4. 日常任务默认交给代理执行，只有高风险任务才显式要求全权代理。
5. 高风险范围包括治理、hooks、仓库结构、目录删除、历史重写。

### I. 注释策略（效率与准确率）

1. 只在以下场景写注释：
- 非直觉业务规则
- 性能/线程/时序约束
- 协议兼容坑点
- 方案取舍原因

2. 禁止注释：
- 对显而易见代码做逐行翻译
- 冗长、容易过期的大段解释

3. 语言规范：
- 源代码注释默认英文（避免编码问题、提升跨 agent 复用）
- 文档可中文

### J. 文档膨胀与上下文压缩（强制）

1. 当治理/计划/执行报告超过约 800 行时，必须拆分：
- `*_CURRENT.md`：当前执行视图（短、准、可直接执行）
- `*_HISTORY.md`：历史背景与长叙述（归档）

2. 每个长文必须保留顶部三段：
- `TL;DR`
- `Current Status`
- `Next Actions`

3. 交接规则：
- 下一位 agent 默认先读 `*_CURRENT.md` 或文档中的“交接状态”节。
- 禁止要求下一位 agent 从头阅读全部历史长文后再执行。

4. 稳定性规则：
- 保持文档路径和核心标题稳定，提升缓存命中和检索准确率。
- 旧内容优先归档，不随意删除可追溯信息。

### K. Cache / Context 方法论

1. 这里的 `cache` 指：
- AI 反复处理同一项目时，能继续命中相同路径、相同标题、相同主题结构。
- 命中越高，越容易复用前一轮结论，成本越低。

2. 这里的 `context` 指：
- 当前任务要求 agent 同时携带多少有效事实。
- 上下文越少，越不容易丢焦点、越省 token。

3. 提升 cache 命中的做法：
- 保持文件路径稳定
- 保持标题稳定
- 一个提交只做一个主题
- 任务描述尽量短且结构化
- 长文按 CURRENT/HISTORY 拆分

4. 降低 context 成本的做法：
- 只传目标、变化点和约束
- 不重复列出所有文件
- 不把历史背景塞进每次新任务
- 优先让 agent 读 SSOT 和任务导航页

### L. 低成本执行理论（项目落地版）

1. 单主题任务与单主题提交：
- 一次执行只聚焦一个域（UI / 后端 / 文档 / 治理）。
- 一个 commit 只对应一个业务主题。

2. 稳定路径与稳定标题：
- 非必要不改文档路径和标题。
- 路径稳定优先于“看起来更优雅”的频繁重命名。

3. 渐进式读取：
- 先读入口页和任务导航，再读深层文档。
- 禁止每次执行先全量读取大文档集合。

4. Hotset 优先：
- 每个任务维护 20-40 个高频文件 hotset。
- 阻塞前不扩展到全仓扫描。

5. 上下文裁剪阀门：
- 不做预算熔断。
- 只要线程历史过长或上下文明显膨胀，就先做压缩快照再继续执行。

6. 证据先行：
- 先看截图/日志/指标，再读大段源码。
- 先把证据归纳为事实，再进入改动。

7. 小模型分流 + 大模型决策：
- 小模型做路由/检索/压缩。
- 大模型只做关键设计判断和代码修改。

8. 模式债回收：
- 复发问题必须进入 `LESSONS_LEARNED.md`。
- 能脚本化的约束立即转成门禁，避免再次靠口头提醒。

### M. 多线程并行任务路由（适配当前项目）

1. 线程标签：
- 会话启动时标注任务域：`[UI]`、`[BACKEND]`、`[DOCS]`、`[GOVERNANCE]`。

2. 路由规则：
- `[UI]` 线程默认只加载 `RTSP-Analyzer/src/ui/`、相关 analysis 接口和 UI 文档。
- `[BACKEND]` 线程默认只加载 `RTSP-Analyzer - back/src/` 与协议边界文档。
- `[DOCS]` 线程默认只加载 `docs_cowokr/**` 与脚本门禁说明。
- `[GOVERNANCE]` 线程默认只加载 `docs_cowokr/governance/**` 与 `AGENTS.md`。
- 发现跨域批量扫描时默认熔断，请求不外发；仅在明确授权时放行。

3. 共享静态知识基座：
- 全线程共享低变更知识：`AGENTS.md`、`DOC_POLICY`、`TASK_NAVIGATION`、`file_manifest.json` 结构说明。
- 共享基座按固定版本窗口更新，避免每个线程重复构建全量上下文。

4. 会话滚动压缩：
- 线程历史达到阈值时，自动将早期轮次压缩为 `State Snapshot`。
- 快照必须包含：当前状态、阻塞点、下一步、证据链接。

### H. 反馈闭环（彻底版）

每次“出问题 -> 修问题”后，必须补全这 4 类信息，写入 `LESSONS_LEARNED.md`：

1. **Agent 工具调用记录**
- 例如：历史重写、强推、跳过 hook、大规模文件操作、构建系统重配。
- 必填：动作、原因、风险、回滚方案、结果。

2. **环境判断**
- 必选：`DEV_LOCAL` / `PROD_LIKE_REPO` / `PROD_ENV`。
- 非 `DEV_LOCAL` 场景必须补风险说明。

3. **生产风险决策**
- 低/中/高风险分级。
- 高风险动作必须有备份分支和回滚路径。

4. **下次复用指令**
- 明确告诉下一位 agent：遇到同类问题先看什么、先跑什么、避免什么。
