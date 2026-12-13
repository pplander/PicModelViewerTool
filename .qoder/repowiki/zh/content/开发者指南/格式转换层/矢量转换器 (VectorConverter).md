# 矢量转换器 (VectorConverter)

<cite>
**本文引用的文件**   
- [src/converter/VectorConverter.h](file://src/converter/VectorConverter.h)
- [src/converter/VectorConverter.cpp](file://src/converter/VectorConverter.cpp)
- [src/loader/GdalVectorLoader.h](file://src/loader/GdalVectorLoader.h)
- [src/loader/GdalVectorLoader.cpp](file://src/loader/GdalVectorLoader.cpp)
- [src/core/GdalVectorData.h](file://src/core/GdalVectorData.h)
- [src/core/GdalInit.h](file://src/core/GdalInit.h)
- [src/core/GdalInit.cpp](file://src/core/GdalInit.cpp)
- [src/converter/ConvertWorker.cpp](file://src/converter/ConvertWorker.cpp)
- [src/ui/BatchConvertDialog.cpp](file://src/ui/BatchConvertDialog.cpp)
- [tests/tst_pipeline.cpp](file://tests/tst_pipeline.cpp)
</cite>

## 目录

1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与扩展性](#性能与扩展性)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：使用示例与最佳实践](#附录使用示例与最佳实践)

## 简介

本技术文档围绕 `VectorConverter` 矢量转换器展开，系统说明其在 Qt + GDAL/OGR 环境下的实现机制、数据流、错误处理与集成方式。该模块负责将多种矢量格式进行转换，包括 Shapefile、GeoJSON、KML、GPKG、GML、CSV、MapInfo TAB、DXF 等，并通过统一的接口暴露导出格式列表、导入过滤器以及文件级转换能力。

同时，文档结合 `GdalVectorLoader` 与 `GdalVectorData`，解释矢量数据的读取、几何扁平化、属性提取、边界框计算与显示截断策略，为上层 UI 和批处理流程提供稳定、可预测的数据基础。

## 项目结构

与矢量转换相关的关键代码分布在以下位置：

- 转换器接口与实现：`src/converter/VectorConverter.{h,cpp}`
- 矢量数据加载器：`src/loader/GdalVectorLoader.{h,cpp}`
- 矢量数据结构定义：`src/core/GdalVectorData.h`
- GDAL 初始化与生命周期管理：`src/core/GdalInit.{h,cpp}`
- 工作线程调用入口：`src/converter/ConvertWorker.cpp`
- 批量转换对话框：`src/ui/BatchConvertDialog.cpp`
- 端到端测试用例：`tests/tst_pipeline.cpp`

```mermaid
graph TB
UI["界面层<br/>BatchConvertDialog"] --> Worker["转换工作线程<br/>ConvertWorker"]
Worker --> Converter["矢量转换器<br/>VectorConverter"]
Converter --> GDAL["GDAL/OGR 驱动"]
Loader["矢量加载器<br/>GdalVectorLoader"] --> Data["矢量数据模型<br/>GdalVectorData"]
Loader --> GDAL
Init["GDAL 初始化<br/>GdalInit"] --> Converter
Init --> Loader
```

**图表来源**   
- [src/converter/VectorConverter.cpp:86-125](file://src/converter/VectorConverter.cpp#L86-L125)
- [src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
- [src/core/GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)
- [src/converter/ConvertWorker.cpp:38](file://src/converter/ConvertWorker.cpp#L38)
- [src/ui/BatchConvertDialog.cpp:238](file://src/ui/BatchConvertDialog.cpp#L238)

**章节来源**   
- [src/converter/VectorConverter.h:1-29](file://src/converter/VectorConverter.h#L1-L29)
- [src/converter/VectorConverter.cpp:1-126](file://src/converter/VectorConverter.cpp#L1-L126)
- [src/loader/GdalVectorLoader.h:1-18](file://src/loader/GdalVectorLoader.h#L1-L18)
- [src/loader/GdalVectorLoader.cpp:1-287](file://src/loader/GdalVectorLoader.cpp#L1-L287)
- [src/core/GdalVectorData.h:1-35](file://src/core/GdalVectorData.h#L1-L35)
- [src/core/GdalInit.h:1-12](file://src/core/GdalInit.h#L1-L12)
- [src/core/GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)

## 核心组件

### VectorConverter

`VectorConverter` 是无状态静态类，用于矢量数据格式转换。它对外暴露三个关键能力：

- 获取导出格式列表
- 获取导入格式过滤器
- 执行文件级格式转换

其内部通过 GDAL/OGR 驱动完成实际读写，并返回空字符串表示成功，否则返回失败原因。

**章节来源**   
- [src/converter/VectorConverter.h:1-29](file://src/converter/VectorConverter.h#L1-L29)
- [src/converter/VectorConverter.cpp:40-84](file://src/converter/VectorConverter.cpp#L40-L84)

### GdalVectorLoader

`GdalVectorLoader` 负责打开矢量数据集、遍历图层与要素、提取属性、扁平化几何对象，并构建 `GdalVectorData`。它还提供了扩展名判断与支持的格式过滤器。

**章节来源**   
- [src/loader/GdalVectorLoader.h:1-18](file://src/loader/GdalVectorLoader.h#L1-L18)
- [src/loader/GdalVectorLoader.cpp:1-287](file://src/loader/GdalVectorLoader.cpp#L1-L287)

### GdalVectorData 与 GdalFeature

`GdalVectorData` 描述一个矢量数据集的元信息、坐标系、几何类型、要素数量、边界框与特征集合；`GdalFeature` 描述单个要素的几何环、点、线、属性与标识符。

**章节来源**   
- [src/core/GdalVectorData.h:1-35](file://src/core/GdalVectorData.h#L1-L35)

### GdalInit

`GdalInit` 封装 GDAL 进程级注册与销毁逻辑，避免在 DLL 卸载阶段出现崩溃问题，并确保所有 GDAL 资源正确释放。

**章节来源**   
- [src/core/GdalInit.h:1-12](file://src/core/GdalInit.h#L1-L12)
- [src/core/GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)

## 架构总览

下图展示从界面到 GDAL 的完整调用链，包括转换与加载两条路径。

```mermaid
sequenceDiagram
participant UI as "界面层"
participant Worker as "转换工作线程"
participant Converter as "VectorConverter"
participant Loader as "GdalVectorLoader"
participant GDAL as "GDAL/OGR"
participant Init as "GdalInit"
UI->>Worker : "提交转换任务"
Worker->>Converter : "convertFile(输入, 输出格式, 输出路径)"
Converter->>Init : "ensureGdalRegistered()"
Init-->>Converter : "GDAL 已注册"
Converter->>GDAL : "打开源数据集"
GDAL-->>Converter : "源数据集句柄"
Converter->>GDAL : "创建目标驱动并写入图层"
GDAL-->>Converter : "写入结果"
Converter-->>Worker : "成功或错误消息"
UI->>Loader : "load(文件路径)"
Loader->>Init : "ensureGdalRegistered()"
Loader->>GDAL : "打开矢量文件"
GDAL-->>Loader : "数据集与图层"
Loader->>GDAL : "遍历要素与几何"
GDAL-->>Loader : "几何与属性"
Loader-->>UI : "GdalVectorData"
```

**图表来源**   
- [src/converter/VectorConverter.cpp:86-125](file://src/converter/VectorConverter.cpp#L86-L125)
- [src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
- [src/core/GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)
- [src/converter/ConvertWorker.cpp:38](file://src/converter/ConvertWorker.cpp#L38)

## 详细组件分析

### VectorConverter 转换流程

`VectorConverter::convertFile` 是核心转换入口。其流程如下：

1. 确保 GDAL 已注册。
2. 根据输出扩展名解析 GDAL 驱动名称。
3. 若驱动不可用，返回错误。
4. 以只读方式打开源矢量数据集。
5. 确保输出目录存在。
6. 若输出文件已存在则删除。
7. 通过目标驱动创建新数据集。
8. 复制源数据集的所有图层到目标数据集。
9. 关闭源与目标数据集。
10. 若复制失败，返回错误；否则返回空字符串表示成功。

```mermaid
flowchart TD
Start(["开始"]) --> Ensure["确保 GDAL 已注册"]
Ensure --> Resolve["解析输出驱动"]
Resolve --> DriverOk{"驱动可用?"}
DriverOk --> |否| ErrorDriver["返回驱动不可用错误"]
DriverOk --> |是| OpenSrc["打开源矢量数据集"]
OpenSrc --> SrcOk{"打开成功?"}
SrcOk --> |否| ErrorOpen["返回打开失败错误"]
SrcOk --> |是| PrepareOut["准备输出目录与路径"]
PrepareOut --> CreateDst["创建目标数据集"]
CreateDst --> CopyLayers["复制所有图层"]
CopyLayers --> CloseRes["关闭源与目标数据集"]
CloseRes --> Ok{"复制成功?"}
Ok --> |否| ErrorWrite["返回写入失败错误"]
Ok --> |是| Success["返回空字符串表示成功"]
ErrorDriver --> End(["结束"])
ErrorOpen --> End
ErrorWrite --> End
Success --> End
```

**图表来源**   
- [src/converter/VectorConverter.cpp:86-125](file://src/converter/VectorConverter.cpp#L86-L125)

**章节来源**   
- [src/converter/VectorConverter.cpp:86-125](file://src/converter/VectorConverter.cpp#L86-L125)

### GdalVectorLoader 加载与扁平化

`GdalVectorLoader::load` 负责：

- 打开矢量数据集
- 收集图层数量、格式名称、CRS WKT、几何类型
- 累计要素数量
- 计算整体边界框
- 遍历每个图层的要素
- 提取属性字段
- 扁平化几何对象为 `GdalFeature`
- 限制最大显示要素数并标记截断
- 最终返回 `GdalVectorData`

```mermaid
flowchart TD
Start(["开始"]) --> Register["确保 GDAL 已注册"]
Register --> OpenDS["打开矢量数据集"]
OpenDS --> DSOk{"打开成功?"}
DSOk --> |否| ReturnError["返回错误并退出"]
DSOk --> |是| Meta["收集元信息<br/>格式/图层/CRS/几何类型"]
Meta --> LoopLayers["遍历图层"]
LoopLayers --> LoopFeatures["遍历要素"]
LoopFeatures --> ExtractAttrs["提取属性"]
ExtractAttrs --> Flatten["扁平化几何"]
Flatten --> BBox["更新边界框"]
BBox --> Limit{"达到最大要素数?"}
Limit --> |是| Truncate["标记截断并提前退出"]
Limit --> |否| NextFeat["继续下一个要素"]
NextFeat --> LoopFeatures
Truncate --> Done(["返回 GdalVectorData"])
LoopFeatures --> Done
```

**图表来源**   
- [src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)

**章节来源**   
- [src/loader/GdalVectorLoader.cpp:29-52](file://src/loader/GdalVectorLoader.cpp#L29-L52)
- [src/loader/GdalVectorLoader.cpp:54-173](file://src/loader/GdalVectorLoader.cpp#L54-L173)
- [src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)

### 几何扁平化与属性提取

几何扁平化函数根据 OGR 几何类型递归展开多部件几何，并将点、线、面转换为 `GdalFeature`。属性提取函数遍历字段定义，将字段名与值转为键值对，空值统一表示为 `<null>`。

```mermaid
classDiagram
class GdalFeature {
+rings : QVector<QPolygonF>
+isPoint : bool
+point : QPointF
+isLine : bool
+fid : qlonglong
+layerName : QString
+geometryType : QString
+attributes : QVector<QPair<QString,QString>>
}
class GdalVectorData {
+filePath : QString
+format : QString
+crs : QString
+geomType : QString
+featureCount : int
+displayedCount : int
+truncated : bool
+layerCount : int
+minX : double
+minY : double
+maxX : double
+maxY : double
+features : QVector<GdalFeature>
+isValid() bool
}
GdalVectorData --> GdalFeature : "包含多个"
```

**图表来源**   
- [src/core/GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

**章节来源**   
- [src/loader/GdalVectorLoader.cpp:29-52](file://src/loader/GdalVectorLoader.cpp#L29-L52)
- [src/loader/GdalVectorLoader.cpp:54-173](file://src/loader/GdalVectorLoader.cpp#L54-L173)
- [src/core/GdalVectorData.h:1-35](file://src/core/GdalVectorData.h#L1-L35)

### GDAL 初始化与生命周期

`GdalInit` 提供两个方法：

- `ensureGdalRegistered()`：首次调用时注册所有 GDAL 驱动
- `shutdownGdal()`：按 GDAL 顺序销毁驱动管理器与 VSI 文件管理器，避免 DLL 卸载阶段的崩溃

**章节来源**   
- [src/core/GdalInit.h:1-12](file://src/core/GdalInit.h#L1-L12)
- [src/core/GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)

## 依赖关系分析

`VectorConverter` 依赖 GDAL/OGR 驱动与路径工具；`GdalVectorLoader` 依赖 GDAL/OGR 与 `GdalVectorData`；两者都通过 `GdalInit` 保证 GDAL 生命周期安全。

```mermaid
graph LR
VC["VectorConverter"] --> GDAL["GDAL/OGR"]
VC --> PATH["PathUtils"]
VC --> INIT["GdalInit"]
LV["GdalVectorLoader"] --> GDAL
LV --> DATA["GdalVectorData"]
LV --> INIT
WORKER["ConvertWorker"] --> VC
UI["BatchConvertDialog"] --> VC
```

**图表来源**   
- [src/converter/VectorConverter.cpp:1-126](file://src/converter/VectorConverter.cpp#L1-L126)
- [src/loader/GdalVectorLoader.cpp:1-287](file://src/loader/GdalVectorLoader.cpp#L1-L287)
- [src/core/GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)
- [src/converter/ConvertWorker.cpp:38](file://src/converter/ConvertWorker.cpp#L38)
- [src/ui/BatchConvertDialog.cpp:238](file://src/ui/BatchConvertDialog.cpp#L238)

**章节来源**   
- [src/converter/VectorConverter.cpp:1-126](file://src/converter/VectorConverter.cpp#L1-L126)
- [src/loader/GdalVectorLoader.cpp:1-287](file://src/loader/GdalVectorLoader.cpp#L1-L287)
- [src/core/GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)

## 性能与扩展性

- 加载器采用最大要素数限制，避免内存爆炸，并在达到上限时设置截断标志，便于 UI 提示用户数据被裁剪。
- 几何扁平化过程中对多部件几何进行递归展开，但遇到超出限制时立即中断，减少不必要的计算。
- 转换过程直接调用 GDAL 的 `CopyLayer`，避免中间数据结构带来的额外开销。
- 如需支持更多格式，可在 `getExportFormats` 中追加驱动映射，或在 `vectorExtensions` 中补充扩展名。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南

常见问题与定位建议：

- **驱动不可用**：检查输出扩展名是否匹配已知驱动，确认 GDAL 驱动管理器已注册。
- **无法打开矢量文件**：确认路径有效、文件格式受支持、权限正常。
- **写入失败**：检查输出目录是否存在、是否有写权限、目标驱动是否支持创建。
- **GDAL 崩溃**：确保在应用退出前调用 `shutdownGdal()`，且所有 `GDALDataset` 均已关闭。
- **数据截断**：当 `GdalVectorData::truncated` 为真时，说明显示数据超过最大要素数，应提示用户或分页加载。

**章节来源**   
- [src/converter/VectorConverter.cpp:92-125](file://src/converter/VectorConverter.cpp#L92-L125)
- [src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
- [src/core/GdalInit.cpp:15-19](file://src/core/GdalInit.cpp#L15-L19)

## 结论

`VectorConverter` 与 `GdalVectorLoader` 共同构成了本项目矢量数据处理的核心。前者专注格式转换，后者专注数据加载与几何扁平化。二者均基于 GDAL/OGR，并通过 `GdalInit` 管理生命周期。当前实现覆盖了主流矢量格式的导入与导出，具备稳定的错误处理与性能保护机制。未来可在坐标系转换、拓扑检查、事务处理等方面进一步扩展。

[本节为总结性内容，不直接分析具体文件]

## 附录：使用示例与最佳实践

### 典型转换流程

- 从界面选择输入文件与输出格式
- 调用 `VectorConverter::getExportFormats` 获取可用格式
- 调用 `VectorConverter::convertFile` 执行转换
- 根据返回值判断成功或失败，并向用户反馈

**章节来源**   
- [src/ui/BatchConvertDialog.cpp:238](file://src/ui/BatchConvertDialog.cpp#L238)
- [src/ui/BatchConvertDialog.cpp:293](file://src/ui/BatchConvertDialog.cpp#L293)
- [src/converter/VectorConverter.cpp:40-84](file://src/converter/VectorConverter.cpp#L40-L84)
- [src/converter/VectorConverter.cpp:86-125](file://src/converter/VectorConverter.cpp#L86-L125)

### 数据质量检查建议

- 使用 `GdalVectorLoader::supportedFormatsFilter` 与 `isVectorFile` 做前置校验
- 检查 `GdalVectorData::isValid` 与 `truncated` 标志
- 查看 `featureCount` 与 `displayedCount` 差异，评估数据规模
- 利用 `minX/minY/maxX/maxY` 快速判断范围异常

**章节来源**   
- [src/loader/GdalVectorLoader.cpp:16-27](file://src/loader/GdalVectorLoader.cpp#L16-L27)
- [src/core/GdalVectorData.h:20-35](file://src/core/GdalVectorData.h#L20-L35)
- [src/loader/GdalVectorLoader.cpp:191-282](file://src/loader/GdalVectorLoader.cpp#L191-L282)

### 端到端测试参考

测试用例展示了真实文件到加载器/转换器的端到端验证思路，可作为集成测试模板。

**章节来源**   
- [tests/tst_pipeline.cpp:1-11](file://tests/tst_pipeline.cpp#L1-L11)