# 开源库与工具集成实战指南 (2.0版)

## 1. 核心工具链 (外部调用)

### 1.1 TShark (Wireshark 命令行版)
- **本地位置**: `C:\Program Files\Wireshark\tshark.exe` (需确保在 PATH 中)
- **调用方式**: 
    - 使用 `QProcess` 异步调用。
    - **核心逻辑**: 当用户点击“深度分析”时，调用 TShark 解析当前会话的抓包文件（pcap），并将 JSON 结果映射回 UI。
- **集成价值**: 提供权威的协议 Dissector，无需自研复杂的 RTCP 或特定厂家私有头解析。

### 1.2 Npcap (底层抓包驱动)
- **参考物料位置**: `Reference/npcap-sdk`
- **物理集成**: 
    - 将 SDK 的 `Include` 文件夹内容复制到 `src/third_party/npcap/include`。
    - 将 `Lib` 文件夹内容复制到 `src/third_party/npcap/lib`。
- **调用方式**: 
    - C++ 链接 `wpcap.lib`，实现原始套接字抓取。
- **目的**: 观察 FFmpeg 过滤掉的“坏包”，分析网络层重传和拥塞。

---

## 2. 嵌入式开源库 (代码搬迁至主项目)

### 2.1 h264bitstream (NALU 语义解析)
- **参考物料位置**: `Reference/h264bitstream-master`
- **集成准则**: **严禁**直接引用 `Reference` 路径中的 `.h` 或 `.c`。
- **物理搬迁**:
    - 将 `h264_stream.c/h`, `h264_sei.c/h`, `h264_avcc.c/h` 完整复制到 `src/third_party/h264bitstream/`。
- **调用方式**: 
    - 用于解析 SPS (NAL Type 7)，提取 Profile/Level/宽高/帧率限制。
    - 结果展示在 NALU 详情弹窗中。

### 2.2 ECharts / D3.js (Web 可视化库)
- **资源位置**: 
    - `src/ui/web/assets/echarts.min.js`
    - `src/ui/web/assets/d3.min.js`
- **集成方式**: 
    - 由 Cascade (AI) 直接下载最新版本代码并写入文件系统。
    - 也可以从 `Reference` 中提取。
- **调用方式**: 
    - `QtWebEngine` 加载 `analyser_view.html`，通过 `QWebChannel` 实现 C++ 与 JS 的双向数据交互。

---

## 3. 开发准则
1. **代码物理隔离**: `Reference` 目录仅作为离线物料，不参与编译。任何代码改动必须发生在 `src/third_party` 或主 `src` 目录下。
2. **源码注释**: 拷贝的代码必须保留原作者 License 和 GitHub 链接。
3. **环境隔离**: 所有的库依赖需在 `CMakeLists.txt` 中使用相对路径定位到 `src/third_party`，确保克隆代码后开箱即用。

