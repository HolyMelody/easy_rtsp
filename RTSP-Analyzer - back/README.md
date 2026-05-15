# RTSP Analyzer - Service Center Edition

专业的 RTSP 协议全栈分析工具，现已升级为高性能实时服务中心架构，支持大规模报文分析、QoS 实时监控与专家系统辅助诊断。

## 🚀 核心架构升级

本项目已从传统的桌面应用升级为 **Probe (探测端) + Hub (中心端)** 的分布式架构：
- **高性能存储**：基于 O(1) 随机访问算法的 `.pdata` 与 `.idx` 存储系统，支持海量报文索引。
- **实时推送流水线**：基于 TCP 二进制协议的高性能数据推送，支持每秒万级报文实时处理。
- **专家系统**：集成自动异常检测（GOP 异常、NAT 拦截、多播协商等）与诊断建议。
- **Web 可视化**：内置实时数据展示页面，支持 PPS、Mbps、Jitter、Loss 及报文详情的实时查看。

## 🛠️ 项目结构

```text
RTSP-Analyzer/
├── src/
│   ├── probe/                 # Probe 探测端核心实现
│   │   ├── CaptureContext     # 捕获上下文管理
│   │   ├── TSharkProcess      # TShark 引擎封装
│   │   ├── PacketIndexer      # 高性能索引存储
│   │   ├── ProbeControlCenter # 服务中心调度
│   │   └── HtmlReportGenerator# Web 报告生成器
│   ├── common/                # 通用协议与数据定义
│   ├── engine/                # 协议解析引擎 (RTP/RTCP/NALU)
│   └── main_probe.cpp         # Probe 端入口
├── build/                     # 构建产物目录
├── hub_simulator.py           # Hub 端模拟器（用于联调测试）
└── CMakeLists.txt             # CMake 构建配置
```

## 📋 依赖项

- **Qt 6.11.0+** (Core, Network)
- **TShark (Wireshark)** - 必须安装，用于核心报文分析
- **FFmpeg 6.0+** - 用于 SPS/PPS 解析与媒体信息提取
- **CMake 3.23+**
- **MSVC 2022** (Windows 64-bit)

## 🏗️ 构建说明 (Windows)

1. **环境配置**：
   - 确保安装了 Wireshark (TShark)。
   - 配置 Qt 6 环境路径。

2. **执行构建**：
   ```powershell
   mkdir build
   cd build
   cmake .. -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="E:/QT/6.11.0/msvc2022_64"
   cmake --build . --config Release --parallel 8
   ```

## 📖 运行与使用方法

### 1. 启动 Probe 端服务
进入构建目录并运行 `RTSPProbe.exe`：
```powershell
cd build\Release
.\RTSPProbe.exe
```
服务默认监听端口：
- **9999**：命令控制端口 (TCP)
- **9998**：高性能数据推送端口 (TCP)
- **8080**：Web 实时报告端口 (HTTP)

### 2. 下发捕获任务
你可以使用内置的模拟器或通过前端发送控制命令。

**使用模拟器快速开始：**
```powershell
python hub_simulator.py
```
*注：模拟器会自动连接 Probe 端，发送 `START_CAPTURE` 命令并维持心跳。*

### 3. 查看分析结果
打开浏览器访问：
[http://127.0.0.1:8080](http://127.0.0.1:8080)

在页面上你可以看到：
- **实时指标**：PPS (每秒包数)、Mbps (当前带宽)、Jitter (抖动)、Loss (丢包率)。
- **专家建议**：系统自动诊断的网络与流媒体异常。
- **报文列表**：实时滚动的报文索引，点击可查看详细解析。
- **网络拓扑**：探测端与流媒体服务器之间的链路状态。

## 🔍 调试与日志
- **终端输出**：Probe 端会输出详细的网卡自动探测、TShark 启动状态及心跳连接日志。
- **日志文件**：`capture_*.pdata` 和 `capture_*.idx` 会在运行目录下生成，记录原始分析数据。

## ⚖️ 许可证
本项目遵循开源许可证，引用请保留原作者信息。
