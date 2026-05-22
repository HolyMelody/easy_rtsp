# RTSP Analyzer

专业的RTSP协议分析工具，用于诊断、调试和分析RTSP流媒体会话。

## 功能特性

### 核心分析功能
- **信令捕获与解析** - 实时捕获RTSP信令交互（OPTIONS, DESCRIBE, SETUP, PLAY, PAUSE, TEARDOWN等）
- **SDP解析与翻译** - 解析SDP协议并翻译为可读格式
- **RTP统计** - 实时统计RTP丢包率、抖动、码率、RTT等关键指标
- **异常检测** - 自动检测协议违规、网络异常、SDP错误等问题
- **合规性评分** - 基于RFC 2326等标准进行协议合规性评分
- **传输健康评分** - 评估传输层健康状态（平滑度、丢包率、抖动等）

### 可视化展示
- **信令时序图** - 使用Mermaid生成交互时序图
- **QoS曲线图** - 实时显示丢包率、抖动、码率变化曲线
- **评分仪表盘** - 直观展示合规性和传输健康评分
- **详细数据表格** - 信令记录、SDP详细信息、RTP统计数据

### 报告导出
- **JSON格式** - 导出完整的分析数据为JSON格式
- **Markdown格式** - 导出为可读的Markdown报告

## 项目结构

```
RTSP-Analyzer/
├── src/
│   ├── analysis/              # 核心分析模块
│   │   ├── RTSPAnalyzerThread.cpp/h    # RTSP分析线程
│   │   ├── RTSPHeaderParser.cpp/h      # RTSP头解析器
│   │   ├── RTSPDataModels.h            # 数据模型定义
│   │   ├── SDPParser.cpp/h            # SDP解析器
│   │   ├── SDPTranslator.cpp/h        # SDP翻译器
│   │   ├── ComplianceScorer.cpp/h     # 合规性评分
│   │   ├── TransportHealthScorer.cpp/h # 传输健康评分
│   │   └── ReportExporterJson.cpp/h   # JSON报告导出
│   ├── ui/
│   │   ├── qt/                # Qt Widget UI
│   │   │   └── RTSPAnalysisPage.cpp/h
│   │   └── qml/               # QML UI (可选)
│   │       └── RTSPAnalysisController.cpp/h
│   ├── infrastructure/        # 基础设施
│   │   ├── logging/          # 日志系统
│   │   │   └── Logger.cpp/h
│   │   └── network/          # 网络模块
│   │       ├── HttpClient.cpp/h
│   │       ├── ConnectionMonitor.cpp/h
│   │       └── SocketManager.cpp/h
│   └── utility/              # 工具类
│       ├── string/           # 字符串工具
│       │   └── StringUtil.cpp/h
│       └── time/             # 时间工具
│           └── TimeUtil.cpp/h
├── resources/
│   └── qml/                  # QML资源文件
│       └── analysis/
├── third_party/
│   ├── qcustomplot/          # 图表库
│   └── ffmpeg/              # FFmpeg库
├── CMakeLists.txt           # CMake构建配置
└── README.md                # 项目说明
```

## 依赖项

- **Qt 6.11.0** (Widgets, Concurrent, Network, PrintSupport, WebEngineWidgets)
- **FFmpeg** (avcodec, avformat, avutil, swscale, swresample)
- **QCustomPlot** - 用于QoS曲线图绘制

## 构建说明

### 前置条件
1. 安装Qt 6.11.0 (MSVC 2022 64位)
2. 安装CMake 3.23或更高版本
3. 安装Visual Studio 2022
4. FFmpeg库已包含在项目中（位于 `third_party/ffmpeg` 目录）

### 构建步骤（Windows）

```powershell
# 1. 进入项目根目录
cd D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\RTSP-Analyzer

# 2. 创建构建目录（如果不存在）
if (-not (Test-Path build)) {
    mkdir build
}

# 3. 进入构建目录
cd build

# 4. 配置CMake（根据实际Qt安装路径调整CMAKE_PREFIX_PATH）
cmake .. -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="E:/QT/6.11.0/msvc2022_64"

# 5. 编译Release版本
cmake --build . --config Release

# 6. 复制Qt DLL到Release目录（如果尚未复制）
Copy-Item "E:\QT\6.11.0\msvc2022_64\bin\Qt6*.dll" "Release\"

# 7. 复制Qt平台插件
New-Item -ItemType Directory -Path "Release\platforms" -Force | Out-Null
Copy-Item "E:\QT\6.11.0\msvc2022_64\plugins\platforms\*.dll" "Release\platforms\"

# 8. 运行程序
cd build\Release
.\RTSPAnalyzer.exe
```

### 快速启动

如果已经编译过，直接运行：

```powershell
cd D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\RTSP-Analyzer\build\Release
.\RTSPAnalyzer.exe
```

### 调试信息

程序输出调试信息到终端和日志文件：
- **终端**：实时调试输出
- **日志文件**：`rtsp_analyzer.log`位于可执行文件相同目录

