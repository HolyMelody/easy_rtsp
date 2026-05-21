# RTSP Analyzer 项目 (RTSP Analyzer)

基于 Qt 6 的图形化 RTSP 流分析平台。

## 1. 项目结构

- **[RTSP-Analyzer](./RTSP-Analyzer)**: 前端分析器，提供完整的 RTSP 流诊断和分析功能。

---

## 2. 前端分析器 (RTSP-Analyzer)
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

## 3. 常见问题
- **缺失 DLL**: 确保 `CMAKE_PREFIX_PATH` 指向正确的 Qt 安装目录。
- **TShark 错误**: 请确保已安装 Wireshark 并将安装路径添加到系统 PATH 环境变量中。
