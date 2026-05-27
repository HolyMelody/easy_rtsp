# RTSP Analyzer - 部署和打包指南

## 📦 打包方案

### 方案 A: 完整源码包（推荐用于开发者）

**文件结构：**
```
EasyPlayer-RTSP-Win-v1.0.0-source.zip
├── scripts/
│   ├── run.bat                    ← Windows 用户双击启动
│   ├── run.ps1                    ← PowerShell 启动脚本
│   ├── bootstrap-and-run.ps1      ← 完整启动脚本（自动安装依赖）
│   └── create-shortcuts.ps1       ← 创建快捷方式
├── RTSPAnalyzer/
├── RTSPProbe/
├── QUICK_START.md                 ← 快速开始指南
└── README.md                       ← 项目说明
```

**发布方式：**
```bash
# 1. 清理构建文件
rm -r build build_*

# 2. 从 git 提取源码
git archive --format zip --output EasyPlayer-RTSP-Win-v1.0.0-source.zip master

# 3. 验证包内容
unzip -l EasyPlayer-RTSP-Win-v1.0.0-source.zip | head -20
```

**用户使用：**
```
1. 解压 ZIP
2. 双击 scripts/run.bat
3. 按提示完成
```

---

### 方案 B: 预编译二进制包（便携版）

**构建预编译版本：**
```powershell
# 1. 在干净的虚拟机或 CI 环境中编译
.\scripts\bootstrap-and-run.ps1 -SkipBuild -Config Debug

# 2. 收集运行时文件
mkdir -p dist/RTSPAnalyzer
cp build/bin/Release/RTSPAnalyzer.exe dist/
cp build/bin/Release/RTSPProbe.exe dist/     # 如果是后台服务
```

**打包：**
```powershell
# 复制 Qt 运行时库（必须）
$qtPath = "E:\QT\6.11.0\msvc2022_64"
cp "$qtPath\bin\Qt6Core.dll" dist/
cp "$qtPath\bin\Qt6Gui.dll" dist/
cp "$qtPath\bin\Qt6Widgets.dll" dist/
cp "$qtPath\bin\Qt6Network.dll" dist/
cp "$qtPath\bin\Qt6Concurrent.dll" dist/
cp "$qtPath\bin\Qt6WebEngineCore.dll" dist/

# 复制 Wireshark (tshark.exe)
cp "C:\Program Files\Wireshark\tshark.exe" dist/

# 压缩
Compress-Archive -Path dist -DestinationPath EasyPlayer-RTSP-Win-v1.0.0-portable.zip
```

**文件清单：**
```
EasyPlayer-RTSP-Win-v1.0.0-portable.zip
├── RTSPAnalyzer.exe               ← 前端应用
├── RTSPProbe.exe                  ← 后端服务（可选）
├── Qt6*.dll                       ← Qt 运行时库（6 个）
├── tshark.exe                     ← Wireshark 工具
├── plugins/                       ← Qt 平台插件（platforms/, imageformats/）
└── README.txt                     ← 使用说明
```

**用户使用：**
```
1. 解压文件夹
2. 双击 RTSPAnalyzer.exe
3. 完成
```

---

### 方案 C: Windows 安装程序（MSI 或 NSIS）

**使用 NSIS 创建安装程序：**

1. 下载 NSIS: http://nsis.sourceforge.net/
2. 创建 `installer.nsi` 脚本
3. 构建安装程序

**installer.nsi 示例：**
```nsis
; NSIS Installer Script for RTSP Analyzer

Name "RTSP Analyzer v1.0.0"
OutFile "RTSPAnalyzer-v1.0.0-setup.exe"
InstallDir "$PROGRAMFILES\RTSP Analyzer"
LicenseText "License Agreement"

Section "Install"
  SetOutPath "$INSTDIR"
  
  ; Copy executable and dependencies
  File "dist\RTSPAnalyzer.exe"
  File "dist\RTSPProbe.exe"
  File "dist\Qt6*.dll"
  File "dist\tshark.exe"
  File /r "dist\plugins\*.*"
  
  ; Create shortcuts
  CreateDirectory "$SMPROGRAMS\RTSP Analyzer"
  CreateShortCut "$SMPROGRAMS\RTSP Analyzer\RTSP Analyzer.lnk" "$INSTDIR\RTSPAnalyzer.exe"
  CreateShortCut "$DESKTOP\RTSP Analyzer.lnk" "$INSTDIR\RTSPAnalyzer.exe"
  
  ; Add to PATH
  EnvVarUpdate $0 "PATH" "A" "HKLM" "$INSTDIR"
SectionEnd

Section "Uninstall"
  Delete "$INSTDIR\*.*"
  RMDir "$INSTDIR"
  RMDir "$SMPROGRAMS\RTSP Analyzer"
SectionEnd
```

---

### 方案 D: Docker 容器（跨平台）

