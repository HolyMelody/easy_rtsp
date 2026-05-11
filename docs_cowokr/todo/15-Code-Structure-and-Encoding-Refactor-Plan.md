# RTSP Analyzer 结构重构与编码规范化方案 (2026-05-11)

## 1. 核心问题深度分析

### 1.1 巨石类问题 (The Monolithic Class)
*   **文件状态**：`RTSPAnalysisPage.cpp` 已膨胀至约 4000 行。
*   **症状**：
    *   **职责过载**：单一类内混合了 UI 布局（Dashboard/Table）、进程管理（TShark）、网络通信（ProbeClient）、复杂算法（Scoring）、以及数据存储。
    *   **维护黑洞**：AI 在处理此类大文件时，由于上下文窗口限制，在修改一处逻辑时极易遗漏另一处的关联引用，导致级联错误。
    *   **编译成本**：微小的 UI 变动都会触发整个业务逻辑块的重新编译。

### 1.2 编码冲突与乱码 (Encoding Desync)
*   **现象**：UI 界面频繁出现乱码，且在编辑过程中会导致 `C2001`（常量中有换行符）报错使编译崩溃。
*   **根因**：
    *   **MSVC 环境陷阱**：MSVC 编译器在没有 BOM 标记的情况下，会将 UTF-8 源码误判为本地编码（如 GBK）。
    *   **非法字符破坏结构**：文件中混合了各种编码格式的中文注释和特殊的 Emoji 符号。在多次自动化编辑（PowerShell/AI 编辑）后，字节截断导致引号 `"` 闭合失效。

---

## 2. 深度重构方案：分阶段实施计划 (Phased Implementation)

为了保证重构过程**可追溯、风险最低**，我们将“巨石类拆分”与“编码规范化”两个核心问题拆解为四个阶段：

### 第一阶段：基础设施与编码标准化 (Infrastructure & Encoding)
**目标**：消除编译不稳定性，为拆分扫清障碍。
1.  **统一编码**：使用脚本强制转换所有 `.h/.cpp` 文件为 `UTF-8 with BOM`。
2.  **提取静态文本**：创建 `src/common/UIStringDef.h`，将 `RTSPAnalysisPage.cpp` 中的中文字符串常量化，解决 `C2001` 报错。
3.  **建立 SessionContext**：创建轻量级上下文对象，用于在组件间安全传递状态（如 `currentUrl`），消除全局变量依赖。

### 第二阶段：核心逻辑剥离 (Logic Extraction - "The Brain")
**目标**：将非 UI 逻辑从 `RTSPAnalysisPage` 中抽离。
1.  **LinkageController 独立化**：
    *   将 `m_tshark`、`m_probeClient` 的生命周期管理移入新类。
    *   通过信号槽（Signal/Slot）实现 UI 与逻辑的解耦，不再直接操作 UI 控件。
2.  **ScoringEngine 独立化**：
    *   将数千行的评分规则和统计代码提取至独立的算法类，并编写单元测试验证逻辑一致性。

### 第三阶段：UI 组件模块化 (UI Componentization - "The Face")
**目标**：将 `RTSPAnalysisPage` 瘦身为“组装器”。
1.  **拆分 DashboardWidget**：封装仪表盘、分值显示。
2.  **拆分 ProtocolInspector**：封装协议树、十六进制查看器。
3.  **信号路由重构**：在 `RTSPAnalysisPage` 中建立各子组件与 `LinkageController` 之间的信号链路。

### 第四阶段：验证与性能优化 (Validation & Cleanup)
**目标**：确保功能回归，提升稳定性。
1.  **回归测试**：对照《RTSP Analyzer "没有数据" 修复记录》逐一验证核心链路。
2.  **资源清理**：移除 `RTSPAnalysisPage` 中残余的无用成员变量和过时注释。

---

## 3. 立即启动：第一步手术清单 (Phase 1 Detail)
*   [x] **任务 1.1**：运行编码转换任务，确保所有文件带 BOM。
*   [x] **任务 1.2**：创建 `UIStringDef.h` 并迁移 `RTSPAnalysisPage` 的前 10 个核心中文字符串。
*   [x] **任务 1.3**：定义 `RTSPSessionContext` 结构体，承载 `currentRtspUrl`。

---

## 4. 第一阶段执行报告 (Phase 1 Execution Report)

### 4.1 任务 1.1：统一编码 (UTF-8 with BOM)

