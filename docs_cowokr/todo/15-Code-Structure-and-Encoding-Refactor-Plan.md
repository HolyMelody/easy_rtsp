# RTSP Analyzer 结构重构与编码规范化方案 (2026-05-11)

## 1. 核心问题深度分析

### 1.1 巨石类问题 (The Monolithic Class)
*   **文件状态**：RTSPAnalysisPage.cpp 已膨胀至约 4000 行。
*   **症状**：职责过载、维护黑洞、编译成本高。AI 在处理此类大文件时极易遗漏关联引用。

### 1.2 编码冲突与乱码 (Encoding Desync)
*   **现象**：UI 乱码，编译触发 C2001（常量中有换行符）错误。
*   **根因**：MSVC 环境下 UTF-8 (无 BOM) 被误判为 GBK；之前的自动化编辑导致字节截断，破坏了引号 " 闭合。

---

## 2. 深度重构方案：分阶段实施计划 (Phased Implementation)

### 第一阶段：基础设施与编码标准化 (Infrastructure & Encoding) - [✅ 已完成]
**目标**：消除编译不稳定性，解决乱码，建立共享上下文。
1.  **统一编码**：强制转换所有 .h/.cpp 为 UTF-8 with BOM。
2.  **提取静态文本**：创建 src/common/UIStringDef.h。
3.  **建立 SessionContext**：创建 src/common/RTSPSessionContext.h。

### 第二阶段：核心逻辑剥离 (Logic Extraction) - [待启动]
### 第三阶段：UI 组件模块化 (UI Componentization)
### 第四阶段：验证与性能优化 (Validation & Cleanup)

---

## 3. 第一阶段执行详报 (Phase 1 Execution Report)

### 3.1 遇到的典型问题
1.  **BOM 转换诱发“隐藏病灶”**：转换后 MSVC 强制按 UTF-8 解析，之前被 GBK 容错掩盖的截断引号立即导致 C2001 编译崩溃。
2.  **工具匹配频繁失效**：edit 工具在处理编码损坏文件时，因行尾不可见占位符或异常换行，导致 old_string 无法匹配。
3.  **脚本执行风险**：尝试用 PowerShell 逐行替换时，受终端输出截断影响，导致代码逻辑被意外“吞噬”。

### 3.2 尝试的方法与解决路径
| 尝试方法 | 结果 | 结论/改进 |
| :--- | :--- | :--- |
| **逐行修补 (Edit Tool)** | ❌ 失败 | 编码截断导致无法精准匹配旧字符串。 |
| **PowerShell Replace** | ❌ 失败 | 跨行匹配受 \r\n 差异影响，且容易误伤逻辑。 |
| **PowerShell 逐行读取重写** | ❌ 失败 | 终端截断导致获取内容不全，重写后文件内容丢失。 |
| **全量读取 + 本地修正 + 重写** | ✅ **成功** | **最终方案**：通过 
ead_file 获取完整源码，本地修复嵌套错误，再用 write_to_file 覆盖。 |

### 3.3 核心修复案例
*   **ReportExporterJson.cpp**: 修复了函数签名被截断以及 exportScores 函数体被错误合并到上层函数的严重逻辑错误。
*   **SDPTranslator.cpp**: 清除了全文 30 多处 GBK 乱码，统一使用 QString::fromUtf8。
*   **VideoRenderWidget.cpp**: 修复了由于中文引号未闭合导致的 6 处编译报错。

### 3.4 阶段性成果
*   **编译验证**：cmake --build build 全量构建通过，Exit Code 0。
*   **代码规范**：所有新增及修改的源文件均符合 UTF-8 with BOM 规范，杜绝乱码再次发生。
*   **基础设施**：UIStringDef.h 和 RTSPSessionContext.h 已为第二阶段的逻辑剥离做好了数据结构准备。


