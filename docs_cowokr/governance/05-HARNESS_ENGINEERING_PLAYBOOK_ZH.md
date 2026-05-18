# Harness 工程落地手册（中文版，可复用）

## 目标
建立低上下文成本的 AI/Harness 闭环。

## 核心结构
- 一个 docs 根目录。
- 一个短输入模板。
- 一个确定性的导航入口。
- 一个极简 lessons 文件。
- 一个事件快照式进展记录。

## 落地步骤
1. 只保留一个 docs 根。
2. 保留 `Architecture/`、`governance/`、`todo/`、`summary/`、`changelog/`。
3. 把 lessons 和 task navigation 作为第一入口。
4. active 文档保持短且稳定。
5. 生成报告放到 `artifacts/archive/`。

## Agent 契约
1. 默认使用结构化短请求。
2. 先读 lessons，再读 task navigation，再读 overview/map。
3. 只加载直接依赖链。
4. 不要对未变化的历史反复总结。
5. 只有 goal、blocker、scope 变化时才刷新快照。

## 检查
1. 提交/推送前先跑仓库检查。
2. 架构或流程变更必须同步 docs 和 manifest。
3. 非 trivial 问题必须写 lessons。

## 上下文策略
- 优先 hot files，不读全量语料。
- 优先稳定标题，不频繁重命名。
- 优先小文件和直接依赖，不做宽扫描。
- 优先单主题任务和单主题提交。

## 验收
- harness 入口顺序确定。
- lessons 保持紧凑。
- 导航保持稳定。
- 总结只做快照。
