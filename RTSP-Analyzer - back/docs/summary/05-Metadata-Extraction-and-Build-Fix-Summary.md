# 阶段总结：Sprint 1 基础元数据提取与环境检测

## 1. 遇到的问题与解决方案

### 1.1 编译路径与第三方库缺失 (Build Path & Dependencies)
- **问题**：CMake 报错找不到 `qcustomplot.h`，且编译器找不到 FFmpeg 头文件（`libavformat/avformat.h`）。
- **原因**：项目结构不匹配。CMake 期望在 `third_party/` 下找到这些库，但实际存放路径在根目录或其他地方。
- **解决方案**：
    - 创建 `third_party/qcustomplot` 并手动迁移 `.h/.cpp` 文件。
    - 使用 Windows `mklink /J` (Junction) 创建软链接，将 `ffmpeg` 目录映射到 `third_party/ffmpeg`，解决头文件引用问题。

### 1.2 FFmpeg 符号与元数据提取
- **问题**：需要从 FFmpeg 的 `AVStream` 和 `AVCodecParameters` 中提取更深层次的流属性。
- **解决方案**：
    - 在 `RTSPPlayerController::playSelfResearch` 中，利用 `avcodec_profile_name` 提取 Profile（如 High/Main）。
    - 提取 Level 并进行浮点转换（如 41 -> 4.1）。
    - 捕获 `extradata`（SPS/PPS）并将其作为 `QByteArray` 存入数据模型。

### 1.3 数据链路连通性
- **问题**：播放器核心（Controller）提取的数据需要跨越多个层级到达分析 UI。
- **解决方案**：
    - 建立了 `RTSPPlayerController (Signal)` -> `VideoRenderWidget (Relay)` -> `RTSPAnalysisPage (UI)` 的信号转发链路。
    - 在 UI 层级增加了 `m_metadataLabel` 用于实时展示这些详细的流参数。

## 2. 当前功能状态
- [x] **数据模型**：`StreamMetadata` 结构体已定义，包含 Codec, Resolution, Profile, Level, FPS, PixFmt, Extradata。
- [x] **提取能力**：FFmpeg 内部参数已成功读出。
- [x] **UI 展示**：NALU 时间线面板上方现在会显示深蓝色的“流格式详情”背景条。
- [x] **稳定性**：解决了 MSVC 乱码和路径缺失导致的构建失败。

## 3. 下一步计划 (Next Steps)
- **环境自检面板 (Environment Self-Check)**：检测系统中是否安装了 Wireshark/TShark 和 Npcap，并显示状态。
- **双 UI 架构初步探索**：引入 `QtWebEngine` 容器，准备集成 ECharts 可视化。
- **异常检测逻辑**：基于提取的 FPS 和 IDR 间隔，开始计算 GOP 稳定性。
