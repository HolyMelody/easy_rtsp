# 代码审计与清理清单 (Code Audit & Cleanup Checklist)

**审计日期**: 2026-05-21  
**项目**: EasyPlayer RTSP-Win  
**审计范围**: 整个仓库（源码、构建脚本、文档、资源、根目录临时文件）

---

## 📋 执行摘要

| 类别 | 数量 | 风险等级 |
|------|------|--------|
| 明确死文件 | 12 | 低 |
| 明确不可达代码 | 0 | - |
| 临时调试残留 | 6 | 低 |
| 重复/并存实现 | 1 | 中 |
| 未接线 UI / 未使用声明 | 4 | 中 |
| 文档与代码不一致 | 3 | 中 |
| 高风险疑似死代码 | 2 | 高 |
| **总计** | **28** | - |

---

## 🔴 A. 明确死文件 (12项)

### A1. 临时检查文件 (已删除，待清理)
| 路径 | 问题描述 | 证据 | 构建参与 | 运行参与 | 风险 | 建议 | 理由 |
|------|--------|------|--------|--------|------|------|------|
| `temp_check.txt` | 临时检查文件 | git status: D temp_check.txt | 否 | 否 | 低 | 删除 | 已被git标记为删除，无任何引用 |
| `temp_check_2.txt` | 临时检查文件 | git status: D temp_check_2.txt | 否 | 否 | 低 | 删除 | 已被git标记为删除，无任何引用 |
| `temp_check_3.txt` | 临时检查文件 | git status: D temp_check_3.txt | 否 | 否 | 低 | 删除 | 已被git标记为删除，无任何引用 |
| `temp_check_4.txt` | 临时检查文件 | git status: D temp_check_4.txt | 否 | 否 | 低 | 删除 | 已被git标记为删除，无任何引用 |
| `temp_hex.txt` | 临时十六进制转储 | git status: D temp_hex.txt | 否 | 否 | 低 | 删除 | 已被git标记为删除，无任何引用 |
| `temp_report_full.txt` | 临时报告文件 | git status: D temp_report_full.txt | 否 | 否 | 低 | 删除 | 已被git标记为删除，无任何引用 |

### A2. 原始实现备份文件 (已删除，待清理)
| 路径 | 问题描述 | 证据 | 构建参与 | 运行参与 | 风险 | 建议 | 理由 |
|------|--------|------|--------|--------|------|------|------|
| `RTSP-Analyzer/orig_analyzer.cpp` | 原始分析器实现备份 | git status: D RTSP-Analyzer/orig_analyzer.cpp | 否 | 否 | 低 | 删除 | 已被git标记为删除，CMakeLists.txt未引用 |
| `RTSP-Analyzer/orig_analyzer.h` | 原始分析器头文件备份 | git status: D RTSP-Analyzer/orig_analyzer.h | 否 | 否 | 低 | 删除 | 已被git标记为删除，CMakeLists.txt未引用 |
| `RTSP-Analyzer/orig_page.cpp` | 原始页面实现备份 | git status: D RTSP-Analyzer/orig_page.cpp | 否 | 否 | 低 | 删除 | 已被git标记为删除，CMakeLists.txt未引用 |
| `RTSP-Analyzer/orig_page.h` | 原始页面头文件备份 | git status: D RTSP-Analyzer/orig_page.h | 否 | 否 | 低 | 删除 | 已被git标记为删除，CMakeLists.txt未引用 |
| `RTSP-Analyzer/orig_videowidget.cpp` | 原始视频组件备份 | git status: D RTSP-Analyzer/orig_videowidget.cpp | 否 | 否 | 低 | 删除 | 已被git标记为删除，CMakeLists.txt未引用 |
| `RTSP-Analyzer/orig_videowidget.h` | 原始视频组件头文件备份 | git status: D RTSP-Analyzer/orig_videowidget.h | 否 | 否 | 低 | 删除 | 已被git标记为删除，CMakeLists.txt未引用 |

### A3. 临时调试代码文件 (已删除，待清理)
| 路径 | 问题描述 | 证据 | 构建参与 | 运行参与 | 风险 | 建议 | 理由 |
|------|--------|------|--------|--------|------|------|------|
| `RTSP-Analyzer/temp_check.cpp` | 临时检查代码 | git status: D RTSP-Analyzer/temp_check.cpp | 否 | 否 | 低 | 删除 | 已被git标记为删除，CMakeLists.txt未引用 |

---

## 🟡 C. 临时调试残留 (6项)

