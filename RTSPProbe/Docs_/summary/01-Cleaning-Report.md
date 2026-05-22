# RTSP-Analyzer 大清洗工作总结 (Purge Summary)

## 1. 清理范围 (Scope of Cleanup)
已完成对原项目“全量单体架构”的彻底解构，移除了所有与前端 UI、视频播放及业务逻辑相关的代码，将项目转型为纯粹的**后端探针 (Probe)**。

### 1.1 移除的组件
*   **UI 框架层**：彻底删除 `src/ui` 目录（含 `RTSPAnalysisPage`, `SequenceDiagramWidget` 等）。
*   **视频渲染层**：移除 FFmpeg 渲染组件及 `VideoRenderWidget`。
*   **业务逻辑层**：删除 `src/application` 目录（含播放控制器）。
*   **前端工具层**：删除 `src/hub` 目录。
*   **冗余资源**：清理 `resources` 文件夹及旧的 `main.cpp`、`test_env.cpp`。

### 1.2 保留的核心解析引擎
*   **协议解析器**：迁移至 `src/probe/engine`，包含 RTP, RTCP, SDP, NALU 解析。
*   **抓包引擎**：保留并优化了基于 TShark 的异步抓包逻辑。
*   **公共契约**：建立 `src/common/Protocol.h` 作为双端通讯的唯一准则。

## 2. 基础设施重建 (Infrastructure Rebuilt)
*   **双目标构建**：CMakeLists.txt 现已重构，仅支持 `RTSPProbe` 目标的构建。
*   **通信框架**：初步实现基于 TCP Loopback 的 `ProbeControlCenter`，支持多客户端连接。
*   **编译验证**：`RTSPProbe` 目标在移除 FFmpeg 链接后已成功通过 MSVC 2022 编译。

## 3. 当前工程纯净度
目前 `src` 目录下仅包含：
1.  `probe/`：后端核心逻辑。
2.  `common/`：跨进程协议。
3.  `analysis/`：核心数据模型。
4.  `infrastructure/logging/`：高性能日志。
5.  `utility/`：基础工具。

---
*编制：RTSP-Analyzer 架构组*
*日期：2026-04-25*
