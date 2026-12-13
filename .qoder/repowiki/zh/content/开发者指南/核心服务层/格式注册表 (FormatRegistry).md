# 格式注册表 (FormatRegistry)

<cite>
**本文引用的文件**   
- [src/core/FormatRegistry.h](file://src/core/FormatRegistry.h)
- [src/core/FormatRegistry.cpp](file://src/core/FormatRegistry.cpp)
- [tests/tst_formatregistry.cpp](file://tests/tst_formatregistry.cpp)
- [src/ui/MainWindowFileOps.cpp](file://src/ui/MainWindowFileOps.cpp)
- [src/loader/ModelLoader.cpp](file://src/loader/ModelLoader.cpp)
- [src/ui/BatchConvertDialog.cpp](file://src/ui/BatchConvertDialog.cpp)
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

## 简介

`FormatRegistry` 是应用内唯一的“文件格式知识来源”。它集中维护扩展名、文件类别、加载器类型和导入权限，对外暴露统一的查询接口。UI 层的打开对话框、拖放分发、批量转换输入过滤，以及加载层按扩展名选择 OSG 或 Assimp 加载器，都依赖该注册表，从而避免扩展名列表散落在多处。

本文件重点说明：

- `FileCategory` 枚举的分类逻辑与优先级判定规则。
- `FormatEntry` 结构体的字段含义。
- `categoryOf()`、`isSupported()`、`importExtensions()`、`globPatterns()` 等核心 API 的行为。
- 常见使用场景：查询支持的格式、检查文件类型、生成打开对话框过滤器。
- 与 UI 层和加载器的集成方式及数据流向。

## 项目结构

`FormatRegistry` 位于核心模块，由头文件和实现文件组成；测试用例覆盖分类、优先级、导出格式和过滤器行为；UI 层和加载层通过静态方法访问注册表。

```mermaid
graph TB
FormatRegistryHeader["FormatRegistry.h"]
FormatRegistryCpp["FormatRegistry.cpp"]
TestFormatRegistry["tst_formatregistry.cpp"]
MainWindowFileOps["MainWindowFileOps.cpp"]
ModelLoader["ModelLoader.cpp"]
BatchConvertDialog["BatchConvertDialog.cpp"]
FormatRegistryHeader --> FormatRegistryCpp
TestFormatRegistry --> FormatRegistryHeader
MainWindowFileOps --> FormatRegistryHeader
ModelLoader --> FormatRegistryHeader
BatchConvertDialog --> FormatRegistryHeader
```

**图表来源**
- [src/core/FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [src/core/FormatRegistry.cpp:1-307](file://src/core/FormatRegistry.cpp#L1-L307)
- [tests/tst_formatregistry.cpp:1-157](file://tests/tst_formatregistry.cpp#L1-L157)
- [src/ui/MainWindowFileOps.cpp:140-339](file://src/ui/MainWindowFileOps.cpp#L140-L339)
- [src/loader/ModelLoader.cpp:340-388](file://src/loader/ModelLoader.cpp#L340-L388)
- [src/ui/BatchConvertDialog.cpp:245-444](file://src/ui/BatchConvertDialog.cpp#L245-L444)

**章节来源**
- [src/core/FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [src/core/FormatRegistry.cpp:1-307](file://src/core/FormatRegistry.cpp#L1-L307)

## 核心组件

### 文件类别枚举

`FileCategory` 表示文件的业务类别，决定用哪类加载器处理文件，也影响批量转换的归属 Tab。

| 枚举值 | 含义 | 典型用途 |
|---|---|---|
| `Model` | 三维模型 | 进入模型视图、模型批量转换、模型导入追加 |
| `Image` | 二维图片 | 图片查看、图片批量转换输出 |
| `Raster` | GIS 栅格 | 栅格异步加载、栅格批量转换 |
| `Vector` | GIS 矢量 | 矢量视图、矢量导入追加 |
| `Unknown` | 未知 | 不支持的文件、无法识别的扩展名 |

**章节来源**
- [src/core/FormatRegistry.h:7-15](file://src/core/FormatRegistry.h#L7-L15)

### 格式条目结构

`FormatEntry` 描述单个格式的注册信息。

| 字段 | 类型 | 含义 |
|---|---|---|
| `extension` | `QString` | 小写、不含点号的扩展名，例如 `osgb` |
| `category` | `FileCategory` | 文件类别，默认 `Unknown` |
| `loader` | `QString` | 加载器类型，取值包括 `OSG`、`Assimp`、`Qt`、`GDAL` |
| `canImport` | `bool` | 是否允许作为导入目标，默认 `true` |

**章节来源**
- [src/core/FormatRegistry.h:17-24](file://src/core/FormatRegistry.h#L17-L24)

### 注册表类职责

`FormatRegistry` 提供静态接口，用于：

- 获取全部注册条目。
- 根据扩展名或路径判断文件类别。
- 判断是否受支持。
- 按类别或加载器提取可导入扩展名。
- 生成打开对话框的 glob 模式、分组过滤器和完整过滤器。
- 返回批量转换的输出格式候选。

**章节来源**
- [src/core/FormatRegistry.h:26-68](file://src/core/FormatRegistry.h#L26-L68)

## 架构总览

下图展示 `FormatRegistry` 在系统中的位置：内部维护单一事实来源的格式表，外部由 UI 层和加载层消费。

```mermaid
graph TB
subgraph "核心"
Registry["FormatRegistry<br/>格式注册表"]
EntryTable["格式表<br/>RawEntry / FormatEntry"]
end
subgraph "UI 层"
MainWindow["MainWindow<br/>打开与拖放"]
BatchConvert["BatchConvertDialog<br/>批量转换"]
end
subgraph "加载层"
ModelLoader["ModelLoader<br/>模型加载分发"]
end
EntryTable --> Registry
Registry --> MainWindow
Registry --> BatchConvert
Registry --> ModelLoader
```

**图表来源**
- [src/core/FormatRegistry.cpp:11-66](file://src/core/FormatRegistry.cpp#L11-L66)
- [src/ui/MainWindowFileOps.cpp:140-339](file://src/ui/MainWindowFileOps.cpp#L140-L339)
- [src/ui/BatchConvertDialog.cpp:245-444](file://src/ui/BatchConvertDialog.cpp#L245-L444)
- [src/loader/ModelLoader.cpp:340-388](file://src/loader/ModelLoader.cpp#L340-L388)

## 详细组件分析

### 文件格式识别机制

#### 内部原始表与构建过程

注册表内部使用 `RawEntry` 保存原始配置，每条记录包含空格分隔的小写扩展名、文件类别和加载器名称。构建函数将原始表展开为 `FormatEntry` 向量，并统一转为小写。

```mermaid
flowchart TD
Start(["开始"]) --> ReadRaw["读取 RawEntry 原始表"]
ReadRaw --> SplitExt["按空格拆分扩展名"]
SplitExt --> Normalize["转换为小写"]
Normalize --> BuildEntry["构造 FormatEntry"]
BuildEntry --> Append["加入结果向量"]
Append --> More{"还有原始记录？"}
More --> |是| ReadRaw
More --> |否| Return(["返回 FormatEntry 表"])
```

**图表来源**
- [src/core/FormatRegistry.cpp:15-66](file://src/core/FormatRegistry.cpp#L15-L66)

**章节来源**
- [src/core/FormatRegistry.cpp:11-66](file://src/core/FormatRegistry.cpp#L11-L66)

#### 扩展名规范化

`cleanExtension()` 负责从扩展名或完整路径中提取规范化扩展名：

- 去除首尾空白。
- 若输入包含路径分隔符或点号，则使用文件信息工具提取后缀。
- 最终返回小写扩展名。

该函数使 API 既能接受裸扩展名，也能接受完整路径。

**章节来源**
- [src/core/FormatRegistry.cpp:100-113](file://src/core/FormatRegistry.cpp#L100-L113)

#### 类别判定算法与优先级

`resolveCategory()` 遍历全部 `FormatEntry`，统计某个扩展名出现在哪些类别中，然后按固定优先级返回最高优先类别：

1. `Vector`
2. `Raster`
3. `Image`
4. `Model`
5. `Unknown`

因此，同一扩展名可能同时属于多个类别时，矢量优先于栅格，栅格优先于图片，图片优先于模型。空扩展名直接返回 `Unknown`。

```mermaid
flowchart TD
Start(["传入扩展名或路径"]) --> Clean["规范化扩展名"]
Clean --> Empty{"是否为空？"}
Empty --> |是| Unknown(["返回 Unknown"])
Empty --> |否| Scan["扫描全部格式条目"]
Scan --> Mark["标记出现的类别"]
Mark --> Priority{"按优先级判定"}
Priority --> Vector{"存在矢量？"}
Vector --> |是| ReturnVector(["返回 Vector"])
Vector --> |否| Raster{"存在栅格？"}
Raster --> |是| ReturnRaster(["返回 Raster"])
Raster --> |否| Image{"存在图片？"}
Image --> |是| ReturnImage(["返回 Image"])
Image --> |否| Model{"存在模型？"}
Model --> |是| ReturnModel(["返回 Model"])
Model --> |否| ReturnUnknown(["返回 Unknown"])
```

**图表来源**
- [src/core/FormatRegistry.cpp:68-94](file://src/core/FormatRegistry.cpp#L68-L94)
- [src/core/FormatRegistry.cpp:100-123](file://src/core/FormatRegistry.cpp#L100-L123)

**章节来源**
- [src/core/FormatRegistry.cpp:68-94](file://src/core/FormatRegistry.cpp#L68-L94)
- [src/core/FormatRegistry.cpp:100-123](file://src/core/FormatRegistry.cpp#L100-L123)

#### 支持性检测

`isSupported()` 基于 `categoryOf()` 的结果判断：只要不是 `Unknown`，即认为受支持。

**章节来源**
- [src/core/FormatRegistry.cpp:125-128](file://src/core/FormatRegistry.cpp#L125-L128)

#### 类别快捷判断

`isModel()`、`isImage()`、`isRaster()`、`isVector()` 都是对 `categoryOf()` 结果的布尔包装，便于调用方直接表达意图。

**章节来源**
- [src/core/FormatRegistry.cpp:130-148](file://src/core/FormatRegistry.cpp#L130-L148)

#### 可导入扩展名提取

`importExtensions(category)` 返回指定类别中所有可导入的扩展名：

- 仅保留 `category` 匹配的条目。
- 仅保留 `canImport` 为 `true` 的条目。
- 去重后排序。

`importExtensionsByLoader(loader)` 进一步限定模型类别且匹配指定加载器，常用于区分 OSG 与 Assimp 支持的模型扩展名。

`allExtensions()` 返回全部扩展名的去重并集，并按字典序排序。

**章节来源**
- [src/core/FormatRegistry.cpp:150-186](file://src/core/FormatRegistry.cpp#L150-L186)

#### 文件过滤器生成

`globPatterns(category)` 将某类别的可导入扩展名转换为 `*.ext` 形式的 glob 模式列表。

`groupFilter(category)` 将类别标签与 glob 模式组合成打开对话框中的分组字符串。

`allSupportedFilter()` 生成完整打开对话框过滤器：

1. “全部受支持文件”项，包含所有扩展名。
2. 按模型、图片、栅格、矢量的顺序追加分组过滤器。
3. 最后追加“全部文件”。

`importableFilter()` 生成导入对话框过滤器，只包含模型和矢量两类，因为导入语义是追加到现有视图，而图片和栅格只能打开。

**章节来源**
- [src/core/FormatRegistry.cpp:188-264](file://src/core/FormatRegistry.cpp#L188-L264)

#### 导出格式候选

- `imageExportFormats()`：图片导出候选，由 `QImageWriter` 能力收敛而来。
- `osgExportFormats()`：OSG 写盘插件能处理的模型扩展名候选。
- `assimpExportFormats()`：Assimp 导出器能处理的模型扩展名候选。
- `modelExportFormats()`：合并 OSG 与 Assimp 候选，并去重。

这些方法是编译期候选，运行时真实可用格式还会由转换器按已安装插件二次筛选。

**章节来源**
- [src/core/FormatRegistry.cpp:266-306](file://src/core/FormatRegistry.cpp#L266-L306)

### 核心 API 使用方法

#### 查询支持的格式

调用方可以获取模型类别的全部可导入扩展名，也可以按加载器细分。

- 获取模型可导入扩展名：`importExtensions(FileCategory::Model)`
- 获取 OSG 模型扩展名：`importExtensionsByLoader("OSG")`
- 获取 Assimp 模型扩展名：`importExtensionsByLoader("Assimp")`

**章节来源**
- [src/core/FormatRegistry.cpp:150-175](file://src/core/FormatRegistry.cpp#L150-L175)
- [src/loader/ModelLoader.cpp:345-387](file://src/loader/ModelLoader.cpp#L345-L387)

#### 检查文件类型

调用方可以传入裸扩展名或完整路径：

- `categoryOf(path)`：返回文件类别。
- `isSupported(path)`：判断是否受支持。
- `isModel(path)`、`isImage(path)`、`isRaster(path)`、`isVector(path)`：类别快捷判断。

**章节来源**
- [src/core/FormatRegistry.cpp:100-148](file://src/core/FormatRegistry.cpp#L100-L148)

#### 获取打开对话框过滤器

- `globPatterns(category)`：生成 `*.ext` 模式列表。
- `groupFilter(category)`：生成分组过滤器字符串。
- `allSupportedFilter()`：生成完整过滤器字符串。
- `importableFilter()`：生成导入专用过滤器字符串。

**章节来源**
- [src/core/FormatRegistry.cpp:188-264](file://src/core/FormatRegistry.cpp#L188-L264)

### 与 UI 层的集成

UI 层在以下场景使用 `FormatRegistry`：

- 主窗口打开文件时，按类别分组模型、矢量、图片与栅格。
- 拖放事件中使用 `isSupported()` 快速过滤不可打开的文件。
- 批量转换对话框中按类别生成输入过滤器。

```mermaid
sequenceDiagram
participant User as "用户"
participant UI as "MainWindow"
participant Registry as "FormatRegistry"
participant Loader as "加载协调器"
User->>UI : "选择文件或拖放文件"
UI->>Registry : "categoryOf(路径)"
Registry-->>UI : "文件类别"
UI->>Registry : "isSupported(路径)"
Registry-->>UI : "是否受支持"
UI->>Loader : "按类别提交加载任务"
Loader-->>UI : "加载完成回调"
```

**图表来源**
- [src/ui/MainWindowFileOps.cpp:140-339](file://src/ui/MainWindowFileOps.cpp#L140-L339)
- [src/ui/MainWindowFileOps.cpp:795-828](file://src/ui/MainWindowFileOps.cpp#L795-L828)

**章节来源**
- [src/ui/MainWindowFileOps.cpp:140-339](file://src/ui/MainWindowFileOps.cpp#L140-L339)
- [src/ui/MainWindowFileOps.cpp:795-828](file://src/ui/MainWindowFileOps.cpp#L795-L828)

### 与加载层的集成

加载层使用 `FormatRegistry` 判断模型扩展名应走 OSG 还是 Assimp：

- `getSupportedFormats()` 返回模型类别的全部可导入扩展名。
- `getSupportedFormatsFilter()` 使用 `globPatterns(FileCategory::Model)` 生成模型过滤器。
- `isOSGFormat()` 和 `isAssimpFormat()` 分别按加载器查询扩展名。

```mermaid
sequenceDiagram
participant Loader as "ModelLoader"
participant Registry as "FormatRegistry"
Loader->>Registry : "importExtensions(Model)"
Registry-->>Loader : "模型扩展名列表"
Loader->>Registry : "globPatterns(Model)"
Registry-->>Loader : "模型 glob 模式"
Loader->>Registry : "importExtensionsByLoader(OSG)"
Registry-->>Loader : "OSG 模型扩展名"
Loader->>Registry : "importExtensionsByLoader(Assimp)"
Registry-->>Loader : "Assimp 模型扩展名"
```

**图表来源**
- [src/loader/ModelLoader.cpp:345-387](file://src/loader/ModelLoader.cpp#L345-L387)

**章节来源**
- [src/loader/ModelLoader.cpp:345-387](file://src/loader/ModelLoader.cpp#L345-L387)

### 批量转换中的使用

批量转换对话框按当前 Tab 的类别调用 `globPatterns()`，为每个面板生成输入过滤器。类别与任务对象绑定，后续由转换器执行实际转换。

**章节来源**
- [src/ui/BatchConvertDialog.cpp:245-444](file://src/ui/BatchConvertDialog.cpp#L245-L444)

### 测试覆盖要点

测试覆盖了以下关键行为：

- 不同扩展名的类别解析。
- 大小写不敏感与路径输入。
- 类别优先级。
- 扩展名规范化。
- glob 模式以星号开头。
- 导出格式集合正确性。
- OSG 与 Assimp 扩展名互斥且并集等于模型类别全部扩展名。
- 受支持过滤器包含全部扩展名。
- 可导入过滤器只包含模型和矢量。

**章节来源**
- [tests/tst_formatregistry.cpp:1-157](file://tests/tst_formatregistry.cpp#L1-L157)

## 依赖关系分析

```mermaid
classDiagram
class FileCategory {
<<enumeration>>
Model
Image
Raster
Vector
Unknown
}
class FormatEntry {
+QString extension
+FileCategory category
+QString loader
+bool canImport
}
class FormatRegistry {
+entries() QVector~FormatEntry~
+categoryOf(extensionOrPath) FileCategory
+isSupported(extensionOrPath) bool
+importExtensions(category) QStringList
+importExtensionsByLoader(loader) QStringList
+allExtensions() QStringList
+globPatterns(category) QStringList
+groupFilter(category) QString
+allSupportedFilter() QString
+importableFilter() QString
+imageExportFormats() QStringList
+osgExportFormats() QStringList
+assimpExportFormats() QStringList
+modelExportFormats() QStringList
+categoryLabel(category) QString
-cleanExtension(extensionOrPath) QString
}
class MainWindowFileOps {
+openFiles(paths)
+dragEnterEvent(event)
+dropEvent(event)
}
class ModelLoader {
+getSupportedFormats() QStringList
+getSupportedFormatsFilter() QStringList
+isOSGFormat(extension) bool
+isAssimpFormat(extension) bool
}
class BatchConvertDialog {
+setupUI()
+startConversion()
}
FormatRegistry --> FileCategory : "使用"
FormatRegistry --> FormatEntry : "管理"
MainWindowFileOps --> FormatRegistry : "查询类别与支持性"
ModelLoader --> FormatRegistry : "查询扩展名与加载器"
BatchConvertDialog --> FormatRegistry : "生成输入过滤器"
```

**图表来源**
- [src/core/FormatRegistry.h:7-73](file://src/core/FormatRegistry.h#L7-L73)
- [src/core/FormatRegistry.cpp:11-306](file://src/core/FormatRegistry.cpp#L11-L306)
- [src/ui/MainWindowFileOps.cpp:140-339](file://src/ui/MainWindowFileOps.cpp#L140-L339)
- [src/loader/ModelLoader.cpp:345-387](file://src/loader/ModelLoader.cpp#L345-L387)
- [src/ui/BatchConvertDialog.cpp:245-444](file://src/ui/BatchConvertDialog.cpp#L245-L444)

**章节来源**
- [src/core/FormatRegistry.h:7-73](file://src/core/FormatRegistry.h#L7-L73)
- [src/core/FormatRegistry.cpp:11-306](file://src/core/FormatRegistry.cpp#L11-L306)

## 性能考虑

- 格式表在首次访问时构建一次，并以静态变量缓存，避免重复解析原始表。
- `allExtensions()` 使用集合去重后再排序，保证结果稳定。
- `globPatterns()` 复用 `importExtensions()`，减少重复过滤逻辑。
- 类别判定需要线性扫描全部条目，但条目数量有限，整体开销较低。
- 若未来扩展名数量显著增长，可考虑建立扩展名到条目的索引以提升查找效率。

[本节为通用性能建议，不直接分析具体代码行]

## 故障排查指南

常见问题与定位思路：

| 现象 | 可能原因 | 排查方向 |
|---|---|---|
| 拖放文件被忽略 | 扩展名不在受支持列表中 | 检查 `isSupported()` 返回值，确认扩展名是否在注册表中 |
| 文件被分到错误类别 | 同一扩展名属于多类别，优先级不符合预期 | 检查 `categoryOf()` 的优先级规则，确认是否存在更高优先类别 |
| 打开对话框未显示某些格式 | 对应类别的 `canImport` 为 `false` 或未加入 `globPatterns()` | 检查 `importExtensions()` 与 `globPatterns()` 的输出 |
| 模型加载走了错误的加载器 | OSG 与 Assimp 扩展名划分不正确 | 检查 `importExtensionsByLoader("OSG")` 与 `importExtensionsByLoader("Assimp")` |
| 批量转换输入过滤异常 | 当前 Tab 类别与过滤器不一致 | 检查 `globPatterns(category)` 与 Tab 对应的 `FileCategory` |

**章节来源**
- [src/ui/MainWindowFileOps.cpp:795-828](file://src/ui/MainWindowFileOps.cpp#L795-L828)
- [src/core/FormatRegistry.cpp:68-128](file://src/core/FormatRegistry.cpp#L68-L128)
- [src/loader/ModelLoader.cpp:377-387](file://src/loader/ModelLoader.cpp#L377-L387)
- [src/ui/BatchConvertDialog.cpp:251-254](file://src/ui/BatchConvertDialog.cpp#L251-L254)

## 结论

`FormatRegistry` 通过单一事实来源统一管理文件格式信息，使 UI 层和加载层无需各自维护扩展名列表。其设计特点包括：

- 明确的文件类别与优先级规则。
- 可扩展的格式条目结构。
- 统一的类别判定、支持性检测和过滤器生成接口。
- 与 UI 打开流程、拖放分发、批量转换输入过滤以及模型加载分发紧密集成。

新增格式只需更新内部原始表，即可自动影响打开对话框、拖放过滤、批量转换和加载分发，降低分散维护带来的风险。

[本节为总结性内容，不直接分析具体代码行]