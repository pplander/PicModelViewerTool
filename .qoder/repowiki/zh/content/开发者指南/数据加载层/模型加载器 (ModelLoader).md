# 模型加载器 (ModelLoader)

<cite>
**本文引用的文件**   
- [src/loader/ModelLoader.h](file://src/loader/ModelLoader.h)
- [src/loader/ModelLoader.cpp](file://src/loader/ModelLoader.cpp)
- [src/core/FormatRegistry.h](file://src/core/FormatRegistry.h)
- [src/core/FormatRegistry.cpp](file://src/core/FormatRegistry.cpp)
- [src/ui/LoadCoordinator.h](file://src/ui/LoadCoordinator.h)
- [src/ui/LoadCoordinator.cpp](file://src/ui/LoadCoordinator.cpp)
- [tests/tst_loader.cpp](file://tests/tst_loader.cpp)
- [tests/tst_pipeline.cpp](file://tests/tst_pipeline.cpp)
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
10. [附录：使用示例与最佳实践](#附录使用示例与最佳实践)

## 简介

`ModelLoader` 是本项目中统一的 3D 模型加载入口。它对外暴露简洁的同步接口，内部统一协调 `osgDB` 原生加载器和 `Assimp` 通用加载器，并在加载完成后自动统计几何信息、材质纹理数量以及包围盒范围。其设计目标包括：

- 提供稳定、可跨线程传递的加载结果值语义。
- 优先使用 `osgDB` 保证原生格式保真度，失败时回退到 `Assimp`。
- 通过 `FormatRegistry` 统一管理扩展名、类别和加载器映射。
- 在加载失败或检测到 OSG 致命问题时主动拒绝场景，避免渲染崩溃。
- 为上层 UI 和批量转换流程提供一致的统计信息和错误语义。

## 项目结构

`ModelLoader` 位于 `src/loader` 目录，属于“数据加载层”。它与以下模块协作：

- `core/FormatRegistry`：集中管理扩展名、文件格式类别、按加载器分类的导入扩展列表。
- `loader/AssimpToOSGConverter`：把 Assimp 场景转换为 OSG 节点树。
- `ui/LoadCoordinator`：汇总多个异步加载结果，累计顶点数、面数和文件大小。
- 测试用例：验证加载成功路径、缺失文件、未知扩展名、Draco 压缩 glTF 等边界行为。

```mermaid
graph TB
ModelLoader["ModelLoader<br/>统一加载入口"] --> FormatRegistry["FormatRegistry<br/>扩展名与加载器映射"]
ModelLoader --> OSGDB["osgDB<br/>原生格式读取"]
ModelLoader --> Assimp["Assimp<br/>通用格式读取"]
Assimp --> Converter["AssimpToOSGConverter<br/>场景转 OSG 节点"]
ModelLoader --> Result["ModelLoadResult<br/>节点 + 统计 + 错误"]
Result --> Coordinator["LoadCoordinator<br/>结果汇总与场景替换策略"]
```

**图表来源** 
- [src/loader/ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)
- [src/core/FormatRegistry.cpp:150-175](file://src/core/FormatRegistry.cpp#L150-L175)
- [src/ui/LoadCoordinator.cpp:61-92](file://src/ui/LoadCoordinator.cpp#L61-L92)

**章节来源**
- [src/loader/ModelLoader.h:1-83](file://src/loader/ModelLoader.h#L1-L83)
- [src/loader/ModelLoader.cpp:1-388](file://src/loader/ModelLoader.cpp#L1-L388)
- [src/core/FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [src/core/FormatRegistry.cpp:1-307](file://src/core/FormatRegistry.cpp#L1-L307)
- [src/ui/LoadCoordinator.h:32-62](file://src/ui/LoadCoordinator.h#L32-L62)
- [src/ui/LoadCoordinator.cpp:58-117](file://src/ui/LoadCoordinator.cpp#L58-L117)

## 核心组件

### 统一加载接口

`ModelLoader` 提供两种加载模式：

| 接口 | 返回值 | 所有权语义 | 典型用途 |
|---|---|---|---|
| `loadResult(filePath)` | `ModelLoadResult` | 值语义，包含 `osg::ref_ptr<osg::Node>` | 推荐用法；可跨线程信号传递；失败时 `error` 非空 |
| `loadFile(filePath)` | `osg::Node*` | 裸指针所有权转移给调用方 | 兼容旧代码；内部仍走 `loadResult` |

`loadResult()` 会先校验文件是否存在，再根据扩展名决定加载顺序，最后计算模型统计信息并返回完整结果。`loadFile()` 只是对 `loadResult()` 的薄封装，并把引用计数释放后的裸指针交给调用者。

**章节来源**
- [src/loader/ModelLoader.h:54-67](file://src/loader/ModelLoader.h#L54-L67)
- [src/loader/ModelLoader.cpp:95-177](file://src/loader/ModelLoader.cpp#L95-L177)

### 加载结果与模型信息

`ModelLoadResult` 是一次加载的完整值语义结果，包含：

- `node`：成功加载的 OSG 场景根节点。
- `info`：`ModelInfo`，描述文件、几何统计、包围盒、动画标记和实际使用的加载器。
- `filePath`：原始输入路径。
- `error`：空字符串表示成功，否则保存用户可读的错误信息。

`ModelInfo` 字段含义如下：

| 字段 | 类型 | 含义 |
|---|---|---|
| `fileName` | `QString` | 文件名 |
| `filePath` | `QString` | 完整路径 |
| `format` | `QString` | 大写扩展名，例如 `OBJ` |
| `fileSize` | `qint64` | 文件大小 |
| `vertexCount` | `int` | 所有几何体的顶点总数 |
| `faceCount` | `int` | 三角形、四边形、多边形等换算后的面数 |
| `meshCount` | `int` | 几何体数量 |
| `materialCount` | `int` | 带材质的几何体数量 |
| `textureCount` | `int` | 带纹理属性的几何体数量 |
| `boundingBoxMinX/Y/Z` | `double` | 包围盒最小坐标 |
| `boundingBoxMaxX/Y/Z` | `double` | 包围盒最大坐标 |
| `boundingBoxSizeX/Y/Z` | `double` | 包围盒尺寸 |
| `hasAnimation` | `bool` | 是否包含动画（当前未由加载器填充） |
| `animationCount` | `int` | 动画数量（当前未由加载器填充） |
| `loaderUsed` | `QString` | `"OSG"` 或 `"Assimp"` |

**章节来源**
- [src/loader/ModelLoader.h:10-45](file://src/loader/ModelLoader.h#L10-L45)
- [src/loader/ModelLoader.cpp:238-264](file://src/loader/ModelLoader.cpp#L238-L264)

## 架构总览

`ModelLoader` 的核心职责是“选择加载器、处理失败、统计信息、返回统一结果”。整体流程如下：

```mermaid
flowchart TD
Start(["开始 loadResult"]) --> CheckFile["检查文件是否存在"]
CheckFile --> Exists{"存在且是文件?"}
Exists --> |否| ReturnMissing["设置错误并返回"]
Exists --> |是| ClearOsgFatal["清除 OSG 致命问题标记"]
ClearOsgFatal --> TryOSGFirst["尝试 osgDB 加载"]
TryOSGFirst --> OsgSuccess{"OSG 成功?"}
OsgSuccess --> |是| MarkOSG["记录 loaderUsed = OSG"]
OsgSuccess --> |否| TryAssimp["尝试 Assimp 加载"]
MarkOSG --> FinalCheck["最终检查"]
TryAssimp --> AssimpSuccess{"Assimp 成功?"}
AssimpSuccess --> |是| MarkAssimp["记录 loaderUsed = Assimp"]
AssimpSuccess --> |否| TryOSGAgain["再次尝试 osgDB"]
MarkAssimp --> FinalCheck
TryOSGAgain --> OsgFinal{"OSG 再次成功?"}
OsgFinal --> |是| MarkOSGAgain["记录 loaderUsed = OSG"]
OsgFinal --> |否| LoadFailed["加载失败"]
MarkOSGAgain --> FinalCheck
FinalCheck --> FatalCheck{"OSG 致命问题?"}
FatalCheck --> |是| RejectCorrupt["拒绝并返回损坏文件错误"]
FatalCheck --> |否| CalculateInfo["计算模型信息与包围盒"]
CalculateInfo --> EmitSuccess["发出加载完成信号"]
EmitSuccess --> End(["返回 ModelLoadResult"])
LoadFailed --> EmitFailure["发出加载失败信号"]
EmitFailure --> End
ReturnMissing --> End
RejectCorrupt --> End
```

**图表来源** 
- [src/loader/ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)

## 详细组件分析

### 统一接口设计：loadResult() 与 loadFile()

`loadResult()` 是推荐接口。它不抛出异常，而是通过 `ModelLoadResult.error` 表达失败原因，并通过 `loadFinished` 信号通知 UI。`loadFile()` 保留旧接口兼容性，内部调用 `loadResult()`，再把 `osg::ref_ptr` 释放后的裸指针交给调用方。

这种设计的优势在于：

- 上层无需关心底层是 `osgDB` 还是 `Assimp`。
- 失败路径统一，便于 UI 显示一致的错误提示。
- 值语义结果可以安全地跨线程传递。

```mermaid
sequenceDiagram
participant Caller as "调用方"
participant Loader as "ModelLoader"
participant Registry as "FormatRegistry"
participant OSG as "osgDB"
participant AI as "Assimp"
participant Conv as "AssimpToOSGConverter"
Caller->>Loader : loadResult(filePath)
Loader->>Loader : 校验文件存在性
Loader->>Registry : isOSGFormat(ext)
Registry-->>Loader : true 或 false
alt OSG 格式
Loader->>OSG : readNodeFile
OSG-->>Loader : Node 或空
end
alt OSG 失败或 Assimp 格式
Loader->>AI : ReadFile
AI-->>Loader : scene 或失败
Loader->>Conv : convert(scene, basePath)
Conv-->>Loader : osg : : Node 或空
end
alt 最终仍为空
Loader->>OSG : 最后一次尝试
end
Loader->>Loader : 计算 ModelInfo
Loader-->>Caller : ModelLoadResult
```

**图表来源** 
- [src/loader/ModelLoader.cpp:95-177](file://src/loader/ModelLoader.cpp#L95-L177)
- [src/loader/ModelLoader.cpp:179-236](file://src/loader/ModelLoader.cpp#L179-L236)

**章节来源**
- [src/loader/ModelLoader.h:54-67](file://src/loader/ModelLoader.h#L54-L67)
- [src/loader/ModelLoader.cpp:95-177](file://src/loader/ModelLoader.cpp#L95-L177)

### 优先加载 osgDB 与 Assimp 回退机制

加载顺序遵循以下规则：

1. 如果扩展名被标记为 OSG 格式，则优先调用 `osgDB`。
2. 如果 OSG 失败，并且扩展名被标记为 Assimp 格式，或者 Assimp 自身能识别该扩展名，则调用 `Assimp`。
3. 如果仍然失败，再给 `osgDB` 一次机会，以支持未在格式表中注册但运行时插件可能处理的扩展名。
4. 若最终没有节点，返回失败结果。
5. 若 OSG 报告过致命问题，说明场景结构可能残缺，直接拒绝并返回“不支持或损坏”的错误。

此外，当路径包含非 ASCII 字符时，`loadWithOSG()` 和 `loadWithAssimp()` 都会尝试复制到临时 ASCII 目录后再读取，从而规避第三方库对非 ASCII 路径的支持缺陷。

```mermaid
flowchart TD
Ext["扩展名"] --> OsgCheck{"isOSGFormat?"}
OsgCheck --> |是| OsgLoad["osgDB 加载"]
OsgCheck --> |否| AssimpCheck{"isAssimpFormat 或 Assimp 能识别?"}
OsgLoad --> OsgOk{"成功?"}
OsgOk --> |是| UseOSG["使用 OSG 结果"]
OsgOk --> |否| AssimpLoad["Assimp 加载"]
AssimpCheck --> |是| AssimpLoad
AssimpCheck --> |否| FallbackOSG["最后尝试 osgDB"]
AssimpLoad --> AssimpOk{"成功?"}
AssimpOk --> |是| UseAssimp["使用 Assimp 结果"]
AssimpOk --> |否| FallbackOSG
FallbackOSG --> Final{"有节点?"}
Final --> |是| UseResult["进入统计阶段"]
Final --> |否| Fail["返回失败"]
```

**图表来源** 
- [src/loader/ModelLoader.cpp:115-147](file://src/loader/ModelLoader.cpp#L115-L147)
- [src/loader/ModelLoader.cpp:179-236](file://src/loader/ModelLoader.cpp#L179-L236)

**章节来源**
- [src/loader/ModelLoader.cpp:115-147](file://src/loader/ModelLoader.cpp#L115-L147)
- [src/loader/ModelLoader.cpp:179-236](file://src/loader/ModelLoader.cpp#L179-L236)

### 格式查询功能：getSupportedFormats()、isOSGFormat()、isAssimpFormat()

格式查询全部委托给 `FormatRegistry`：

- `getSupportedFormats()`：返回模型类别下所有可导入扩展名。
- `getSupportedFormatsFilter()`：生成打开对话框过滤器，包含“全部支持格式”和常见模型分组。
- `isOSGFormat(extension)`：判断扩展名是否由 `OSG` 加载器负责。
- `isAssimpFormat(extension)`：判断扩展名是否由 `Assimp` 加载器负责。

`FormatRegistry` 中的模型加载器划分来自静态表：

- `OSG` 侧包含 `osg`、`osgb`、`osgt`、`osgx`、`ive`、`obj`、`3ds`、`dae`、`stl`、`ply` 等。
- `Assimp` 侧包含 `fbx`、`gltf`、`glb`、`stp`、`x3d`、`blend`、`ifc` 等。

因此，`isOSGFormat()` 和 `isAssimpFormat()` 的结果完全由这张表决定，而 `ModelLoader` 只负责按结果调度加载器。

**章节来源**
- [src/loader/ModelLoader.cpp:345-387](file://src/loader/ModelLoader.cpp#L345-L387)
- [src/core/FormatRegistry.cpp:22-41](file://src/core/FormatRegistry.cpp#L22-L41)
- [src/core/FormatRegistry.cpp:150-175](file://src/core/FormatRegistry.cpp#L150-L175)

### 几何统计与包围盒计算

`calculateModelInfo()` 负责填充 `ModelInfo` 的文件级信息，并调用 `countGeometry()` 遍历 OSG 节点树统计几何数据。随后使用 `ComputeBoundsVisitor` 计算包围盒。

几何统计逻辑要点：

- 遍历所有 `Geode`。
- 每个 `Geometry` 计为一个网格。
- 顶点数来自 `VertexArray` 的元素数量。
- 面数根据 `PrimitiveSet` 的模式换算：
  - 三角形：索引数除以 3。
  - 三角带或三角扇：索引数减 2。
  - 四边形：索引数除以 4 再乘以 2。
  - 多边形或其他：按 1 个面估算。
- 材质和纹理数量基于 `StateSet` 中是否存在 `MATERIAL` 和 `TEXTURE` 属性。

包围盒计算使用 OSG 内置访问器，得到最小点、最大点和尺寸。

```mermaid
flowchart TD
Node["osg::Node"] --> Visit["遍历 Geode"]
Visit --> Geometry["Geometry"]
Geometry --> Mesh["网格计数加一"]
Geometry --> Vertices["顶点数组元素累加"]
Geometry --> Primitives["遍历 PrimitiveSet"]
Primitives --> Tri["三角形：索引/3"]
Primitives --> Strip["三角带/扇：索引-2"]
Primitives --> Quad["四边形：索引/4*2"]
Primitives --> Poly["其他：按 1 面"]
Geometry --> State["StateSet"]
State --> Material["检测 MATERIAL"]
State --> Texture["检测 TEXTURE"]
Node --> Bounds["ComputeBoundsVisitor"]
Bounds --> Box["包围盒最小/最大/尺寸"]
```

**图表来源** 
- [src/loader/ModelLoader.cpp:238-343](file://src/loader/ModelLoader.cpp#L238-L343)

**章节来源**
- [src/loader/ModelLoader.cpp:238-343](file://src/loader/ModelLoader.cpp#L238-L343)

### 错误处理机制

`ModelLoader` 的错误处理覆盖以下场景：

| 场景 | 处理方式 |
|---|---|
| 文件不存在或不是文件 | 设置错误消息并返回 |
| OSG 和 Assimp 都失败 | 记录警告日志，返回失败结果 |
| OSG 报告致命问题 | 释放节点，返回“不支持或损坏”错误 |
| Assimp 导入失败 | 记录错误字符串并返回空节点 |
| Assimp 场景不完整或缺根节点 | 尝试 ASCII 临时路径后仍失败则返回空节点 |
| 非 ASCII 路径 | 复制到临时 ASCII 目录重试 |

UI 层通过 `loadFinished` 信号接收成功或失败消息，`LoadCoordinator` 会把失败信息汇总为首次错误，并累计成功加载的文件数、顶点数、面数和文件大小。

**章节来源**
- [src/loader/ModelLoader.cpp:100-166](file://src/loader/ModelLoader.cpp#L100-L166)
- [src/loader/ModelLoader.cpp:199-236](file://src/loader/ModelLoader.cpp#L199-L236)
- [src/ui/LoadCoordinator.cpp:61-92](file://src/ui/LoadCoordinator.cpp#L61-L92)

### 性能优化策略

`ModelLoader` 的性能相关设计包括：

- **单次遍历统计**：`countGeometry()` 使用自定义 `NodeVisitor` 一次性遍历节点树，避免重复扫描。
- **包围盒一次计算**：使用 `ComputeBoundsVisitor` 一次性计算全局包围盒。
- **ASCII 路径复制仅必要时执行**：只有路径包含非 ASCII 字符时才创建临时目录并复制文件。
- **Assimp 扩展名缓存**：`assimpHandles()` 在静态变量中缓存 Assimp 支持的扩展名集合，避免每次调用都重新查询。
- **失败快速返回**：文件不存在、节点为空、场景不完整等情况尽早返回，减少无效后续处理。
- **值语义结果**：`ModelLoadResult` 可直接跨线程传递，避免共享状态竞争。

**章节来源**
- [src/loader/ModelLoader.cpp:28-79](file://src/loader/ModelLoader.cpp#L28-L79)
- [src/loader/ModelLoader.cpp:238-343](file://src/loader/ModelLoader.cpp#L238-L343)

## 依赖关系分析

`ModelLoader` 的依赖关系如下：

```mermaid
classDiagram
class ModelLoader {
+loadResult(filePath) ModelLoadResult
+loadFile(filePath) osg : : Node*
+getModelInfo() ModelInfo
+getSupportedFormats() QStringList
+getSupportedFormatsFilter() QStringList
+isOSGFormat(extension) bool
+isAssimpFormat(extension) bool
-loadWithOSG(filePath) osg : : Node*
-loadWithAssimp(filePath) osg : : Node*
-calculateModelInfo(node, filePath, loaderUsed) void
-countGeometry(node, vertexCount, faceCount, meshCount, materialCount, textureCount) void
}
class ModelLoadResult {
+node osg : : ref_ptr~osg : : Node~
+info ModelInfo
+filePath QString
+error QString
+isValid() bool
}
class ModelInfo {
+fileName QString
+filePath QString
+format QString
+fileSize qint64
+vertexCount int
+faceCount int
+meshCount int
+materialCount int
+textureCount int
+boundingBoxMinX double
+boundingBoxMaxX double
+boundingBoxSizeX double
+hasAnimation bool
+animationCount int
+loaderUsed QString
}
class FormatRegistry {
+importExtensions(category) QStringList
+importExtensionsByLoader(loader) QStringList
+allExtensions() QStringList
}
class LoadCoordinator {
+recordModelResult(result) bool
+primaryInfo() ModelInfo
+vertexCount() int
+faceCount() int
}
ModelLoader --> ModelLoadResult : "返回"
ModelLoadResult --> ModelInfo : "包含"
ModelLoader --> FormatRegistry : "查询扩展名"
LoadCoordinator --> ModelLoadResult : "消费结果"
```

**图表来源** 
- [src/loader/ModelLoader.h:10-83](file://src/loader/ModelLoader.h#L10-L83)
- [src/core/FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [src/ui/LoadCoordinator.h:32-62](file://src/ui/LoadCoordinator.h#L32-L62)

**章节来源**
- [src/loader/ModelLoader.h:1-83](file://src/loader/ModelLoader.h#L1-L83)
- [src/core/FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [src/ui/LoadCoordinator.h:32-62](file://src/ui/LoadCoordinator.h#L32-L62)

## 性能考虑

从实现角度看，`ModelLoader` 已经做了多项实用优化：

- 几何统计采用单次深度优先遍历，时间复杂度与节点和几何体数量线性相关。
- 包围盒计算由 OSG 内部优化，避免手动递归。
- Assimp 扩展名查询只初始化一次。
- 非 ASCII 路径复制仅在必要时发生。
- 失败路径尽早返回，避免无意义资源分配。

对于超大模型，建议：

- 在后台线程中使用 `AsyncModelLoader` 或自行包装 `ModelLoader`。
- 对极大规模场景考虑分块加载或流式处理。
- 避免在 UI 主线程直接调用 `loadResult()`。
- 对频繁调用的扩展名判断复用 `FormatRegistry` 的结果。

[本节为通用性能指导，不直接分析具体文件]

## 故障排查指南

常见问题及定位方式：

| 现象 | 可能原因 | 排查建议 |
|---|---|---|
| 加载返回失败 | 文件不存在、扩展名不受支持、插件缺失 | 检查 `result.error` 和 `FormatRegistry::isSupported()` |
| OSG 加载失败但 Assimp 成功 | 本机缺少 OSG 插件 | 查看 `loaderUsed` 是否为 `Assimp` |
| 非 ASCII 路径无法加载 | 第三方库路径限制 | 确认临时 ASCII 复制是否生效 |
| 场景结构残缺导致崩溃风险 | OSG 致命问题 | 检查 `Logger::fatalOsgIssueDetected()` 分支 |
| Draco 压缩 glTF 失败 | Assimp 不支持 Draco | 参考测试用例中的预期行为 |
| 统计信息为 0 | 节点为空或几何体未被正确构建 | 检查 `countGeometry()` 遍历路径 |

测试用例覆盖了以下关键路径：

- 正常加载并验证顶点数和三角形数。
- 异步加载结果通过信号返回。
- 缺失文件返回错误而不是崩溃。
- 未知扩展名被拒绝。
- Draco 压缩 glTF 被拒绝。

**章节来源**
- [tests/tst_loader.cpp:20-41](file://tests/tst_loader.cpp#L20-L41)
- [tests/tst_pipeline.cpp:312-350](file://tests/tst_pipeline.cpp#L312-L350)

## 结论

`ModelLoader` 通过统一接口屏蔽了 `osgDB` 与 `Assimp` 的差异，提供了稳定的加载语义、完整的模型统计信息和健壮的失败处理。配合 `FormatRegistry` 的集中格式管理，新增格式只需修改一张表即可影响 UI 过滤器和加载分发。对于上层应用，推荐使用 `loadResult()` 获取值语义结果，并通过 `loadFinished` 信号或 `LoadCoordinator` 汇总结果。

## 附录：使用示例与最佳实践

### 推荐用法

- 始终优先使用 `loadResult()`。
- 检查 `result.isValid()` 和 `result.error`。
- 使用 `result.info` 展示文件大小、顶点数、面数和包围盒。
- 使用 `result.info.loaderUsed` 了解实际使用的加载器。
- 在 UI 层通过 `loadFinished` 信号更新进度或错误提示。

### 兼容旧接口

- 若已有代码使用 `loadFile()`，可继续使用该接口。
- 注意返回值是裸指针，调用方需承担释放责任。
- 统计信息可通过 `getModelInfo()` 获取。

### 自定义加载器集成指南

当前 `ModelLoader` 的加载器选择由 `FormatRegistry` 中的 `loader` 字段决定。若要集成新的加载器，建议：

1. 在 `FormatRegistry` 的静态表中新增扩展名与加载器映射。
2. 若新加载器需要独立入口，可在 `ModelLoader` 中新增类似 `loadWithXXX()` 的方法。
3. 在 `loadResult()` 的加载顺序中加入新加载器的尝试分支。
4. 确保失败路径记录日志并返回空节点。
5. 更新 `getSupportedFormatsFilter()` 的 UI 过滤器。
6. 补充测试用例，覆盖成功、失败、非 ASCII 路径和已知限制。

### 最佳实践

- 不要在 UI 主线程执行重型加载。
- 对大模型启用异步加载。
- 对批量导入使用 `LoadCoordinator` 汇总结果。
- 对未知扩展名提前过滤，减少无效加载尝试。
- 对非 ASCII 路径保持宽容，利用临时 ASCII 复制机制。
- 对 OSG 致命问题保持防御，避免渲染崩溃。

**章节来源**
- [src/loader/ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)
- [src/core/FormatRegistry.cpp:22-41](file://src/core/FormatRegistry.cpp#L22-L41)
- [src/ui/LoadCoordinator.cpp:61-92](file://src/ui/LoadCoordinator.cpp#L61-L92)
- [tests/tst_loader.cpp:20-41](file://tests/tst_loader.cpp#L20-L41)
- [tests/tst_pipeline.cpp:312-350](file://tests/tst_pipeline.cpp#L312-L350)