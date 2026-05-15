# RTSP Analyzer 稳定性与 SDP 翻译修复报告 (Sprint 2 补丁阶段)

## 1. 概述
在 Sprint 2 编码健康度评估开发过程中，遇到了严重的 UI 无响应、程序崩溃以及 SDP 翻译丢失问题。通过多轮调试，定位并解决了由于线程冲突、Qt 元类型未注册以及 UI 主线程过度负载导致的系统不稳定性。

## 2. 核心问题与解决方案

### 2.1 UI 界面“未响应” (Deadlock & Threading)
- **现象**: 点击“开始分析”或接收到 SDP 后，UI 界面彻底卡死，无法切换标签页。
- **根本原因**: 
    1. **信令处理死锁**: `RTSPAnalyzerThread::updateSDPInfo` 在持有互斥锁的情况下发出 `sdpParsed` 信号，触发 UI 线程同步回调 `updateScores`，后者反向调用 `getSignalingRecords` 尝试获取同一把锁，导致 ABBA 式死锁。
    2. **信令更新负载**: `onSignalingRecordCaptured` 每秒触发数十次，每次都强制执行 WebEngine 重绘序列图和复杂的评分计算，淹没了 UI 事件循环。
- **修复措施**: 
    - **锁分离**: 在 `updateSDPInfo` 中先释放互斥锁再发出信号。
    - **UI 去抖动**: 移除信令回调中的重量级更新操作，改用 2 秒周期性定时器 (`m_periodicUpdateTimer`) 更新评分和序列图。

### 2.2 程序随机崩溃 (Qt MetaType Missing)
- **现象**: 程序在分析过程中突然退出，尤其是在跨线程传递 SDPInfo 或 NALUInfo 时。
- **根本原因**: `SDPInfo`、`NALUInfo`、`RTPStats` 等自定义结构体未在 Qt 元类型系统中注册，QueuedConnection 在跨线程序列化这些对象时导致非法访问。
- **修复措施**: 
    - 在 `RTSPDataModels.h` 和 `NALUParser.h` 中添加 `Q_DECLARE_METATYPE`。
    - 在 `main.cpp` 中显式调用 `qRegisterMetaType`。

### 2.3 视频播放与渲染性能优化
- **现象**: 开启分析后 CPU 占用率飙升，UI 操作极其迟缓。
- **修复措施**: 
    - **降低刷新率**: 视频渲染由 30fps 降低至 15fps。
    - **优化缩放算法**: `Qt::SmoothTransformation` 修改为 `Qt::FastTransformation`，极大减少 1080p 视频渲染时的 CPU 负担。
    - **内存拷贝优化**: 使用更高效的数据同步策略，避免每帧进行不必要的全量深拷贝。

### 2.4 SDP 翻译丢失
- **现象**: SDP 翻译区域显示为空或刷新不及时。
- **修复措施**: 
    - 重构了 `RTSPPlayerController` 的 SDP 捕获逻辑，不再依赖 FFmpeg 的日志拦截，而是直接从 `AVFormatContext` 的 `sdp_info` 中提取。
    - 通过回调函数机制确保 SDP 数据能 100% 送达 UI。

## 3. 结果验证
- **测试环境**: `rtsp://192.168.2.107:554/main`
- **运行状态**: 程序可持续稳定运行 5 分钟以上，CPU 占用稳定，UI 交互流畅。
- **功能状态**: SDP 翻译正确显示（H.264 High Profile 4.1），信令记录完整，各维度评分实时更新。

## 4. 下一步计划 (Sprint 3 预告)
- [ ] 导出报告样式优化：支持 PDF 和 HTML 格式。
- [ ] 历史记录回放：支持分析本地录制的 pcap/rtp 码流。
- [ ] NALU 泳道图增强：支持手动缩放与关键帧过滤。