### C1. 导出报告与分析文件
| 路径 | 问题描述 | 证据 | 构建参与 | 运行参与 | 风险 | 建议 | 理由 |
|------|--------|------|--------|--------|------|------|------|
| `rtsp_analysis_20260506_161824.md` | 一次性分析报告 (4.7MB) | 文件名含时间戳，无代码引用 | 否 | 否 | 低 | 删除 | 导出产物，无维护价值，占用空间 |
| `rtsp_analysis_20260507_170945.md` | 一次性分析报告 (38KB) | 文件名含时间戳，无代码引用 | 否 | 否 | 低 | 删除 | 导出产物，无维护价值 |
| `rtsp_assessment_20260506_170952.md` | 一次性评估报告 | 文件名含时间戳，无代码引用 | 否 | 否 | 低 | 删除 | 导出产物，无维护价值 |
| `rtsp_assessment_20260511_114928.md` | 一次性评估报告 | 文件名含时间戳，无代码引用 | 否 | 否 | 低 | 删除 | 导出产物，无维护价值 |
| `rtsp_assessment_20260511_141813.md` | 一次性评估报告 | 文件名含时间戳，无代码引用 | 否 | 否 | 低 | 删除 | 导出产物，无维护价值 |
| `tshark_test_stderr.txt` / `tshark_test_stdout.txt` | TShark测试输出 | 空文件，无代码引用 | 否 | 否 | 低 | 删除 | 测试残留，无维护价值 |

---

## 🟠 D. 重复/并存实现 (1项)

### D1. FFmpeg头文件重复
| 路径 | 问题描述 | 证据 | 构建参与 | 运行参与 | 风险 | 建议 | 理由 |
|------|--------|------|--------|--------|------|------|------|
| `RTSP-Analyzer/ffmpeg/` vs `RTSP-Analyzer/third_party/ffmpeg/` | FFmpeg头文件完全重复 | 两个目录结构完全相同，CMakeLists.txt仅引用third_party版本 | 否(ffmpeg/) 是(third_party/) | 否(ffmpeg/) 是(third_party/) | 中 | 删除 | CMakeLists.txt第99行仅引用third_party，ffmpeg/目录冗余占用空间 |

---

## 🟠 E. 未接线 UI / 未使用声明 (4项)

### E1. 参数未使用的函数
| 路径 | 问题描述 | 证据 | 构建参与 | 运行参与 | 风险 | 建议 | 理由 |
|------|--------|------|--------|--------|------|------|------|
| `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp:refreshGopAnalysisTab()` | 参数force未使用 | `void RTSPAnalysisPage::refreshGopAnalysisTab(bool /*force*/)` | 是 | 是 | 中 | 确认 | 参数被注释掉，可能是历史遗留或未来扩展预留 |
| `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp:refreshRtpInventoryTab()` | 参数force未使用 | `void RTSPAnalysisPage::refreshRtpInventoryTab(bool /*force*/)` | 是 | 是 | 中 | 确认 | 参数被注释掉，可能是历史遗留或未来扩展预留 |
| `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp:refreshSequenceDiagramTab()` | 参数force未使用 | `void RTSPAnalysisPage::refreshSequenceDiagramTab(bool /*force*/)` | 是 | 是 | 中 | 确认 | 参数被注释掉，可能是历史遗留或未来扩展预留 |
| `RTSP-Analyzer/src/ui/qt/RTSPAnalysisPage_Data.cpp:refreshDiagnosticTimelineTab()` | 参数force未使用 | `void RTSPAnalysisPage::refreshDiagnosticTimelineTab(bool /*force*/)` | 是 | 是 | 中 | 确认 | 参数被注释掉，可能是历史遗留或未来扩展预留 |

---

## 🟠 F. 文档与代码不一致的历史残留 (3项)

### F1. 文档引用的已删除文件
| 路径 | 问题描述 | 证据 | 构建参与 | 运行参与 | 风险 | 建议 | 理由 |
|------|--------|------|--------|--------|------|------|------|
| `README.md` 第8行 | 文档声称"RTSP-Analyzer - back"是后端探测器 | README.md明确列出两个核心部分，但"RTSP-Analyzer - back"是14GB的备份目录 | 否 | 否 | 中 | 更新 | 文档误导，应澄清"RTSP-Analyzer - back"是历史备份而非活跃项目 |
| `README.md` 第40-65行 | 文档提供"RTSP-Analyzer - back"的编译指令 | 编译指令指向已停用的后端项目 | 否 | 否 | 中 | 删除 | 该项目已被新的前端集成替代，编译指令已过时 |
| `AGENTS.md` | 代理配置文档 | 文件存在但内容可能与当前架构不符 | 否 | 否 | 中 | 确认 | 需要验证是否仍然适用于当前架构 |

---

## 🔴 G. 高风险疑似死代码（需要人工确认）(2项)

