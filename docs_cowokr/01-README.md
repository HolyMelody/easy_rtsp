# docs_cowokr

统一文档根目录（Single Source of Truth）。

## Structure
- `Architecture/`: AI 快速理解与低 token 导航文档。
- `frontend/`: 前端域文档入口与迁移索引，入口文件为 `01-FRONTEND_INDEX.md`。
- `backend/`: 后端域文档入口与迁移索引，入口文件为 `01-BACKEND_INDEX.md`。
- `adr/`: 架构决策记录。
- `changelog/`: 文档与架构变更记录。
- `governance/`: 文档治理规范与检查流程。

## Migration Policy
- 旧目录已完成迁移并删除，不再作为活跃来源。
- 新增/更新文档统一写入 `docs_cowokr`。
- 历史文档通过索引引用，不重复拷贝。
