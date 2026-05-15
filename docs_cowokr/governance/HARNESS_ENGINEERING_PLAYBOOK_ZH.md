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
