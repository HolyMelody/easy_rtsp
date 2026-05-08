# RTSP Analyzer 项目合集 (RTSP Analyzer Suite)

本项目包含两个核心部分：前端分析器 (`RTSP-Analyzer`) 和 后端探测器 (`RTSP-Analyzer - back`)。

## 1. 项目结构

- **[RTSP-Analyzer](./RTSP-Analyzer)**: 基于 Qt 6 的图形化 RTSP 流分析平台。
- **[RTSP-Analyzer - back](./RTSP-Analyzer - back)**: 后端探测引擎（Probe），负责底层的抓包解析与数据分发。

---

## 2. 前端分析器 (RTSP-Analyzer)

### 环境要求
- **Windows**: 10/11 (x64)
- **Qt**: 6.11.0+ (MSVC 2022)
- **CMake**: 3.23+
- **FFmpeg**: 已内置在 `third_party/ffmpeg`

### 编译指令
1. 打开 `x64 Native Tools Command Prompt for VS 2022`。
2. 进入目录：`cd RTSP-Analyzer`
3. 创建构建目录：`mkdir build && cd build`
4. 配置项目：
   ```bash
   cmake -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="E:/QT/6.11.0/msvc2022_64" ..
   ```
5. 编译项目：
   ```bash
   cmake --build . --config Release
   ```

### 启动指令
1. 进入输出目录：`cd Release`
2. 运行程序：`RTSPAnalyzer.exe`
   - *注意：`windeployqt` 会在编译后自动运行，确保 DLL 完整。*

---

## 3. 后端探测器 (RTSP-Analyzer - back)

### 环境要求
- **Windows**: 10/11 (x64)
- **Qt**: 6.11.0+ (MSVC 2022)
- **TShark**: 需要预装 Wireshark (tshark.exe 在 PATH 中)

### 编译指令
1. 打开 `x64 Native Tools Command Prompt for VS 2022`。
2. 进入目录：`cd "RTSP-Analyzer - back"`
3. 创建构建目录：`mkdir build && cd build`
4. 配置项目：
   ```bash
   cmake -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="E:/QT/6.11.0/msvc2022_64" ..
   ```
5. 编译项目：
   ```bash
   cmake --build . --config Release
   ```

### 启动指令
1. 进入输出目录：`cd  build/Release`
2. 运行探测器：`RTSPProbe.exe`
3. 模拟工具（可选）：
   - `python hub_simulator.py` (模拟后端上报数据)

---

## 4. 常见问题
- **缺失 DLL**: 确保 `CMAKE_PREFIX_PATH` 指向正确的 Qt 安装目录。
- **TShark 错误**: 请确保已安装 Wireshark 并将安装路径添加到系统 PATH 环境变量中。