**创建 Dockerfile：**
```dockerfile
# 多阶段构建
FROM mcr.microsoft.com/windows/servercore:ltsc2022 as builder

# 安装构建工具
RUN powershell -NoProfile -Command \
    Invoke-WebRequest -Uri https://github.com/Kitware/CMake/releases/download/v3.29.0/cmake-3.29.0-windows-x86_64.msi -OutFile cmake.msi; \
    msiexec /i cmake.msi /quiet

# 安装 Qt（从本地或下载）
COPY qt-installer.exe /
RUN /qt-installer.exe --silent

# 复制源码
COPY . /app
WORKDIR /app

# 编译
RUN cmake -B build -G "Visual Studio 17 2022" && \
cmake --build build --config Debug

# 运行时镜像
FROM mcr.microsoft.com/windows/servercore:ltsc2022

COPY --from=builder /app/build/bin/Release/RTSPAnalyzer.exe /app/
COPY --from=builder /Qt/bin/Qt6*.dll /app/
COPY --from=builder /Program Files/Wireshark/tshark.exe /app/

WORKDIR /app
ENTRYPOINT ["RTSPAnalyzer.exe"]
```

**用户使用：**
```bash
docker build -t rtsp-analyzer .
docker run -p 8080:8080 rtsp-analyzer
```

---

## 🚀 CI/CD 自动打包

### GitHub Actions 示例

创建 `.github/workflows/release.yml`：

```yaml
name: Build and Release

on:
  push:
    tags:
      - 'v*'

jobs:
  build:
    runs-on: windows-latest
    
    steps:
      - uses: actions/checkout@v2
      
      - name: Install dependencies
        run: |
          powershell -NoProfile -File scripts/bootstrap-and-run.ps1 -SkipBuild -Config Debug
      
      - name: Build
        run: |
          cmake -B build -G "Visual Studio 17 2022"
          cmake --build build --config Debug
      
      - name: Package portable
        run: |
          mkdir dist
          copy build\bin\Debug\RTSPAnalyzer.exe dist\
          # ... copy Qt DLLs, Wireshark ...
          powershell Compress-Archive -Path dist -DestinationPath RTSPAnalyzer-portable.zip
      
      - name: Create Release
        uses: actions/create-release@v1
        env:
          GITHUB_TOKEN: ${{ secrets.GITHUB_TOKEN }}
        with:
          tag_name: ${{ github.ref }}
          release_name: Release ${{ github.ref }}
          files: |
            RTSPAnalyzer-portable.zip
            RTSPAnalyzer-setup.exe
```

---

## 📊 推荐选择

| 用户类型 | 方案 | 优点 | 缺点 |
|---------|------|------|------|
| 内部开发者 | A（源码包） | 代码可见，易修改 | 需要编译环境 |
| QA/测试 | B（便携版） | 无需安装，即用 | 体积大（~500MB） |
| 最终用户 | C（MSI 安装） | 专业，易卸载 | 开发成本高 |
| 生产部署 | D（Docker） | 环境隔离，可扩展 | 需要容器支持 |

---

## 版本标记和发布流程

```bash
# 1. 确保所有测试通过
./scripts/check_large_files.ps1
./scripts/sync_architecture.ps1
./scripts/check_docs_sync.ps1

# 2. 提交变更
git add .
git commit -m "v1.0.0 release"

# 3. 创建 tag
git tag -a v1.0.0 -m "Release v1.0.0"

# 4. 推送到远程
git push origin main
git push origin v1.0.0

# 5. GitHub/Gitee 自动触发 CI/CD 打包和发布
```

---

## 📝 README 模板

发布包中应包含 README.md：

```markdown
# RTSP Analyzer v1.0.0

快速启动流媒体协议分析工具

## 快速开始

### 仅需一步！

```powershell
# 方法 1: 双击启动
double-click scripts/run.bat

# 方法 2: PowerShell
.\scripts\run.ps1
```

## 系统要求

- Windows 10/11 64-bit
- 4GB RAM 最低，8GB 推荐
- 300MB 硬盘空间

## 功能

- RTSP 流分析
- 数据包捕获和解析
- 性能报告导出

## 文档

- [快速启动指南](QUICK_START.md)
- [用户手册](docs/USER_GUIDE.md)
- [API 文档](docs/API.md)

## 问题反馈

提交 Issue: https://github.com/your-org/EasyPlayer-RTSP-Win/issues
```

---

## 🔒 签名和验证

对于生产级发布，添加代码签名：

```powershell
# 获取签名证书（必须）
$cert = Get-PfxCertificate -FilePath "your-cert.pfx"

# 签名可执行文件
Set-AuthenticodeSignature -FilePath dist/RTSPAnalyzer.exe -Certificate $cert

# 验证签名
Get-AuthenticodeSignature dist/RTSPAnalyzer.exe
```