### G1. 大型备份目录
| 路径 | 问题描述 | 证据 | 构建参与 | 运行参与 | 风险 | 建议 | 理由 |
|------|--------|------|--------|--------|------|------|------|
| `RTSP-Analyzer - back/` | 14GB的完整备份目录 | 目录名含"back"，git ls-files显示被跟踪，但README.md声称是"后端探测器" | 否 | 否 | 高 | 人工确认 | 需要确认：(1)是否真的是后端项目还是备份；(2)是否应该从git中移除；(3)是否有历史价值需要保留 |
| `artifacts/archive/docs_cowokr/changelog/` | 152个自动生成的报告文件 | 文件名模式：doc_compaction_report_*.md, doc_gardening_report_*.md, repo_size_report_*.md | 否 | 否 | 高 | 人工确认 | 这些是自动生成的维护报告，需要确认：(1)是否应该归档到单独的分支；(2)是否应该从主分支删除；(3)是否有保留价值 |

---

## 📊 详细分析

### 项目结构现状
```
EasyPlayer-RTSP-Win/
├── RTSP-Analyzer/                    # 活跃的前端项目
│   ├── src/                          # 源码（参与构建）
│   ├── third_party/ffmpeg/           # 第三方库（参与构建）
│   ├── ffmpeg/                       # ⚠️ 重复的FFmpeg副本（不参与构建）
│   ├── qcustomplot/                  # 第三方绘图库
│   ├── orig_*.cpp/h                  # ❌ 已删除的备份文件
│   ├── temp_check.cpp                # ❌ 已删除的临时文件
│   ├── expert_packets_*.csv          # 导出数据
│   └── rtsp_analysis_*.md            # 导出报告
├── RTSP-Analyzer - back/             # ⚠️ 14GB备份目录（需确认）
├── artifacts/                        # 自动生成的报告（152个文件）
├── docs_cowokr/                      # 文档
├── scripts/                          # 脚本
├── build/                            # 构建输出
└── 根目录临时文件                     # ❌ 已删除的临时文件
```

### 构建系统分析
- **CMakeLists.txt**: 仅引用 `src/` 和 `third_party/ffmpeg/`
- **未引用**: `ffmpeg/`, `orig_*`, `temp_*`
- **冗余**: FFmpeg有两份副本，占用大量空间

### 文档与代码不一致
- README.md 声称"RTSP-Analyzer - back"是活跃的后端项目
- 实际上它是一个14GB的备份目录，不参与当前构建
- 编译指令已过时，指向已停用的项目

---

## ✅ 清理建议总结

### 低风险可立即清理 (12项)
- 6个已删除的临时文件（temp_*.txt, temp_hex.txt, temp_report_full.txt）
- 6个已删除的原始实现备份（orig_*.cpp/h）
- 1个已删除的临时代码文件（temp_check.cpp）

### 中风险需二次确认 (7项)
- 5个导出报告文件（rtsp_analysis_*.md, rtsp_assessment_*.md）
- 1个FFmpeg重复目录（ffmpeg/ vs third_party/ffmpeg/）
- 4个未使用参数的函数（refreshGopAnalysisTab等）
- 3个文档不一致项（README.md, AGENTS.md）

### 高风险不可直接动 (2项)
- "RTSP-Analyzer - back/" 备份目录（14GB）
- artifacts/archive/docs_cowokr/changelog/ 自动报告（152个文件）

---

## 🚀 执行计划

### 第一批：100%低风险、可直接删 (12项)

**目标文件/目录**:
```
temp_check.txt
temp_check_2.txt
temp_check_3.txt
temp_check_4.txt
temp_hex.txt
temp_report_full.txt
RTSP-Analyzer/orig_analyzer.cpp
RTSP-Analyzer/orig_analyzer.h
RTSP-Analyzer/orig_page.cpp
RTSP-Analyzer/orig_page.h
RTSP-Analyzer/orig_videowidget.cpp
RTSP-Analyzer/orig_videowidget.h
RTSP-Analyzer/temp_check.cpp
```

**为什么放这一批**:
- 所有文件已被git标记为删除（D）
- 无任何源码引用
- 无构建系统引用
- 文件名明确表示为临时/备份文件

**如果误删，可能造成什么影响**:
- 无影响。这些文件已经从git中删除，只是工作目录中的残留

**建议验证方式**:
```bash
git status  # 确认这些文件显示为 D (deleted)
git log --oneline -- temp_check.txt  # 查看历史
```

---

### 第二批：需要确认但大概率可清 (7项)

**目标文件/目录**:
```
rtsp_analysis_20260506_161824.md (4.7MB)
rtsp_analysis_20260507_170945.md
rtsp_assessment_20260506_170952.md
rtsp_assessment_20260511_114928.md
rtsp_assessment_20260511_141813.md
RTSP-Analyzer/ffmpeg/  (重复的FFmpeg副本)
tshark_test_stderr.txt
tshark_test_stdout.txt
```

