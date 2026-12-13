# 加载器API

<cite>
**本文引用的文件**
- [ModelLoader.h](file://src/loader/ModelLoader.h)
- [ModelLoader.cpp](file://src/loader/ModelLoader.cpp)
- [AsyncModelLoader.h](file://src/loader/AsyncModelLoader.h)
- [AsyncModelLoader.cpp](file://src/loader/AsyncModelLoader.cpp)
- [GdalRasterLoader.h](file://src/loader/GdalRasterLoader.h)
- [GdalRasterLoader.cpp](file://src/loader/GdalRasterLoader.cpp)
- [GdalVectorLoader.h](file://src/loader/GdalVectorLoader.h)
- [GdalVectorLoader.cpp](file://src/loader/GdalVectorLoader.cpp)
- [AssimpToOSGConverter.h](file://src/loader/AssimpToOSGConverter.h)
- [AssimpToOSGConverter.cpp](file://src/loader/AssimpToOSGConverter.cpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能考量与优化建议](#性能考量与优化建议)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)

## 简介
本文件为 PicModelViewerTool 的“加载器API”提供系统化文档，覆盖模型、栅格与矢量数据的统一加载流程。重点包括：
- ModelLoader 模型加载器：多格式支持、加载状态管理、错误处理与统计信息计算。
- AsyncModelLoader 异步加载器：线程安全、队列合并、进度回调与取消机制。
- GdalRasterLoader 栅格加载器：地理数据读取、坐标系元数据、像素缩放与RGBA合成。
- GdalVectorLoader 矢量加载器：要素解析、属性数据处理、边界框聚合与截断保护。
- AssimpToOSGConverter 转换器：Assimp场景到OSG节点树转换、几何重建与材质映射。

该API面向UI层与渲染管线，提供稳定、可观测且可取消的加载体验，同时兼顾大文件与第三方库兼容性。

## 项目结构
加载器相关代码集中在 src/loader 目录，按职责划分：
- 模型加载：ModelLoader、AsyncModelLoader、AssimpToOSGConverter
- 地理数据：GdalRasterLoader、GdalVectorLoader
- 辅助类型：ModelInfo、ModelLoadResult、GdalRasterMeta、GdalVectorData（在头文件中声明或引用）

```mermaid
graph TB
subgraph "模型加载"
ML["ModelLoader<br/>统一入口"]
AML["AsyncModelLoader<br/>异步调度"]
ATOC["AssimpToOSGConverter<br/>Assimp→OSG"]
end
subgraph "地理数据"
GRL["GdalRasterLoader<br/>栅格"]
GVL["GdalVectorLoader<br/>矢量"]
end
UI["界面/上层调用者"] --> AML
AML --> ML
ML --> ATOC
UI --> GRL
UI --> GVL
```

[此图为概念性结构示意，不直接映射具体源码文件]

## 核心组件
- ModelLoader：负责选择加载后端（优先OSG，回退Assimp），返回完整结果（节点+统计+错误信息）。
- AsyncModelLoader：封装后台线程，串行执行请求，提供开始/完成/取消信号与忙闲状态。
- GdalRasterLoader：打开GDAL栅格数据集，提取CRS/数据类型/波段数/尺寸/像素大小，缩放到合理分辨率并生成RGBA图像。
- GdalVectorLoader：打开GDAL矢量数据集，遍历图层与要素，扁平化几何为特征列表，聚合CRS/几何类型/边界框，限制最大要素数量。
- AssimpToOSGConverter：递归遍历Assimp场景图，构建OSG节点树，重建顶点/法线/UV/颜色/索引，应用材质与纹理。

**章节来源**
- [ModelLoader.h:10-45](file://src/loader/ModelLoader.h#L10-L45)
- [ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)
- [AsyncModelLoader.h:13-55](file://src/loader/AsyncModelLoader.h#L13-L55)
- [AsyncModelLoader.cpp:9-54](file://src/loader/AsyncModelLoader.cpp#L9-L54)
- [GdalRasterLoader.h:7-29](file://src/loader/GdalRasterLoader.h#L7-L29)
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)
- [GdalVectorLoader.h:7-18](file://src/loader/GdalVectorLoader.h#L7-L18)
- [GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
- [AssimpToOSGConverter.h:13-38](file://src/loader/AssimpToOSGConverter.h#L13-L38)
- [AssimpToOSGConverter.cpp:33-42](file://src/loader/AssimpToOSGConverter.cpp#L33-L42)

## 架构总览
加载器API的整体交互如下：
- 上层通过 AsyncModelLoader.requestLoad 提交模型加载请求；内部在工作线程中调用 ModelLoader.loadResult。
- ModelLoader 根据扩展名与注册表决定使用 OSG 或 Assimp 加载；失败时尝试回退策略。
- Assimp 场景由 AssimpToOSGConverter 转换为 OSG 节点树。
- 栅格与矢量数据分别通过 GdalRasterLoader 与 GdalVectorLoader 读取，输出 osg::Image 或 GdalVectorData。

```mermaid
sequenceDiagram
participant UI as "调用方"
participant AML as "AsyncModelLoader"
participant ML as "ModelLoader"
participant OSG as "osgDB"
participant AI as "Assimp"
participant Cvt as "AssimpToOSGConverter"
UI->>AML : requestLoad(filePath)
AML->>AML : 入队/去重/设置忙状态
AML->>ML : loadResult(filePath)
ML->>OSG : readNodeFile(...)
alt OSG成功
OSG-->>ML : Node*
else OSG失败或非原生
ML->>AI : Importer.ReadFile(...)
AI-->>ML : aiScene*
ML->>Cvt : convert(scene, modelPath)
Cvt-->>ML : osg : : Node*
end
ML-->>AML : ModelLoadResult
AML-->>UI : loadStarted / loadResultReady / busyChanged
```

**图表来源**
- [AsyncModelLoader.cpp:103-160](file://src/loader/AsyncModelLoader.cpp#L103-L160)
- [ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)
- [AssimpToOSGConverter.cpp:33-42](file://src/loader/AssimpToOSGConverter.cpp#L33-L42)

## 详细组件分析

### ModelLoader 模型加载器
- 多格式支持：通过扩展名判断是否属于OSG原生或Assimp支持的格式；若OSG插件缺失，自动回退Assimp。
- 加载流程：
  - 校验文件存在性与类型。
  - 优先调用OSG读取；失败则尝试Assimp；最后再给OSG一次机会。
  - 检测致命问题（如损坏或不兼容）并拒绝继续渲染。
  - 成功后计算模型统计信息与包围盒。
- 数据结构：
  - ModelInfo：文件名、路径、格式、文件大小、顶点/面/网格/材质/纹理计数、包围盒、动画标志等。
  - ModelLoadResult：包含 osg::Node 引用、ModelInfo、filePath 与 error 字符串。
- 错误处理：
  - 文件不存在、加载失败、致命警告均返回非空 error 并通过信号通知。
  - 对非ASCII路径进行临时复制以规避第三方库兼容性问题。
- 统计与包围盒：
  - 遍历Geode与Geometry统计顶点、面片、网格、材质、纹理。
  - 使用ComputeBoundsVisitor计算包围盒及尺寸。

```mermaid
flowchart TD
Start(["loadResult 入口"]) --> CheckFile["检查文件是否存在"]
CheckFile --> |否| ReturnErr["设置error并返回"]
CheckFile --> |是| TryOSG["尝试OSG读取"]
TryOSG --> OSGOk{"OSG成功?"}
OSGOk --> |是| CalcInfo["计算统计与包围盒"]
OSGOk --> |否| TryAssimp["尝试Assimp读取"]
TryAssimp --> AssimpOk{"Assimp成功?"}
AssimpOk --> |是| Convert["AssimpToOSGConverter转换"]
Convert --> CalcInfo
AssimpOk --> |否| TryOSGAgain["再次尝试OSG"]
TryOSGAgain --> FinalCheck{"最终成功?"}
FinalCheck --> |否| LogFail["记录失败日志并返回error"]
FinalCheck --> |是| CalcInfo
CalcInfo --> Emit["发出完成信号并返回结果"]
```

**图表来源**
- [ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)
- [ModelLoader.cpp:238-343](file://src/loader/ModelLoader.cpp#L238-L343)

**章节来源**
- [ModelLoader.h:10-83](file://src/loader/ModelLoader.h#L10-L83)
- [ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)
- [ModelLoader.cpp:179-236](file://src/loader/ModelLoader.cpp#L179-L236)
- [ModelLoader.cpp:238-343](file://src/loader/ModelLoader.cpp#L238-L343)
- [ModelLoader.cpp:345-387](file://src/loader/ModelLoader.cpp#L345-L387)

### AsyncModelLoader 异步加载器
- 线程安全：
  - 使用QMutex保护队列与忙状态；所有请求在同一后台线程串行执行。
  - 通过Qt信号槽跨线程通信，避免阻塞UI。
- 队列与合并：
  - 重复同一路径的请求会被忽略；不同路径排队。
  - 当前活动路径与队列状态可通过 currentPath() 查询。
- 进度与取消：
  - 发出 loadStarted、loadResultReady、loadCancelled、busyChanged 信号。
  - cancel() 清空队列并标记取消；正在进行的加载完成后丢弃结果。
- 生命周期：
  - 构造时创建QThread并将ModelLoader移动到该线程。
  - 析构时优雅退出线程，等待超时后分离以避免强杀导致的崩溃。

```mermaid
classDiagram
class AsyncModelLoader {
+isBusy() bool
+currentPath() QString
+requestLoad(filePath) void
+cancel() void
-processQueue() void
-setBusy(busy) void
-m_thread QThread*
-m_loader ModelLoader*
-m_mutex QMutex
-m_queue QStringList
-m_activePath QString
-m_busy bool
-m_cancelRequested atomic<bool>
-m_shuttingDown atomic<bool>
}
class ModelLoader {
+loadResult(filePath) ModelLoadResult
+loadFile(filePath) Node*
+getSupportedFormats() QStringList
+isOSGFormat(ext) bool
+isAssimpFormat(ext) bool
}
AsyncModelLoader --> ModelLoader : "在工作线程调用"
```

**图表来源**
- [AsyncModelLoader.h:13-55](file://src/loader/AsyncModelLoader.h#L13-L55)
- [AsyncModelLoader.cpp:9-54](file://src/loader/AsyncModelLoader.cpp#L9-L54)
- [AsyncModelLoader.cpp:70-160](file://src/loader/AsyncModelLoader.cpp#L70-L160)

**章节来源**
- [AsyncModelLoader.h:13-55](file://src/loader/AsyncModelLoader.h#L13-L55)
- [AsyncModelLoader.cpp:9-54](file://src/loader/AsyncModelLoader.cpp#L9-L54)
- [AsyncModelLoader.cpp:70-160](file://src/loader/AsyncModelLoader.cpp#L70-L160)

### GdalRasterLoader 栅格加载器
- 地理数据读取：
  - 使用GDAL打开只读数据集，获取行列数、波段数、数据类型、投影WKT与地理变换。
  - 将超大栅格缩放到最长边不超过4096像素，降低内存占用。
- 坐标系与元数据：
  - 填充 GdalRasterMeta：CRS、数据类型、波段数、宽高、像素大小。
- 数据格式与像素处理：
  - 最多取前3个波段合成RGB，单/双波段转为灰度或带Alpha通道。
  - 计算统计范围并进行线性归一化到0-255。
  - 行序翻转以适配OSG底部起始的行顺序。
- 输出：
  - 返回 osg::ref_ptr<osg::Image>，RGBA无符号字节。

```mermaid
flowchart TD
Open["GDALOpen 打开栅格"] --> Valid{"有效尺寸与波段?"}
Valid --> |否| Err["返回错误信息"]
Valid --> |是| Meta["填充元数据(CRS/数据类型/波段/尺寸/像素大小)"]
Meta --> Scale{"超过最大维度?"}
Scale --> |是| Downsample["按比例缩放到<=4096"]
Scale --> |否| ReadBands["读取波段数据"]
Downsample --> ReadBands
ReadBands --> Normalize["统计范围归一化到0-255"]
Normalize --> BuildImg["构建osg::Image(RGBA,翻转Y轴)"]
BuildImg --> Return["返回Image"]
```

**图表来源**
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)

**章节来源**
- [GdalRasterLoader.h:7-29](file://src/loader/GdalRasterLoader.h#L7-L29)
- [GdalRasterLoader.cpp:11-33](file://src/loader/GdalRasterLoader.cpp#L11-L33)
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)

### GdalVectorLoader 矢量加载器
- 矢量要素解析：
  - 打开矢量数据集，遍历图层与要素，扁平化几何为 GdalFeature 列表。
  - 支持点、多点、线、多线、多边形、多面、几何集合等多种类型。
- 属性数据处理：
  - 提取字段名称与值，空值以占位符表示。
- 空间查询与聚合：
  - 收集每个要素的边界框，合并得到整体最小/最大边界。
  - 记录CRS与几何类型，统计要素数量。
- 截断保护：
  - 限制最大要素数量为固定阈值，超出时标记 truncated=true 并提前结束。

```mermaid
flowchart TD
Open["GDALOpenEx 打开矢量"] --> Layers["遍历图层"]
Layers --> CRS["提取CRS与几何类型"]
CRS --> Extent["计算图层/要素边界框"]
Extent --> Features["遍历要素并扁平化几何"]
Features --> Attrs["提取属性键值对"]
Attrs --> Aggregate["累计要素数量与整体边界"]
Aggregate --> Limit{"达到最大要素数?"}
Limit --> |是| Truncate["标记truncated并停止"]
Limit --> |否| Next["继续下一个要素"]
Truncate --> Close["关闭数据集并返回数据"]
Next --> Close
```

**图表来源**
- [GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)

**章节来源**
- [GdalVectorLoader.h:7-18](file://src/loader/GdalVectorLoader.h#L7-L18)
- [GdalVectorLoader.cpp:7-27](file://src/loader/GdalVectorLoader.cpp#L7-L27)
- [GdalVectorLoader.cpp:29-52](file://src/loader/GdalVectorLoader.cpp#L29-L52)
- [GdalVectorLoader.cpp:54-173](file://src/loader/GdalVectorLoader.cpp#L54-L173)
- [GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)

### AssimpToOSGConverter 转换器
- 格式转换：
  - 接收 aiScene 与模型路径，递归遍历场景图，构建OSG节点树。
- 几何重建：
  - 复制顶点、法线、UV（最多8套）、颜色（最多8套），生成三角索引。
  - 四边形与多边形进行三角化。
- 材质映射：
  - 应用环境光、漫反射、高光、自发光、光泽度、透明度。
  - 处理半透明混合与背面剔除；支持双面材质与线框模式。
  - 加载漫反射贴图与法线贴图，支持内嵌纹理与外部文件路径解析。

```mermaid
classDiagram
class AssimpToOSGConverter {
+convert(scene, modelPath) Node*
+getMeshCount() int
+getMaterialCount() int
+getTextureCount() int
-processNode(scene, node, modelPath) Node*
-processMesh(scene, mesh) Geode*
-processMaterial(scene, material, stateSet, modelPath) void
-applyMaterialToGeometry(geom, scene, matIdx, modelPath) void
-resolveTexturePath(texFile, modelPath) string
-m_meshCount int
-m_materialCount int
-m_textureCount int
}
```

**图表来源**
- [AssimpToOSGConverter.h:13-38](file://src/loader/AssimpToOSGConverter.h#L13-L38)
- [AssimpToOSGConverter.cpp:33-42](file://src/loader/AssimpToOSGConverter.cpp#L33-L42)
- [AssimpToOSGConverter.cpp:110-232](file://src/loader/AssimpToOSGConverter.cpp#L110-L232)
- [AssimpToOSGConverter.cpp:234-421](file://src/loader/AssimpToOSGConverter.cpp#L234-L421)
- [AssimpToOSGConverter.cpp:432-458](file://src/loader/AssimpToOSGConverter.cpp#L432-L458)

**章节来源**
- [AssimpToOSGConverter.h:13-38](file://src/loader/AssimpToOSGConverter.h#L13-L38)
- [AssimpToOSGConverter.cpp:33-42](file://src/loader/AssimpToOSGConverter.cpp#L33-L42)
- [AssimpToOSGConverter.cpp:110-232](file://src/loader/AssimpToOSGConverter.cpp#L110-L232)
- [AssimpToOSGConverter.cpp:234-421](file://src/loader/AssimpToOSGConverter.cpp#L234-L421)
- [AssimpToOSGConverter.cpp:432-458](file://src/loader/AssimpToOSGConverter.cpp#L432-L458)

## 依赖关系分析
- ModelLoader 依赖 FormatRegistry 与 Logger，用于格式判定与日志记录。
- AsyncModelLoader 依赖 QThread、QMutex 与 Qt 信号槽机制，确保线程安全与UI解耦。
- GdalRasterLoader 与 GdalVectorLoader 依赖 GDAL 接口，需先确保GDAL注册。
- AssimpToOSGConverter 依赖 Assimp 场景结构与 OSG 渲染对象。

```mermaid
graph LR
ML["ModelLoader"] --> FR["FormatRegistry"]
ML --> LOG["Logger"]
AML["AsyncModelLoader"] --> QT["QThread/QMutex/Signals"]
GRL["GdalRasterLoader"] --> GDAL["GDAL"]
GVL["GdalVectorLoader"] --> GDAL
ML --> ATOC["AssimpToOSGConverter"]
ATOC --> OSG["OSG"]
ATOC --> AI["Assimp"]
```

[此图为概念性依赖示意，不直接映射具体源码文件]

## 性能考量与优化建议
- 模型加载：
  - 优先使用OSG原生格式以获得更忠实与高效的加载；当插件缺失时自动回退Assimp。
  - 对非ASCII路径进行临时复制，避免第三方库兼容性问题带来的额外开销。
  - 统计与包围盒计算在加载成功后执行，避免不必要的遍历。
- 异步加载：
  - 同一后台线程串行执行，避免并发访问导致的不确定行为。
  - 重复请求去重与队列合并减少冗余工作。
  - 取消机制仅标记状态，无法中断第三方库的I/O，需在UI层做超时与提示。
- 栅格加载：
  - 对超大栅格进行降采样，控制内存峰值。
  - 统计范围计算失败时回退默认范围，保证可视化可用性。
- 矢量加载：
  - 限制最大要素数量，防止内存爆炸。
  - 边界框增量合并，避免全量扫描后的二次计算。
- 材质与纹理：
  - 内嵌纹理与外部纹理混合加载，路径解析失败时保留相对路径以便后续重试。
  - 半透明对象启用混合与深度写入禁用，提升视觉正确性。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 模型加载失败：
  - 检查文件是否存在与扩展名是否在支持列表中。
  - 查看日志中的失败原因（OSG/Assimp）与致命警告。
  - 确认非ASCII路径是否被复制到临时目录。
- 异步加载卡死：
  - 确认线程是否仍在运行；超时后线程可能被分离。
  - 检查是否有大量排队请求；必要时调用 cancel()。
- 栅格/矢量数据异常：
  - 检查GDAL是否已注册。
  - 查看返回的错误消息与元数据是否为空。
  - 对于矢量数据，注意 truncated 标志，可能因要素过多而截断。
- 材质与纹理缺失：
  - 确认纹理路径解析逻辑是否正确。
  - 内嵌纹理需具备有效高度与宽度。

**章节来源**
- [ModelLoader.cpp:82-86](file://src/loader/ModelLoader.cpp#L82-L86)
- [ModelLoader.cpp:141-158](file://src/loader/ModelLoader.cpp#L141-L158)
- [AsyncModelLoader.cpp:28-54](file://src/loader/AsyncModelLoader.cpp#L28-L54)
- [GdalRasterLoader.cpp:42-58](file://src/loader/GdalRasterLoader.cpp#L42-L58)
- [GdalVectorLoader.cpp:181-189](file://src/loader/GdalVectorLoader.cpp#L181-L189)

## 结论
加载器API通过分层设计实现了模型、栅格与矢量数据的统一接入与可靠加载。ModelLoader与AsyncModelLoader提供稳定的加载流程与线程安全；GdalRasterLoader与GdalVectorLoader基于GDAL实现地理数据的读取与元数据提取；AssimpToOSGConverter完成复杂格式的几何与材质转换。建议在大规模数据场景中结合降采样、要素限制与异步取消策略，以获得更好的用户体验与系统稳定性。