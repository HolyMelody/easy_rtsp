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

## 需求发起规范（给 Agent）
每次需求必须包含以下最小字段：
1. 目标（要完成什么）
2. 范围（允许改哪些，不允许改哪些）
3. 现状（已完成/未完成）
4. 验收标准（功能、构建、文档、产物）
5. 约束（依赖、兼容、时效）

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
