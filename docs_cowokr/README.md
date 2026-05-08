# 项目重启与运维计划 (Project Reboot & Maintenance Plan)

本目录存储项目的运维文档、重启计划及修复报告。

## 核心文档导览

### 1. 编译与启动指南
请参考根目录下的 [README.md](../../README.md)。

### 2. 修复报告
- **[RTSP_Analyzer_Fix_Report.md](./summary/RTSP_Analyzer_Fix_Report.md)**: 记录了最近一次针对视频渲染及信令解析的修复细节。

### 3. 技术参考 (Ref)
- **[01-开源集成指南](../RTSP-Analyzer/docs/Ref/01-open-source-integration-guide.md)**: 第三方库集成说明。
- **[02-全量化指标参考](../RTSP-Analyzer/docs/Ref/02-quantization-reference.md)**: QoS 评分逻辑与量化标准。
- **[03-专业术语手册](../RTSP-Analyzer/docs/Ref/03-Terminology-Glossary.md)**: 音视频领域缩略语及项目组件解释。

## 运维任务
- [ ] 定期检查 `rtsp_analyzer.log` 日志大小。
- [ ] 验证 TShark 在不同网卡环境下的抓包稳定性。
- [ ] 更新 FFmpeg 到最新 LTS 版本。
