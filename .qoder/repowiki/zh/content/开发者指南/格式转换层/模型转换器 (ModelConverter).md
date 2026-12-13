# 模型转换器 (ModelConverter)

<cite>
**本文引用的文件**   
- [src/converter/ModelConverter.h](file://src\converter\ModelConverter.h)
- [src/converter/ModelConverter.cpp](file://src\converter\ModelConverter.cpp)
- [src/core/FormatRegistry.h](file://src\core\FormatRegistry.h)
- [src/core/FormatRegistry.cpp](file://src\core\FormatRegistry.cpp)
- [src/core/PathUtils.h](file://src\core\PathUtils.h)
- [src/loader/ModelLoader.h](file://src\loader\ModelLoader.h)
- [src/converter/ConvertWorker.cpp](file://src\converter\ConvertWorker.cpp)
- [src/ui/BatchConvertDialog.cpp](file://src\ui\BatchConvertDialog.cpp)
- [src/ui/MainWindowFileOps.cpp](file://src\ui\MainWindowFileOps.cpp)
- [tests/tst_modelconverter.cpp](file://tests\tst_modelconverter.cpp)
</cite>

## 目录

1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [关键组件详解](#关键组件详解)
6. [依赖关系分析](#依赖关系分析)
7. [性能与扩展建议](#性能与扩展建议)
8. [故障排查](#故障排查)
9. [结论](#结论)
10. [附录：集成示例](#附录集成示例)

## 简介

`ModelConverter` 是模型格式转换的核心工具类，负责把模型数据从磁盘文件或内存场景导出为多种目标格式。它统一封装了两条导出路径：

- **OSG 原生写盘路径**：通过 `osgDB::writeNodeFile` 直接写出 OSG 支持的格式。
- **Assimp 导出路径**：通过 Assimp 的导入器与导出器完成跨格式转换。当输入是内存场景时，会先写入一个临时 `.obj` 中继文件，再由 Assimp 读取并导出为目标格式。

该类对外暴露静态接口，无内部状态，适合在 UI 线程、工作线程或批量任务中直接调用。错误以字符串形式返回，成功时返回空字符串，便于上层统一处理。

## 项目结构

`ModelConverter` 位于 `src/converter` 目录，与图像、栅格、矢量转换器并列；其运行时能力依赖 `core` 中的格式注册表与路径工具，并通过 `loader` 中的 `ModelLoader` 加载磁盘模型。UI 层通过 `MainWindowFileOps` 和 `BatchConvertDialog` 调用导出能力。

```mermaid
graph TB
UI_MainWindow["界面入口<br/>MainWindowFileOps"] --> ModelConverter["ModelConverter<br/>模型转换器"]
UI_Batch["批量转换面板<br/>BatchConvertDialog"] --> ModelConverter
Worker["批量任务执行器<br/>ConvertWorker"] --> ModelConverter
ModelConverter --> FormatRegistry["格式注册表<br/>FormatRegistry"]
ModelConverter --> PathUtils["路径与编码工具<br/>PathUtils"]
ModelConverter --> OSG["OSG 写盘<br/>osgDB"]
ModelConverter --> Assimp["Assimp 导入导出"]
ModelConverter --> ModelLoader["模型加载器<br/>ModelLoader"]
```

**图表来源**
- [src/converter/ModelConverter.cpp:1-285](file://src\converter\ModelConverter.cpp#L1-L285)
- [src/core/FormatRegistry.cpp:275-306](file://src\core\FormatRegistry.cpp#L275-L306)
- [src/core/PathUtils.h:7-26](file://src\core\PathUtils.h#L7-L26)
- [src/loader/ModelLoader.h:47-83](file://src\loader\ModelLoader.h#L47-L83)
- [src/ui/MainWindowFileOps.cpp:750-777](file://src\ui\MainWindowFileOps.cpp#L750-L777)
- [src/ui/BatchConvertDialog.cpp:218-224](file://src\ui\BatchConvertDialog.cpp#L218-L224)
- [src/converter/ConvertWorker.cpp:23-42](file://src\converter\ConvertWorker.cpp#L23-L42)

**章节来源**
- [src/converter/ModelConverter.h:1-45](file://src\converter\ModelConverter.h#L1-L45)
- [src/converter/ModelConverter.cpp:1-285](file://src\converter\ModelConverter.cpp#L1-L285)

## 核心组件

`ModelConverter` 提供三类能力：

1. **格式枚举与过滤**
   - `getOSGExportFormats`：基于编译期候选格式，再按 OSG 运行时插件是否可用进行筛选。
   - `getAssimpExportFormats`：直接枚举 Assimp 导出器的实际格式，去重后返回小写扩展名。
   - `getAllExportFormats`：合并 OSG 与 Assimp 结果并去重。
   - `sceneExportFilter` 与 `getExportFormatsFilter`：生成对话框过滤器，分为 OSG 组、Assimp 组和全部文件。

2. **格式类型判断**
   - `isOSGExportFormat`：判断是否为 OSG 可导出格式。
   - `isAssimpExportFormat`：判断是否为 Assimp 可导出格式。

3. **文件与内存场景导出**
   - `convertFile`：从磁盘文件转换为指定输出格式。
   - `exportNode`：从内存 `osg::Node` 导出到磁盘，自动选择 OSG 或 Assimp 路径。

这些方法均为静态函数，不持有实例状态，因此可在多线程环境中安全使用。

**章节来源**
- [src/converter/ModelConverter.h:12-44](file://src\converter\ModelConverter.h#L12-L44)
- [src/converter/ModelConverter.cpp:39-176](file://src\converter\ModelConverter.cpp#L39-L176)

## 架构总览

下图展示模型导出的两条主路径及其协作组件。

```mermaid
flowchart TD
Start(["调用入口"]) --> Choose{"输出格式类型"}
Choose --> |OSG 格式| OSGPath["OSG 原生写盘"]
Choose --> |Assimp 格式| AssimpPath["Assimp 导出"]
Choose --> |不支持| Unsupported["返回不支持格式错误"]
OSGPath --> OSGWrite["osgDB::writeNodeFile"]
OSGWrite --> OSGSuccess{"写出成功？"}
OSGSuccess --> |是| Done(["返回空字符串表示成功"])
OSGSuccess --> |否| NonAsciiCheck{"路径含非 ASCII？"}
NonAsciiCheck --> |否| FailOSG["返回导出失败"]
NonAsciiCheck --> |是| TempCopy["写入临时 ASCII 路径后拷贝"]
TempCopy --> CopyResult{"拷贝成功？"}
CopyResult --> |是| Done
CopyResult --> |否| FailOSG
AssimpPath --> InputType{"输入是文件还是内存场景？"}
InputType --> |文件| DirectAssimp["直接由 Assimp 导入导出"]
InputType --> |内存场景| RelayObj["先写临时 .obj 中继"]
RelayObj --> DirectAssimp
DirectAssimp --> AssimpSuccess{"导出成功？"}
AssimpSuccess --> |是| Done
AssimpSuccess --> |否| FailAssimp["返回 Assimp 导出失败"]
```

**图表来源**
- [src/converter/ModelConverter.cpp:117-284](file://src\converter\ModelConverter.cpp#L117-L284)

## 关键组件详解

### 导出格式枚举与过滤器

`getOSGExportFormats` 首先取 `FormatRegistry::osgExportFormats` 提供的编译期候选，再通过 `osgDB::Registry::getReaderWriterForExtension` 检查运行时是否已安装对应插件。未安装插件的扩展名会被剔除，从而保证 UI 展示的格式确实可用。

`getAssimpExportFormats` 直接遍历 `Assimp::Exporter` 的导出格式表，提取 `fileExtension` 并转为小写，同时去重排序。这样即使同一扩展名存在多个导出器（例如 gltf 与 gltf2），也只会保留唯一扩展名。

`sceneExportFilter` 将 OSG 格式与 Assimp 格式分成两组，最后追加“全部文件”。这样做是为了避免 Windows 下 QFileDialog 因过滤字符串过长而静默降级。

```mermaid
flowchart TD
A["获取 OSG 候选格式"] --> B["按 osgDB 运行时插件二次筛选"]
C["枚举 Assimp 导出格式"] --> D["提取扩展名并转小写"]
D --> E["去重并排序"]
B --> F["合并 OSG 与 Assimp 结果"]
E --> F
F --> G["生成分组过滤器"]
G --> H["OSG 组 + Assimp 组 + 全部文件"]
```

**图表来源**
- [src/converter/ModelConverter.cpp:39-99](file://src\converter\ModelConverter.cpp#L39-L99)
- [src/core/FormatRegistry.cpp:275-295](file://src\core\FormatRegistry.cpp#L275-L295)

**章节来源**
- [src/converter/ModelConverter.cpp:39-115](file://src\converter\ModelConverter.cpp#L39-L115)
- [src/core/FormatRegistry.h:17-73](file://src\core\FormatRegistry.h#L17-L73)
- [src/core/FormatRegistry.cpp:275-306](file://src\core\FormatRegistry.cpp#L275-L306)

### convertFile 文件转换实现

`convertFile` 接收输入路径、输出格式和输出路径，主要流程如下：

1. 校验输入文件是否存在。
2. 将输出格式转为小写。
3. 若为 OSG 格式，则通过 `ModelLoader` 加载模型，再调用 `exportWithOSG` 写出。
4. 若为 Assimp 格式，则直接调用 `exportWithAssimp`。
5. 否则返回“不支持的输出格式”。

该方法对错误采用字符串返回值策略，成功时返回空字符串，失败时返回可读提示。

```mermaid
sequenceDiagram
participant Caller as "调用方"
participant Converter as "ModelConverter"
participant Loader as "ModelLoader"
participant OSG as "osgDB"
participant Assimp as "Assimp"
Caller->>Converter : convertFile(input, format, output)
Converter->>Converter : 校验输入文件是否存在
alt 输出格式为 OSG
Converter->>Loader : loadFile(input)
Loader-->>Converter : osg : : Node
Converter->>OSG : writeNodeFile(node, path)
OSG-->>Converter : 成功或失败
else 输出格式为 Assimp
Converter->>Assimp : Importer.ReadFile
Assimp-->>Converter : aiScene
Converter->>Assimp : Exporter.Export
Assimp-->>Converter : AI_SUCCESS 或失败
else 不支持格式
Converter-->>Caller : 返回不支持格式错误
end
Converter-->>Caller : 成功返回空字符串
```

**图表来源**
- [src/converter/ModelConverter.cpp:144-176](file://src\converter\ModelConverter.cpp#L144-L176)
- [src/loader/ModelLoader.h:47-83](file://src\loader\ModelLoader.h#L47-L83)

**章节来源**
- [src/converter/ModelConverter.cpp:144-176](file://src\converter\ModelConverter.cpp#L144-L176)
- [src/loader/ModelLoader.h:47-83](file://src\loader\ModelLoader.h#L47-L83)

### exportNode 内存场景导出与 Assimp 中继机制

`exportNode` 用于把内存中的 `osg::Node` 直接导出到磁盘。其分派逻辑如下：

- 若节点为空，返回“无可导出内容”。
- 若输出路径没有扩展名，返回缺失扩展名错误。
- 若输出格式属于 OSG 支持范围，优先走 `exportWithOSG`。
- 若输出格式属于 Assimp 支持范围，走 `exportNodeWithAssimp`。
- 否则返回“不支持的输出格式”。

当目标格式需要 Assimp 时，由于 Assimp 只能从文件导出，代码会先通过 `exportWithOSG` 把内存场景写入临时 `.obj` 中继文件，再调用 `exportWithAssimp` 完成最终导出。该中继只包含几何与材质名称，不包含纹理文件。

```mermaid
flowchart TD
Entry(["exportNode(node, outputPath)"]) --> NullCheck{"node 为空？"}
NullCheck --> |是| ErrorNull["返回无可导出内容"]
NullCheck --> |否| ExtCheck{"输出扩展名存在？"}
ExtCheck --> |否| ErrorExt["返回缺失扩展名"]
ExtCheck --> |是| OSGCheck{"是否为 OSG 格式？"}
OSGCheck --> |是| OSGExport["exportWithOSG"]
OSGCheck --> |否| AssimpCheck{"是否为 Assimp 格式？"}
AssimpCheck --> |是| Relay["写临时 .obj 中继"]
Relay --> AssimpExport["exportWithAssimp(relay, output, format)"]
AssimpCheck --> |否| ErrorUnsupported["返回不支持格式"]
OSGExport --> Result{"写出成功？"}
AssimpExport --> Result
Result --> |是| Success(["返回空字符串"])
Result --> |否| ErrorFail["返回导出失败"]
```

**图表来源**
- [src/converter/ModelConverter.cpp:117-224](file://src\converter\ModelConverter.cpp#L117-L224)

**章节来源**
- [src/converter/ModelConverter.cpp:117-224](file://src\converter\ModelConverter.cpp#L117-L224)

### OSG 写盘与中文路径兼容

`exportWithOSG` 负责 OSG 原生写盘。它在写出前确保父目录存在，并把路径转为本地编码传给 `osgDB::writeNodeFile`。如果写出失败且路径包含非 ASCII 字符，则尝试写入 ASCII 临时路径后再拷贝到最终路径。这种设计解决了 Windows 上 OSG 使用本地编码导致的中文路径写盘失败问题。

```mermaid
flowchart TD
Start(["exportWithOSG(node, path)"]) --> EnsureDir["确保父目录存在"]
EnsureDir --> WriteDirect["直接写出到目标路径"]
WriteDirect --> WriteOK{"写出成功？"}
WriteOK --> |是| Done(["返回 true"])
WriteOK --> |否| AsciiCheck{"路径含非 ASCII？"}
AsciiCheck --> |否| ReturnFalse(["返回 false"])
AsciiCheck --> |是| TempWrite["写入 ASCII 临时路径"]
TempWrite --> CopyFinal["拷贝到最终路径"]
CopyFinal --> CopyOK{"拷贝成功？"}
CopyOK --> |是| Done
CopyOK --> |否| ReturnFalse
```

**图表来源**
- [src/converter/ModelConverter.cpp:178-206](file://src\converter\ModelConverter.cpp#L178-L206)
- [src/core/PathUtils.h:7-26](file://src\core\PathUtils.h#L7-L26)

**章节来源**
- [src/converter/ModelConverter.cpp:178-206](file://src\converter\ModelConverter.cpp#L178-L206)
- [src/core/PathUtils.h:7-26](file://src\core\PathUtils.h#L7-L26)

### Assimp 导出与 UTF-8 路径处理

`exportWithAssimp` 负责 Assimp 导入导出。它首先创建临时目录，并在输入路径含非 ASCII 字符时复制到 ASCII 临时路径，以避免部分插件对中文路径处理异常。随后使用 `Assimp::Importer` 读取文件，并应用三角化、合并相同顶点、按图元类型排序等后处理标志。

导出阶段，代码根据目标扩展名查找对应的 Assimp 导出格式 ID，然后调用 `Exporter.Export`。如果输出路径含非 ASCII 字符，则先写入临时路径再拷贝到最终路径。

```mermaid
flowchart TD
Start(["exportWithAssimp(input, output, format)"]) --> TempDir["创建临时目录"]
TempDir --> InputCheck{"输入路径含非 ASCII？"}
InputCheck --> |是| CopyInput["复制到 ASCII 临时输入"]
InputCheck --> |否| ReadFile["直接使用输入路径"]
CopyInput --> ReadFile
ReadFile --> Import["Assimp::Importer.ReadFile"]
Import --> ImportOK{"导入成功？"}
ImportOK --> |否| ReturnFalse(["返回 false"])
ImportOK --> |是| FindFormat["按扩展名查找导出格式 ID"]
FindFormat --> FormatFound{"找到格式 ID？"}
FormatFound --> |否| ReturnFalse
FormatFound --> |是| EnsureOutDir["确保输出父目录存在"]
EnsureOutDir --> OutputCheck{"输出路径含非 ASCII？"}
OutputCheck --> |是| TempOutput["写入 ASCII 临时输出"]
OutputCheck --> |否| DirectOutput["直接写出到目标路径"]
TempOutput --> ExportCall["Exporter.Export"]
DirectOutput --> ExportCall
ExportCall --> ExportOK{"导出成功？"}
ExportOK --> |否| ReturnFalse
ExportOK --> |是| NeedCopy{"需要拷贝到最终路径？"}
NeedCopy --> |是| CopyFinal["拷贝到最终路径"]
NeedCopy --> |否| Done(["返回 true"])
CopyFinal --> Done
```

**图表来源**
- [src/converter/ModelConverter.cpp:226-284](file://src\converter\ModelConverter.cpp#L226-L284)

**章节来源**
- [src/converter/ModelConverter.cpp:226-284](file://src\converter\ModelConverter.cpp#L226-L284)

### 与 UI 和批量任务的集成

UI 层通过 `MainWindowFileOps` 调用 `sceneExportFilter` 生成导出对话框过滤器，并调用 `exportNode` 完成场景导出。导出完成后，如果目标格式不是 OSG 原生格式，会提示用户“仅网格，不包含纹理”，因为 Assimp 中继路径不会携带纹理文件。

批量转换面板 `BatchConvertDialog` 则分别收集 OSG 与 Assimp 导出格式，构建下拉选项。批量任务执行器 `ConvertWorker` 在遇到模型类别时调用 `ModelConverter::convertFile`。

```mermaid
sequenceDiagram
participant User as "用户"
participant MainWindow as "MainWindowFileOps"
participant Dialog as "保存对话框"
participant Converter as "ModelConverter"
participant Assimp as "Assimp"
User->>MainWindow : 点击导出场景
MainWindow->>Dialog : 打开保存对话框
Dialog->>MainWindow : 返回输出路径
MainWindow->>Converter : exportNode(root, filePath)
Converter->>Converter : 判断输出格式
alt OSG 格式
Converter->>Converter : exportWithOSG
else Assimp 格式
Converter->>Converter : exportNodeWithAssimp
Converter->>Assimp : 导入中继 .obj 并导出
end
Converter-->>MainWindow : 返回错误信息或空字符串
MainWindow-->>User : 显示导出结果
```

**图表来源**
- [src/ui/MainWindowFileOps.cpp:750-777](file://src\ui\MainWindowFileOps.cpp#L750-L777)
- [src/ui/BatchConvertDialog.cpp:218-224](file://src\ui\BatchConvertDialog.cpp#L218-L224)
- [src/converter/ConvertWorker.cpp:23-42](file://src\converter\ConvertWorker.cpp#L23-L42)

**章节来源**
- [src/ui/MainWindowFileOps.cpp:750-777](file://src\ui\MainWindowFileOps.cpp#L750-L777)
- [src/ui/BatchConvertDialog.cpp:218-224](file://src\ui\BatchConvertDialog.cpp#L218-L224)
- [src/converter/ConvertWorker.cpp:23-42](file://src\converter\ConvertWorker.cpp#L23-L42)

## 依赖关系分析

`ModelConverter` 的依赖关系清晰且低耦合：

- 依赖 `FormatRegistry` 获取编译期候选格式。
- 依赖 `PathUtils` 处理路径、目录创建和编码转换。
- 依赖 `osgDB` 完成 OSG 原生写盘。
- 依赖 `Assimp` 完成跨格式导入导出。
- 依赖 `ModelLoader` 在 `convertFile` 中加载磁盘模型。

```mermaid
classDiagram
class ModelConverter {
+getOSGExportFormats() QStringList
+getAssimpExportFormats() QStringList
+getAllExportFormats() QStringList
+sceneExportFilter() QString
+isOSGExportFormat(format) bool
+isAssimpExportFormat(format) bool
+convertFile(inputPath, outputFormat, outputPath) QString
+exportNode(node, outputPath) QString
-exportWithOSG(node, outputPath) bool
-exportWithAssimp(inputPath, outputPath, format) bool
-exportNodeWithAssimp(node, outputPath, format) bool
}
class FormatRegistry {
+osgExportFormats() QStringList
+assimpExportFormats() QStringList
+modelExportFormats() QStringList
}
class PathUtils {
+ensureParentDirectory(filePath) bool
+containsNonAscii(text) bool
+toLocal8Bit(text) string
+toUtf8(text) string
}
class ModelLoader {
+loadFile(filePath) osg : : Node*
+getModelInfo() ModelInfo
}
class OSG {
+writeNodeFile(node, path) bool
}
class Assimp {
+Importer.ReadFile(path, flags) aiScene*
+Exporter.Export(scene, id, path) aiReturn
}
ModelConverter --> FormatRegistry : "查询候选格式"
ModelConverter --> PathUtils : "路径与编码适配"
ModelConverter --> ModelLoader : "加载磁盘模型"
ModelConverter --> OSG : "原生写盘"
ModelConverter --> Assimp : "跨格式导出"
```

**图表来源**
- [src/converter/ModelConverter.h:10-44](file://src\converter\ModelConverter.h#L10-L44)
- [src/core/FormatRegistry.h:17-73](file://src\core\FormatRegistry.h#L17-L73)
- [src/core/PathUtils.h:7-26](file://src\core\PathUtils.h#L7-L26)
- [src/loader/ModelLoader.h:47-83](file://src\loader\ModelLoader.h#L47-L83)

**章节来源**
- [src/converter/ModelConverter.h:10-44](file://src\converter\ModelConverter.h#L10-L44)
- [src/core/FormatRegistry.h:17-73](file://src\core\FormatRegistry.h#L17-L73)
- [src/core/PathUtils.h:7-26](file://src\core\PathUtils.h#L7-L26)
- [src/loader/ModelLoader.h:47-83](file://src\loader\ModelLoader.h#L47-L83)

## 性能与扩展建议

### 性能优化要点

- **优先使用 OSG 原生写盘**：当目标格式同时被 OSG 和 Assimp 支持时，`exportNode` 会优先走 OSG 路径，避免额外的临时文件读写。
- **减少不必要的临时文件**：`exportWithAssimp` 仅在输入或输出路径含非 ASCII 字符时才使用临时目录，降低磁盘开销。
- **复用格式枚举结果**：UI 层应缓存 `sceneExportFilter` 或 `getExportFormatsFilter` 的结果，避免每次打开对话框都重新枚举 Assimp 导出器。
- **合理设置 Assimp 后处理标志**：当前使用三角化、合并顶点和按图元类型排序，可根据模型复杂度调整以减少 CPU 开销。

### 自定义导出格式扩展

若要新增自定义导出格式，可按以下方式扩展：

1. **扩展 OSG 路径**：确保 OSG 已安装对应写出插件，并在 `FormatRegistry::osgExportFormats` 中添加扩展名。运行时会自动通过 `osgDB::Registry` 筛选。
2. **扩展 Assimp 路径**：确保 Assimp 已启用对应导出器。`getAssimpExportFormats` 会从运行时导出器表自动发现新格式。
3. **更新 UI 过滤器**：`sceneExportFilter` 会自动包含新发现的格式，无需手动修改。
4. **验证端到端流程**：参考测试用例，确保新格式既能枚举又能真正写出文件。

### 常见问题解决方案

- **中文路径写盘失败**：`exportWithOSG` 和 `exportWithAssimp` 已内置非 ASCII 路径中转逻辑。若仍失败，请检查临时目录权限和目标路径父目录是否存在。
- **纹理未随导出**：Assimp 中继路径只包含几何与材质名称，不包含纹理文件。如需纹理，应在导出后单独处理纹理资源。
- **格式枚举为空**：检查 OSG 插件是否安装完整，以及 Assimp 是否启用了所需导出器。可通过 `getOSGExportFormats` 和 `getAssimpExportFormats` 调试。
- **导出失败但无明确错误**：查看返回的错误字符串，并结合日志定位具体步骤。`convertFile` 和 `exportNode` 都会返回可读错误信息。

[本节为通用指导，不直接分析具体文件]

## 故障排查

常见错误及处理方式：

| 错误场景 | 可能原因 | 处理方式 |
|---|---|---|
| 输入文件不存在 | 路径错误或文件被删除 | 检查 `inputPath` 有效性 |
| 缺少输出扩展名 | 输出路径未指定后缀 | 补充扩展名或使用默认后缀 |
| 不支持的输出格式 | 格式不在 OSG 或 Assimp 支持范围内 | 检查 `isOSGExportFormat` 与 `isAssimpExportFormat` |
| OSG 写出失败 | 插件未安装或路径编码问题 | 检查插件安装情况与非 ASCII 路径处理 |
| Assimp 导入失败 | 文件格式不被 Assimp 识别 | 检查输入格式和后处理标志 |
| Assimp 导出失败 | 目标格式 ID 未找到或导出参数无效 | 检查扩展名与导出器配置 |
| 纹理未导出 | Assimp 中继路径不含纹理 | 单独处理纹理资源 |

**章节来源**
- [src/converter/ModelConverter.cpp:117-284](file://src\converter\ModelConverter.cpp#L117-L284)
- [tests/tst_modelconverter.cpp:1-108](file://tests\tst_modelconverter.cpp#L1-L108)

## 结论

`ModelConverter` 提供了稳定、可扩展的模型格式转换能力。它通过 OSG 原生写盘和 Assimp 导出两条路径，覆盖了广泛的目标格式，并妥善处理了中文路径、临时文件和纹理限制等实际问题。其静态接口设计使其易于集成到 UI、工作线程和批量任务中。通过 `FormatRegistry` 和 `PathUtils` 的配合，格式枚举和路径处理保持一致性。未来扩展新格式时，只需关注插件安装和运行时枚举即可。

[本节为总结，不直接分析具体文件]

## 附录：集成示例

以下示例展示如何在不同场景中使用 `ModelConverter`。

### 从磁盘文件转换

```cpp
QString error = ModelConverter::convertFile(
    inputPath,
    outputFormat,
    outputPath);
if (!error.isEmpty()) {
    // 处理错误
}
```

该调用会先校验输入文件，再根据输出格式选择 OSG 或 Assimp 路径。

### 从内存场景导出

```cpp
QString error = ModelConverter::exportNode(
    rootNode,
    outputPath);
if (!error.isEmpty()) {
    // 处理错误
}
```

该方法会根据输出扩展名自动选择 OSG 或 Assimp 路径。若目标格式需要 Assimp，会先写入临时 `.obj` 中继文件。

### 获取导出格式列表

```cpp
QStringList osgFormats = ModelConverter::getOSGExportFormats();
QStringList assimpFormats = ModelConverter::getAssimpExportFormats();
QStringList allFormats = ModelConverter::getAllExportFormats();
QString filter = ModelConverter::sceneExportFilter();
```

这些方法可用于填充 UI 下拉框或保存对话框过滤器。

### 在批量任务中使用

```cpp
QString error = ConvertWorker::convertOne(task, inputPath, outputPath);
```

`ConvertWorker` 在模型类别下会调用 `ModelConverter::convertFile`，从而实现统一的批量转换流程。

**章节来源**
- [src/converter/ModelConverter.cpp:117-284](file://src\converter\ModelConverter.cpp#L117-L284)
- [src/converter/ConvertWorker.cpp:23-42](file://src\converter\ConvertWorker.cpp#L23-L42)
- [src/ui/MainWindowFileOps.cpp:750-777](file://src\ui\MainWindowFileOps.cpp#L750-L777)