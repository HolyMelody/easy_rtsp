# RTSP Analyzer - 一键启动指南

## 🚀 最快上手（3 步）

### 方法 1: 双击启动脚本
```
scripts/run.ps1 → 双击 → 按 'y' → 等待编译完成
```

### 方法 2: PowerShell 命令
```powershell
# 基础启动（Release 模式，推荐）
.\scripts\run.ps1

# 调试模式
.\scripts\run.ps1 -Config Debug

# 跳过依赖检查（环境已准备好）
.\scripts\bootstrap-and-run.ps1 -SkipDeps

# 跳过编译（使用已编译的二进制）
.\scripts\bootstrap-and-run.ps1 -SkipBuild
```

### 方法 3: 创建桌面快捷方式
```powershell
.\scripts\create-shortcuts.ps1
```
然后双击桌面上的 `RTSP-Analyzer.lnk`

---

## 📋 脚本都做了什么？

### bootstrap-and-run.ps1（主脚本）

**依赖检查（自动下载/安装）：**
- ✓ CMake 3.23+
- ✓ Visual Studio 2022 + Build Tools
- ✓ Qt 6.11.0 (MSVC 2022 64-bit)
- ✓ Wireshark 4.2.2 + TShark

**编译流程：**
1. 清理旧的 build 文件
2. CMake 配置（生成 Visual Studio 项目文件）
3. 并行编译（4 核）
4. 验证输出二进制

**启动应用：**
- 设置 PATH 环境变量（包含 Wireshark）
- 启动 RTSPAnalyzer.exe

---

## ⏱ 预期耗时

| 场景 | 耗时 |
|------|------|
| 首次运行（完整安装） | 45-90 分钟 |
| 第二次运行（只编译） | 3-5 分钟 |
| 修改代码后重新编译 | 1-3 分钟 |
| 使用 -SkipBuild（跳过编译） | <1 分钟 |

---

## 🔧 参数详解

### bootstrap-and-run.ps1

```
-SkipDeps
  跳过依赖检查和安装（环境已准备好时使用）

-SkipBuild
  跳过编译，直接启动已编译的二进制文件
  用途：快速验证或再次启动应用

-Config [Debug|Release]
  编译配置，默认为 Release
  Debug 会保留符号表，便于调试但体积大

-RepoRoot <path>
  项目根目录（通常自动检测，无需指定）
```

### run.ps1

```
-Config [Debug|Release]
  传递给 bootstrap-and-run.ps1
```

---

## ❓ 常见问题

### Q1: 脚本卡在"Installing MSVC"不动
**A:** MSVC 安装需要 20-30 分钟，请耐心等待。可打开任务管理器查看 vs_installer.exe 的进度。

### Q2: "Qt not found"错误
**A:** Qt 需要手动通过图形界面安装（许可证原因）。脚本会打开 Qt Online Installer，选择：
- Custom Installation → Qt 6.11.0 → MSVC 2022 64-bit
- 安装路径：`E:\QT`

### Q3: Wireshark 安装失败
**A:** 检查是否已安装旧版本。卸载旧版后重试，或手动下载：
https://www.wireshark.org/download/

### Q4: 编译报错 "CMake not found"
**A:** CMake 已安装但未在 PATH 中。重启 PowerShell 或手动添加：
```powershell
$env:PATH = "C:\Program Files\CMake\bin;$env:PATH"
```

### Q5: RTSPAnalyzer.exe 无法启动
**A:** 查看 `logs/` 目录下的日志文件，常见原因：
- Wireshark/TShark 未在 PATH 中（脚本应该已设置）
- 缺少 Qt DLL（检查 Qt 安装路径）

---

## 🛠 手动故障排查

### 完整编译一次
```powershell
cd D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win
cmake -B build -G "Visual Studio 17 2022"
cmake --build build --config Release --parallel 4
.\build\bin\Release\RTSPAnalyzer.exe
```

### 验证依赖
```powershell
cmake --version          # 检查 CMake
qmake --version          # 检查 Qt
tshark --version         # 检查 Wireshark
cl.exe /?                # 检查 MSVC（需在 VS 命令行中）
```

### 清理并重新开始
```powershell
Remove-Item -Recurse -Force build
Remove-Item -Recurse -Force build_*
.\scripts\bootstrap-and-run.ps1
```

---

## 📦 依赖安装位置

| 工具 | 默认位置 |
|------|---------|
| CMake | `C:\Program Files\CMake` |
| Qt 6.11.0 | `E:\QT\6.11.0\msvc2022_64` |
| Wireshark | `C:\Program Files\Wireshark` |
| MSVC 2022 | `C:\Program Files\Microsoft Visual Studio\2022` |
| 下载缓存 | `%LOCALAPPDATA%\RTSP_Analyzer_Deps` |

---

## 🚀 CI/CD 集成

对于 GitHub Actions/Gitee CI，可简化为：
```yaml
- name: Build RTSP Analyzer
  run: |
    powershell -NoProfile -ExecutionPolicy Bypass `
      -File scripts/bootstrap-and-run.ps1 `
      -SkipDeps  # CI 环境已预装
```

---

## 💡 开发工作流

**日常开发：**
```powershell
# 1. 修改代码
# 2. 快速编译并启动
.\scripts\bootstrap-and-run.ps1 -SkipDeps

# 3. 或者只编译，不启动（开发者自己打开 IDE）
cmake --build build --config Debug --parallel 4
```

**发布前完整验证：**
```powershell
# 清空旧构建，完整编译
Remove-Item -Recurse -Force build
.\scripts\bootstrap-and-run.ps1 -Config Release
```

---

## 📞 需要帮助？

- 脚本问题：检查 `build/` 下的 CMake 日志
- 编译错误：查看 `build/CMakeFiles/CMakeError.log`
- 运行时错误：查看 `logs/` 目录