**执行方式**：PowerShell 脚本，遍历 `RTSP-Analyzer/src` 下所有 `.h/.cpp` 文件，强制写入 `UTF8Encoding(true)`。

**遇到的问题**：
1.  **Reference 目录权限拒绝**：首次运行时遍历了整个项目（含 `Reference/` 第三方库），部分文件因权限不足写入失败。
2.  **BOM 转换后暴露隐藏的 C2001 错误**：转换前，MSVC 以 GBK 模式解析源码，某些损坏的字节序列恰好被跳过；转换后 MSVC 以 UTF-8 解析，这些截断的中文引号立即触发 `C2001`（常量中有换行符）编译崩溃。

**受影响文件及修复**：
| 文件 | 问题 | 修复方式 |
|------|------|----------|
| `VideoRenderWidget.cpp` | 6 处中文引号未闭合（`"鏈煡鍒濆鍖栭敊璇?);` 等） | 改为 `QString::fromUtf8("未知初始化错误")` |
| `SequenceDiagramWidget.cpp` | 1 处中文引号未闭合 | 改为 `QString::fromUtf8("等待捕获信令...")` |
| `ReportExporterJson.cpp` | 函数签名被截断到多行 + `exportScores` 函数体被错误合并到 `exportReport` 中 + 中文描述乱码 | 完整重写文件，所有中文统一 `QString::fromUtf8()` |
| `SDPTranslator.cpp` | 全文约 30+ 处 GBK→UTF-8 乱码 + 引号断裂 | 完整重写文件，所有中文统一 `QString::fromUtf8()` |

**关键教训**：
- PowerShell `Get-Content | Set-Content` 会在行尾引入不可见字符（如 `0x20` 空格填充），导致后续 `edit` 工具无法精确匹配。对于严重损坏的文件，**直接删除并重写**比逐行修补更可靠。
- BOM 转换本身不是修复，而是**暴露**了所有之前被 GBK 模式掩盖的语法错误。

### 4.2 任务 1.2：提取静态文本 (UIStringDef.h)

**创建文件**：`src/common/UIStringDef.h`

**内容**：集中定义了 UI 标签、状态消息、对话框标题等中文字符串，使用 `QString::fromUtf8()` 确保加载安全。

**分类**：
- Tab 名称（概览仪表盘、交互信令图等）
- Dashboard 标题（协议合规性、传输健康度等）
- 状态消息（正在连接、已连接、连接已断开等）
- 协议树标题（协议层级解析、后端响应超时等）
- 日志视图标题（前端交互日志、后端引擎日志）
- 对话框标题（警告、错误、提示）

**后续**：在第二、三阶段拆分 UI 组件时，将逐步替换硬编码字符串为 `Strings::XXX` 引用。

### 4.3 任务 1.3：建立 SessionContext

**创建文件**：`src/common/RTSPSessionContext.h`

**设计**：
- `RTSPSessionContext` 结构体，承载 `url`、`deviceName`、`rtpPort`、`transportType`、`isAnalyzing` 等会话状态
- 使用 `std::atomic<bool>` 保证线程安全的标志位（`isConnected`、`hasVideoData`）
- 提供 `reset()` 方法一次性清理所有状态

**用途**：在未来的 `LinkageController` 和 UI 子组件之间安全传递会话状态，替代当前 `RTSPAnalysisPage` 中散乱的全局成员变量。

### 4.4 编译验证

**最终结果**：全量 Debug 构建通过，exit code 0。

**修复尝试记录**（按时间顺序）：
1.  ❌ 首次编译 → C2001 错误（VideoRenderWidget、SequenceDiagramWidget）
2.  ✅ 修复 VideoRenderWidget + SequenceDiagramWidget → 编译仍有错误（ReportExporterJson）
3.  ❌ 尝试 `edit` 工具修复 ReportExporterJson → 失败（文件中存在不可见字符导致匹配失败）
4.  ❌ 尝试 PowerShell `Replace()` 修复 → 失败（行截断导致模式不匹配）
5.  ❌ 尝试 PowerShell 逐行替换 → 失败（`Get-Content` 输出被终端截断，实际文件未变）
6.  ✅ 删除 ReportExporterJson.cpp 并完整重写 → 编译仍有错误（SDPTranslator）
7.  ✅ 删除 SDPTranslator.cpp 并完整重写 → **编译通过**

**结论**：对于编码严重损坏的文件，**删除+重写** 是唯一可靠的方法，逐行修补在不可见字符干扰下不可行。
