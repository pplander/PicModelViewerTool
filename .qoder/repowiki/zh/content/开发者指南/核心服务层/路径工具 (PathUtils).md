# 路径工具 (PathUtils)

<cite>
**本文引用的文件**   
- [src/core/PathUtils.h](file://src/core/PathUtils.h)
- [src/core/PathUtils.cpp](file://src/core/PathUtils.cpp)
- [tests/tst_pathutils.cpp](file://tests/tst_pathutils.cpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能考虑](#性能考虑)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录](#附录)

## 简介
PathUtils 是本项目中的路径与编码辅助模块，提供输出路径生成、父目录创建、非 ASCII 字符检测以及 Qt QString 到本地/UTF-8 字符串的转换能力。该模块聚焦于跨平台路径处理与第三方库（如 OSG、Assimp、GDAL）对路径编码的差异适配，确保在不同操作系统上稳定工作。

## 项目结构
PathUtils 位于 core 子系统中，仅包含头文件与实现文件，并通过单元测试覆盖主要行为。

```mermaid
graph TB
subgraph "core"
PUH["PathUtils.h"]
PUC["PathUtils.cpp"]
end
subgraph "tests"
TST["tst_pathutils.cpp"]
end
TST --> PUH
PUC --> PUH
```

**图表来源**
- [src/core/PathUtils.h:1-27](file://src/core/PathUtils.h#L1-L27)
- [src/core/PathUtils.cpp:1-46](file://src/core/PathUtils.cpp#L1-L46)
- [tests/tst_pathutils.cpp:1-65](file://tests/tst_pathutils.cpp#L1-L65)

**章节来源**
- [src/core/PathUtils.h:1-27](file://src/core/PathUtils.h#L1-L27)
- [src/core/PathUtils.cpp:1-46](file://src/core/PathUtils.cpp#L1-L46)
- [tests/tst_pathutils.cpp:1-65](file://tests/tst_pathutils.cpp#L1-L65)

## 核心组件
PathUtils 暴露以下关键能力：
- 输出路径生成：根据输入路径、输出目录与扩展名生成规范化输出路径。
- 父目录保证：确保目标文件的父目录存在，不存在则递归创建。
- 非 ASCII 检测：判断文本是否包含非 ASCII 字符，用于中文路径探测。
- 编码转换：将 QString 转换为本地 8bit 或 UTF-8 的 std::string，以适配不同第三方库的编码要求。

**章节来源**
- [src/core/PathUtils.h:11-25](file://src/core/PathUtils.h#L11-L25)
- [src/core/PathUtils.cpp:9-43](file://src/core/PathUtils.cpp#L9-L43)

## 架构总览
PathUtils 作为纯函数式工具层，不持有状态，通过 Qt 文件系统 API（QDir、QFileInfo）完成路径操作，并通过 Qt 的字符串编码能力进行本地化与 UTF-8 转换。测试用例验证了主要行为的正确性。

```mermaid
classDiagram
class PathUtils {
+outputPathFor(inputPath, outputDir, outputExt) QString
+ensureParentDirectory(filePath) bool
+containsNonAscii(text) bool
+toLocal8Bit(text) std : : string
+toUtf8(text) std : : string
}
class QDir
class QFileInfo
class QString
class std_string
PathUtils --> QDir : "使用"
PathUtils --> QFileInfo : "使用"
PathUtils --> QString : "输入/输出"
PathUtils --> std_string : "返回"
```

**图表来源**
- [src/core/PathUtils.h:11-25](file://src/core/PathUtils.h#L11-L25)
- [src/core/PathUtils.cpp:9-43](file://src/core/PathUtils.cpp#L9-L43)

## 详细组件分析

### 输出路径生成 outputPathFor
- 功能：基于输入路径的基础文件名与指定扩展名，在输出目录下生成规范化路径。
- 行为要点：
  - 自动去除扩展名前缀点号并统一为小写。
  - 使用 QDir.filePath 拼接目录与文件名，确保分隔符与平台兼容。
- 典型用法：
  - 输入“D:/src/model.v1.obj”，输出目录“D:/out”，扩展名“osgb” → “D:/out/model.v1.osgb”。
  - 无扩展名输入时，仍能正确附加扩展名。

```mermaid
flowchart TD
Start(["进入 outputPathFor"]) --> GetInfo["解析输入路径信息<br/>获取基础文件名"]
GetInfo --> NormalizeExt{"扩展名是否带前导点?"}
NormalizeExt --> |是| StripDot["去掉前导点并转小写"]
NormalizeExt --> |否| ToLower["直接转小写"]
StripDot --> BuildName["拼接基础名与扩展名"]
ToLower --> BuildName
BuildName --> JoinPath["使用 QDir.filePath 拼接输出目录"]
JoinPath --> Return(["返回规范化输出路径"])
```

**图表来源**
- [src/core/PathUtils.cpp:9-16](file://src/core/PathUtils.cpp#L9-L16)

**章节来源**
- [src/core/PathUtils.cpp:9-16](file://src/core/PathUtils.cpp#L9-L16)
- [tests/tst_pathutils.cpp:20-34](file://tests/tst_pathutils.cpp#L20-L34)

### 父目录创建 ensureParentDirectory
- 功能：确保目标文件的父目录存在；若不存在则尝试创建。
- 行为要点：
  - 使用 QFileInfo 提取绝对目录。
  - 若目录已存在则直接返回成功；否则调用 mkpath 递归创建。
- 典型用法：
  - 为嵌套路径“a/b/c/file.txt”创建完整目录树。

```mermaid
flowchart TD
Start(["进入 ensureParentDirectory"]) --> ExtractDir["从文件路径提取绝对目录"]
ExtractDir --> CheckExists{"目录是否存在?"}
CheckExists --> |是| Success(["返回 true"])
CheckExists --> |否| MkPath["调用 mkpath 递归创建目录"]
MkPath --> Result{"创建成功?"}
Result --> |是| Success
Result --> |否| Fail(["返回 false"])
```

**图表来源**
- [src/core/PathUtils.cpp:18-23](file://src/core/PathUtils.cpp#L18-L23)

**章节来源**
- [src/core/PathUtils.cpp:18-23](file://src/core/PathUtils.cpp#L18-L23)
- [tests/tst_pathutils.cpp:36-44](file://tests/tst_pathutils.cpp#L36-L44)

### 非 ASCII 检测 containsNonAscii
- 功能：判断字符串是否包含非 ASCII 字符（Unicode 码点大于 127）。
- 用途：用于中文路径探测，以便后续选择正确的编码策略。
- 典型用法：
  - 纯英文路径返回 false。
  - 含中文字符的路径返回 true。

```mermaid
flowchart TD
Start(["进入 containsNonAscii"]) --> Iterate["遍历每个字符"]
Iterate --> CheckChar{"字符 Unicode > 127 ?"}
CheckChar --> |是| ReturnTrue(["返回 true"])
CheckChar --> |否| NextChar{"还有字符?"}
NextChar --> |是| Iterate
NextChar --> |否| ReturnFalse(["返回 false"])
```

**图表来源**
- [src/core/PathUtils.cpp:25-33](file://src/core/PathUtils.cpp#L25-L33)

**章节来源**
- [src/core/PathUtils.cpp:25-33](file://src/core/PathUtils.cpp#L25-L33)
- [tests/tst_pathutils.cpp:46-50](file://tests/tst_pathutils.cpp#L46-L50)

### 编码转换 toLocal8Bit / toUtf8
- 功能：将 QString 转换为本地 8bit 或 UTF-8 的 std::string。
- 背景说明：
  - OSG 在 Windows 上使用本地编码打开文件，传 UTF-8 会失败。
  - Assimp 与 GDAL 按 UTF-8 处理。
  - 因此需要根据第三方库的要求选择合适的编码转换。
- 典型用法：
  - 对中文路径分别转换为本地编码与 UTF-8，再交由对应库使用。

```mermaid
sequenceDiagram
participant Caller as "调用方"
participant Utils as "PathUtils"
participant Qt as "Qt 字符串/编码"
participant Lib as "第三方库(OSG/Assimp/GDAL)"
Caller->>Utils : toLocal8Bit(QString)
Utils->>Qt : toLocal8Bit()
Qt-->>Utils : QByteArray
Utils-->>Caller : std : : string(本地编码)
Caller->>Lib : 使用本地编码路径
Caller->>Utils : toUtf8(QString)
Utils->>Qt : toUtf8()
Qt-->>Utils : QByteArray
Utils-->>Caller : std : : string(UTF-8)
Caller->>Lib : 使用 UTF-8 路径
```

**图表来源**
- [src/core/PathUtils.cpp:35-43](file://src/core/PathUtils.cpp#L35-L43)
- [src/core/PathUtils.h:20-25](file://src/core/PathUtils.h#L20-L25)

**章节来源**
- [src/core/PathUtils.cpp:35-43](file://src/core/PathUtils.cpp#L35-L43)
- [tests/tst_pathutils.cpp:52-61](file://tests/tst_pathutils.cpp#L52-L61)

## 依赖关系分析
PathUtils 依赖 Qt 的文件系统与字符串能力，并通过测试用例验证其行为。

```mermaid
graph LR
A["PathUtils.cpp"] --> B["QDir"]
A --> C["QFileInfo"]
A --> D["QString"]
E["PathUtils.h"] --> F["std::string"]
G["tst_pathutils.cpp"] --> A
```

**图表来源**
- [src/core/PathUtils.cpp:1-46](file://src/core/PathUtils.cpp#L1-L46)
- [src/core/PathUtils.h:1-27](file://src/core/PathUtils.h#L1-L27)
- [tests/tst_pathutils.cpp:1-65](file://tests/tst_pathutils.cpp#L1-L65)

**章节来源**
- [src/core/PathUtils.cpp:1-46](file://src/core/PathUtils.cpp#L1-L46)
- [src/core/PathUtils.h:1-27](file://src/core/PathUtils.h#L1-L27)
- [tests/tst_pathutils.cpp:1-65](file://tests/tst_pathutils.cpp#L1-L65)

## 性能考虑
- 路径拼接与规范化：
  - 使用 QDir.filePath 与 cleanPath 可避免手动拼接带来的分隔符问题，减少分支判断开销。
- 目录创建：
  - mkpath 一次性递归创建目录树，避免多次系统调用。
- 编码转换：
  - toLocal8Bit/toUtf8 仅在必要时调用，避免频繁转换带来的额外开销。
- 非 ASCII 检测：
  - 线性扫描字符串，复杂度 O(n)，适用于常见路径长度。

[本节为通用指导，不涉及具体文件分析]

## 故障排查指南
- 输出路径异常：
  - 检查输出目录是否为空或无效路径。
  - 确认扩展名是否正确且不含多余前导点。
- 父目录创建失败：
  - 检查目标路径权限与磁盘空间。
  - 确认路径格式符合当前操作系统规范。
- 中文路径乱码或找不到文件：
  - 区分第三方库的编码要求：OSG 使用本地编码，Assimp/GDAL 使用 UTF-8。
  - 使用 containsNonAscii 判断是否需要特殊编码处理。
  - 使用 toLocal8Bit 或 toUtf8 进行相应转换。

**章节来源**
- [src/core/PathUtils.h:20-25](file://src/core/PathUtils.h#L20-L25)
- [src/core/PathUtils.cpp:25-43](file://src/core/PathUtils.cpp#L25-L43)
- [tests/tst_pathutils.cpp:46-61](file://tests/tst_pathutils.cpp#L46-L61)

## 结论
PathUtils 提供了简洁而实用的路径与编码辅助能力，覆盖了输出路径生成、父目录创建、非 ASCII 检测与编码转换等核心场景。通过 Qt 文件系统 API 与测试用例，保证了跨平台一致性与可靠性。对于需要与第三方库交互的场景，建议依据库的编码要求选择合适的转换方法，以避免路径相关错误。

[本节为总结性内容，不涉及具体文件分析]

## 附录
- 常见操作示例（以代码片段路径代替具体代码）：
  - 路径拼接与规范化：参考 [src/core/PathUtils.cpp:9-16](file://src/core/PathUtils.cpp#L9-L16)
  - 目录创建：参考 [src/core/PathUtils.cpp:18-23](file://src/core/PathUtils.cpp#L18-L23)
  - 非 ASCII 检测：参考 [src/core/PathUtils.cpp:25-33](file://src/core/PathUtils.cpp#L25-L33)
  - 编码转换：参考 [src/core/PathUtils.cpp:35-43](file://src/core/PathUtils.cpp#L35-L43)
  - 测试用例参考：参考 [tests/tst_pathutils.cpp:20-61](file://tests/tst_pathutils.cpp#L20-L61)

[本节为补充信息，不涉及具体文件分析]