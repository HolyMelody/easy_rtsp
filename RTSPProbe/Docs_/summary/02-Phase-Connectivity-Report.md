# RTSP-Analyzer 开发阶段性总结 (Phase 1: Architecture & Connectivity)

## 1. 核心进展 (Milestones)
*   **架构彻底解耦**：从单体 UI 应用成功转型为 **Probe-Hub 双进程架构**。物理清除了所有前端 UI、视频播放及业务控制器代码。
*   **后端探针成型**：`RTSPProbe` 进化为具备 CLI 交互能力的极客工具，支持 Banner 显示、彩色日志及参数启动。
*   **双协议栈服务**：
    *   **TCP (9999)**：面向 Hub 的高性能二进制数据流服务。
    *   **HTTP (8080)**：面向用户的实时 HTML 实验室报告服务。
*   **自动化部署**：接入 `windeployqt`，解决了脱离 IDE 无法运行的 DLL 依赖问题。

## 2. 遇到的问题与错误 (Issues Encountered)

### 2.1 运行时环境问题
*   **错误表现**：执行 `RTSPProbe.exe` 后“什么都没有”，进程瞬间退出。
*   **原因分析**：典型的 Windows 缺少 Qt 运行时 DLL（退出码 `0xC0000135`）。
*   **解决过程**：最初尝试手动拷贝，后改为在 `CMakeLists.txt` 中配置 `POST_BUILD` 自动部署。

### 2.2 控制台显示问题
*   **错误表现**：控制台颜色代码（ANSI Escaped）显示为乱码或无颜色，Banner 效果打折。
*   **原因分析**：Windows CMD 默认未开启虚拟终端处理（Virtual Terminal Processing）。
*   **解决过程**：通过调用 Windows API `SetConsoleMode` 强制开启模式，确保了极客配色的正确呈现。

### 2.3 编译占用冲突
*   **错误表现**：`LINK : fatal error LNK1168: 无法打开 ... RTSPProbe.exe 进行写入`。
*   **原因分析**：程序正在运行中，Windows 文件系统锁定导致无法覆盖安装。
*   **解决过程**：引入 `taskkill` 自动清理脚本，实现“一键关闭旧进程+编译+启动”的顺滑流程。

## 3. 经验总结 (Best Practices)

### 3.1 路径管理
*   **错误做法**：使用相对路径生成 HTML 报告。
*   **改进做法**：在后端启动时锁定 `QCoreApplication::applicationDirPath()`，确保报告生成位置绝对可靠且可预测。

### 3.2 可视化策略
*   **经验**：在后端开发初期，不要死等前端联调。通过 **“实时 HTML 快照 + HTTP Server”** 的方式，后端可以独立完成“自证式”的可视化。

## 4. 下步计划 (Next Steps)
*   **RTCP 闭环**：实现 RTT 和实时抖动计算的算法注入。
*   **码流画像**：在 HTML 报告中增加基于 FFmpeg 的 SPS/PPS 深度解析。
*   **多客户端支持**：优化 TCP Server，支持多个 Hub 同时订阅分析流。

---
*编制：RTSP-Analyzer 核心组*
*日期：2026-04-25*