调试信息包括：
- UI按钮点击事件
- RTSP连接状态
- 信令捕获记录
- SDP解析和翻译
- RTP/RTCP包处理
- FFmpeg日志回调

如果遇到问题，请查看终端输出和`rtsp_analyzer.log`文件。

## Troubleshooting

### Program fails to start

**Problem**: Double-clicking `RTSPAnalyzer.exe` shows no window or crashes immediately.

**Solution**: Run from command line to see error messages:
```powershell
cd D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\RTSP-Analyzer\build\Release
.\RTSPAnalyzer.exe
```

Common issues:
- Missing Qt DLLs - Copy Qt DLLs to Release directory (see build step 6)
- Missing platform plugins - Create `platforms` folder and copy Qt platform DLLs (see build step 7)
- FFmpeg DLLs not found - CMake should automatically copy them, check if they exist in Release folder

### "Unable to open RTSP connection" error

**Problem**: Clicking "Start Analysis" shows "Unable to open RTSP connection".

**Possible causes**:
- Invalid RTSP URL format (must start with `rtsp://`)
- Network connectivity issues
- RTSP server not responding
- Firewall blocking connection

**Solution**:
1. Verify RTSP URL format: `rtsp://<host>:<port>/<path>`
2. Check network connectivity: `ping <host>`
3. Test RTSP URL with VLC Media Player or FFmpeg:
   ```bash
   ffplay rtsp://<host>:<port>/<path>
   ```
4. Check `rtsp_analyzer.log` for detailed error messages

### No data displayed in UI

**Problem**: Connection succeeds but no signaling records, SDP, or QoS data appears.

**Possible causes**:
- FFmpeg log callback not capturing RTSP signaling
- RTSP server using non-standard protocol
- Network buffering issues

**Solution**:
1. Check `rtsp_analyzer.log` for FFmpeg callback messages
2. Look for "FFmpeg log callback called" messages
3. Verify RTSP server compatibility
4. Try different RTSP URL if available

### Multiple clicks causing crashes

**Problem**: Rapidly clicking "Start Analysis" multiple times causes program to crash.

**Solution**: This issue has been fixed. The program now uses atomic flags to prevent concurrent analysis starts. If you still experience crashes:
1. Wait for current analysis to stop before starting new one
2. Check `rtsp_analyzer.log` for error messages
3. Report the issue with log file contents

### Compilation errors

**Problem**: CMake configuration or build fails.

**Common errors**:
- `Qt6 not found` - Check Qt installation path in CMAKE_PREFIX_PATH
- `avcodec.lib not found` - Ensure FFmpeg libraries exist in `third_party/ffmpeg/lib`
- `LNK1104: cannot open file` - Kill running RTSPAnalyzer.exe process:
  ```powershell
  Get-Process | Where-Object {$_.ProcessName -eq "RTSPAnalyzer"} | Stop-Process -Force
  ```

**Solution**:
1. Verify Qt installation path matches CMAKE_PREFIX_PATH
2. Ensure FFmpeg libraries are present in `third_party/ffmpeg/lib`
3. Clean build directory and rebuild:
   ```powershell
   cd build
   Remove-Item -Recurse -Force *
   cmake .. -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="E:/QT/6.11.0/msvc2022_64"
   cmake --build . --config Release
   ```

## 使用方法

1. 启动RTSP Analyzer
2. 在URL输入框中输入RTSP流地址
3. 点击"开始分析"按钮
4. 查看实时分析结果：
   - **信令标签页** - 查看RTSP信令交互记录
   - **SDP标签页** - 查看SDP解析和翻译结果
   - **QoS标签页** - 查看实时QoS统计曲线
   - **评分标签页** - 查看合规性和传输健康评分
   - **序列标签页** - 查看信令时序图
5. 点击"导出"按钮导出分析报告

## 技术架构

### 核心模块
- **RTSPAnalyzerThread** - 使用FFmpeg的AVIO回调机制捕获RTSP数据
- **RTSPHeaderParser** - 解析RTSP协议头和消息
- **SDPParser** - 解析SDP协议格式
- **ComplianceScorer** - 基于RFC标准进行合规性评分
- **TransportHealthScorer** - 计算传输层健康指标

### 数据模型
- **RTSPSession** - RTSP会话上下文
- **SignalingRecord** - 单次信令交互记录
- **SDPInfo** - SDP解析结果
- **RTPStats** - RTP统计信息
- **ComplianceScore** - 合规性评分
- **TransportHealthScore** - 传输健康评分

### UI架构
- **RTSPAnalysisPage** - 主分析页面（Qt Widget）
- **RTSPAnalysisController** - QML控制器（可选）
- QCustomPlot用于绘制QoS曲线图

## 开发计划

- [ ] 添加命令行模式支持
- [ ] 支持批量分析多个RTSP流
- [ ] 添加PCAP文件导入功能
- [ ] 支持更多导出格式（PDF、HTML）
- [ ] 添加自动诊断建议
- [ ] 支持自定义评分规则

## 许可证

本项目基于原EasyPlayer-RTSP项目开发，遵循相应的开源许可证。

## 联系方式

如有问题或建议，请联系开发团队。