**为什么放这一批**:
- 导出报告：一次性生成，无代码引用，但占用空间（4.7MB+）
- FFmpeg重复：CMakeLists.txt仅引用third_party版本，ffmpeg/目录冗余
- 测试输出：空文件，无维护价值

**如果误删，可能造成什么影响**:
- 导出报告：丢失历史分析数据（但可从git历史恢复）
- FFmpeg重复：无影响，构建不依赖它
- 测试输出：无影响

**建议验证方式**:
```bash
# 验证导出报告无引用
grep -r "rtsp_analysis_20260506" RTSP-Analyzer/src

# 验证FFmpeg重复
diff -r RTSP-Analyzer/ffmpeg RTSP-Analyzer/third_party/ffmpeg | head -20

# 验证CMakeLists.txt仅引用third_party
grep -n "ffmpeg" RTSP-Analyzer/CMakeLists.txt
```

**清理步骤**:
```bash
# 1. 删除导出报告
rm rtsp_analysis_*.md rtsp_assessment_*.md

# 2. 删除FFmpeg重复
rm -rf RTSP-Analyzer/ffmpeg

# 3. 删除测试输出
rm tshark_test_*.txt

# 4. 提交
git add -A
git commit -m "chore: remove generated reports and duplicate ffmpeg headers"
```

---

### 第三批：高风险历史模块，需要单独决策 (2项)

**目标文件/目录**:
```
RTSP-Analyzer - back/  (14GB)
artifacts/archive/docs_cowokr/changelog/  (152个报告文件)
```

**为什么放这一批**:
- "RTSP-Analyzer - back"：README.md声称是后端项目，但实际是备份目录，需要确认其真实用途
- artifacts/archive：自动生成的维护报告，需要确认是否有历史价值

**如果误删，可能造成什么影响**:
- "RTSP-Analyzer - back"：如果是真正的后端项目，删除会破坏功能；如果是备份，删除无影响但可能丢失历史
- artifacts/archive：丢失自动生成的维护记录，但可从git历史恢复

**建议验证方式**:
```bash
# 1. 检查"RTSP-Analyzer - back"的git历史
git log --oneline -- "RTSP-Analyzer - back" | head -20

# 2. 检查是否有代码引用它
grep -r "RTSP-Analyzer - back" RTSP-Analyzer/src

# 3. 检查README.md中的描述
cat README.md | grep -A 10 "后端探测器"

# 4. 检查artifacts中的报告类型
ls -lh artifacts/archive/docs_cowokr/changelog/ | head -20
```

**决策建议**:
1. **如果"RTSP-Analyzer - back"是真正的后端项目**：
   - 保留，但将其移到单独的分支或子模块
   - 更新README.md澄清其状态

2. **如果"RTSP-Analyzer - back"是备份**：
   - 删除，但先导出git历史：`git log --all -- "RTSP-Analyzer - back" > back_history.txt`
   - 更新README.md移除相关编译指令

3. **对于artifacts/archive**：
   - 考虑将其移到单独的"maintenance-reports"分支
   - 或删除，但保留最新的几个报告作为参考

---

## 📝 后续建议

1. **建立清理策略**:
   - 定期清理导出报告（>30天自动删除）
   - 禁止提交临时文件（更新.gitignore）

2. **更新.gitignore**:
   ```
   # 临时文件
   temp_*.txt
   temp_*.cpp
   
   # 导出报告
   rtsp_analysis_*.md
   rtsp_assessment_*.md
   
   # 测试输出
   tshark_test_*.txt
   
   # 备份文件
   orig_*.cpp
   orig_*.h
   ```

3. **文档更新**:
   - 澄清"RTSP-Analyzer - back"的真实状态
   - 移除过时的编译指令
   - 添加"项目结构"章节说明各目录用途

4. **构建系统优化**:
   - 删除CMakeLists.txt中未使用的include路径
   - 考虑将第三方库移到单独的submodule

---

## 🔍 审计工具与命令参考

```bash
# 查看所有已删除的文件
git status | grep "^[[:space:]]*D"

# 查看未被任何源码引用的文件
find RTSP-Analyzer/src -type f \( -name "*.cpp" -o -name "*.h" \) | \
  while read f; do grep -l "$(basename $f)" RTSP-Analyzer/src > /dev/null || echo "$f"; done

# 查看CMakeLists.txt中引用的所有源文件
grep -o '\${CMAKE_CURRENT_SOURCE_DIR}/[^)]*' RTSP-Analyzer/CMakeLists.txt | sort | uniq

# 查找注释掉的大段代码
grep -n "^[[:space:]]*/\*" RTSP-Analyzer/src -r

# 查找未使用的参数
grep -n "bool /\*" RTSP-Analyzer/src -r
```

---

**报告完成**  
下一步：请确认第三批高风险项的处理方式，然后可以执行第一批和第二批的清理。
