# 转换器API

<cite>
**本文引用的文件**
- [ModelConverter.h](file://src/converter/ModelConverter.h)
- [ModelConverter.cpp](file://src/converter/ModelConverter.cpp)
- [ImageConverter.h](file://src/converter/ImageConverter.h)
- [ImageConverter.cpp](file://src/converter/ImageConverter.cpp)
- [RasterConverter.h](file://src/converter/RasterConverter.h)
- [RasterConverter.cpp](file://src/converter/RasterConverter.cpp)
- [VectorConverter.h](file://src/converter/VectorConverter.h)
- [VectorConverter.cpp](file://src/converter/VectorConverter.cpp)
- [ConvertWorker.h](file://src/converter/ConvertWorker.h)
- [ConvertWorker.cpp](file://src/converter/ConvertWorker.cpp)
- [FormatRegistry.h](file://src/core/FormatRegistry.h)
- [PathUtils.h](file://src/core/PathUtils.h)
- [GdalInit.h](file://src/core/GdalInit.h)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与限制](#性能与限制)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)

## 简介
本文件为 PicModelViewerTool 的“转换器API”提供完整文档，覆盖以下组件：
- ModelConverter：模型格式互转、导出过滤器、内存场景导出。
- ImageConverter：图片格式转换、导入导出过滤器。
- RasterConverter：栅格数据格式转换（GDAL）。
- VectorConverter：矢量数据格式转换（GDAL/OGR）。
- ConvertWorker：批量任务调度、进度监控、取消与错误恢复。

所有转换器均为无状态静态接口，适合在工作线程中直接调用；ConvertWorker 负责在独立线程中串行执行批量任务，并通过信号向 UI 线程汇报进度和结果。

## 项目结构
转换器相关代码集中在 src/converter 目录，按数据类型拆分为四个转换器类，并由 ConvertWorker 统一编排。

```mermaid
graph TB
subgraph "转换器层"
MC["ModelConverter<br/>模型导出"]
IC["ImageConverter<br/>图片转换"]
RC["RasterConverter<br/>栅格转换"]
VC["VectorConverter<br/>矢量转换"]
end
subgraph "工作器"
CW["ConvertWorker<br/>批量调度"]
end
subgraph "核心支撑"
FR["FormatRegistry<br/>格式注册表"]
PU["PathUtils<br/>路径工具"]
GI["GdalInit<br/>GDAL初始化"]
end
CW --> MC
CW --> IC
CW --> RC
CW --> VC
MC --> FR
MC --> PU
IC --> FR
IC --> PU
RC --> GI
RC --> PU
VC --> GI
VC --> PU
```

**图表来源**
- [ModelConverter.cpp:1-20](file://src/converter/ModelConverter.cpp#L1-L20)
- [ImageConverter.cpp:1-10](file://src/converter/ImageConverter.cpp#L1-L10)
- [RasterConverter.cpp:1-10](file://src/converter/RasterConverter.cpp#L1-L10)
- [VectorConverter.cpp:1-10](file://src/converter/VectorConverter.cpp#L1-L10)
- [ConvertWorker.cpp:1-10](file://src/converter/ConvertWorker.cpp#L1-L10)

**章节来源**
- [ModelConverter.h:1-45](file://src/converter/ModelConverter.h#L1-L45)
- [ImageConverter.h:1-22](file://src/converter/ImageConverter.h#L1-L22)
- [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)
- [VectorConverter.h:1-30](file://src/converter/VectorConverter.h#L1-L30)
- [ConvertWorker.h:1-48](file://src/converter/ConvertWorker.h#L1-L48)

## 核心组件
- ModelConverter：提供 OSG 与 Assimp 两套导出能力，支持从文件或内存节点导出，自动选择合适后端并处理中文路径等边界情况。
- ImageConverter：基于 Qt 的 QImageReader/QImageWriter，提供运行时支持的导出格式与导入过滤器。
- RasterConverter：基于 GDAL，将栅格数据复制到目标驱动，返回空字符串表示成功。
- VectorConverter：基于 GDAL/OGR，复制源数据集的所有图层到目标驱动，保留属性字段。
- ConvertWorker：接收 ConvertTask，串行执行每个文件的转换，发出 progress、fileFinished、finished 信号，支持线程安全取消。

**章节来源**
- [ModelConverter.cpp:117-284](file://src/converter/ModelConverter.cpp#L117-L284)
- [ImageConverter.cpp:68-89](file://src/converter/ImageConverter.cpp#L68-L89)
- [RasterConverter.cpp:65-99](file://src/converter/RasterConverter.cpp#L65-L99)
- [VectorConverter.cpp:86-125](file://src/converter/VectorConverter.cpp#L86-L125)
- [ConvertWorker.cpp:23-104](file://src/converter/ConvertWorker.cpp#L23-L104)

## 架构总览
整体流程由 ConvertWorker 驱动，根据文件类别分派到对应转换器。各转换器通过 FormatRegistry、PathUtils、GdalInit 等核心模块完成具体转换。

```mermaid
sequenceDiagram
participant UI as "UI线程"
participant Worker as "ConvertWorker"
participant Cat as "文件分类"
participant MC as "ModelConverter"
participant IC as "ImageConverter"
participant RC as "RasterConverter"
participant VC as "VectorConverter"
participant Core as "FormatRegistry/PathUtils/GdalInit"
UI->>Worker : run(ConvertTask)
loop 遍历 files
Worker->>Worker : emit progress(i,total,fileName)
Worker->>Cat : 判断 category
alt Model
Worker->>MC : convertFile(input,outputFormat,outputPath)
MC->>Core : 查询OSG/Assimp导出能力
MC-->>Worker : 空串=成功，否则错误信息
else Image
Worker->>IC : convertFile(...)
IC->>Core : 查询Qt Writer支持
IC-->>Worker : 空串=成功，否则错误信息
else Raster
Worker->>RC : convertFile(...)
RC->>Core : ensureGdalRegistered()
RC-->>Worker : 空串=成功，否则错误信息
else Vector
Worker->>VC : convertFile(...)
VC->>Core : ensureGdalRegistered()
VC-->>Worker : 空串=成功，否则错误信息
end
Worker->>UI : fileFinished(fileName,error)
end
Worker->>UI : finished(okCount,failCount,failures)
```

**图表来源**
- [ConvertWorker.cpp:44-104](file://src/converter/ConvertWorker.cpp#L44-L104)
- [ModelConverter.cpp:144-176](file://src/converter/ModelConverter.cpp#L144-L176)
- [ImageConverter.cpp:68-89](file://src/converter/ImageConverter.cpp#L68-L89)
- [RasterConverter.cpp:65-99](file://src/converter/RasterConverter.cpp#L65-L99)
- [VectorConverter.cpp:86-125](file://src/converter/VectorConverter.cpp#L86-L125)

## 详细组件分析

### ModelConverter：模型转换器
- 功能要点
  - 获取可导出格式：OSG 侧按已安装插件筛选，Assimp 侧按运行时格式表枚举。
  - 场景导出过滤器：分组显示“OSG Native / CAD”、“Assimp Export”以及“All Files”。
  - 内存节点导出：优先走 OSG 写盘；若目标为 Assimp 支持格式，则先落临时 .obj 中继再导出。
  - 文件级转换：加载输入模型后按扩展名分派到 OSG 或 Assimp 导出。
  - 中文路径兼容：当路径含非 ASCII 时，使用临时目录中转后再拷贝到最终路径。
- 关键方法
  - getOSGExportFormats/getAssimpExportFormats/getAllExportFormats：列出可用导出格式。
  - sceneExportFilter/getExportFormatsFilter：生成对话框过滤字符串。
  - isOSGExportFormat/isAssimpExportFormat：判断扩展名归属。
  - exportNode(convertFile)：内存节点/文件转换入口。
- 错误处理
  - 返回空字符串表示成功；失败返回人类可读的错误原因。
  - 常见错误：输入不存在、无法加载模型、不支持的导出格式、写盘失败。
- 最佳实践
  - 优先使用 OSG 原生导出以获得更高保真度。
  - 对纹理丰富的模型，注意 Assimp 中继仅携带几何与材质名，不随带纹理文件。

```mermaid
flowchart TD
Start(["convertFile 入口"]) --> CheckInput{"输入存在?"}
CheckInput --> |否| ErrInput["返回: 输入不存在"]
CheckInput --> |是| ChooseFmt{"输出扩展名归属"}
ChooseFmt --> |OSG| LoadOSG["加载模型 -> OSG写盘"]
ChooseFmt --> |Assimp| UseAssimp["Assimp读入 -> 导出"]
LoadOSG --> WriteOSG{"写盘成功?"}
WriteOSG --> |否| ErrWrite["返回: 写盘失败"]
WriteOSG --> |是| Ok["返回空串(成功)"]
UseAssimp --> ReadAI{"读取成功?"}
ReadAI --> |否| ErrRead["返回: 读取失败"]
ReadAI --> ExportAI{"导出成功?"}
ExportAI --> |否| ErrExport["返回: 导出失败"]
ExportAI --> |是| Ok
```

**图表来源**
- [ModelConverter.cpp:144-176](file://src/converter/ModelConverter.cpp#L144-L176)
- [ModelConverter.cpp:178-206](file://src/converter/ModelConverter.cpp#L178-L206)
- [ModelConverter.cpp:226-284](file://src/converter/ModelConverter.cpp#L226-L284)

**章节来源**
- [ModelConverter.h:10-44](file://src/converter/ModelConverter.h#L10-L44)
- [ModelConverter.cpp:39-115](file://src/converter/ModelConverter.cpp#L39-L115)
- [ModelConverter.cpp:117-284](file://src/converter/ModelConverter.cpp#L117-L284)

### ImageConverter：图片转换器
- 功能要点
  - 导出格式：基于 QImageWriter 运行时支持，并与 FormatRegistry 的候选列表取交集。
  - 导入过滤器：基于 QImageReader 支持的格式生成常用分组。
  - 转换流程：读取图像 -> 确保输出目录 -> 写入目标格式。
  - 名称规范化：jpg/tif 映射为 jpeg/tiff 以匹配 Qt 规范名。
- 关键方法
  - getExportFormats：返回界面可选的导出格式。
  - getImportFormatsFilter：返回导入对话框过滤器。
  - convertFile：执行单图转换。
- 错误处理
  - 读取失败、写盘失败均返回错误信息；目录创建失败也会报错。
- 最佳实践
  - 使用 getExportFormats 保证导出格式在当前环境可用。
  - 如需尺寸调整或压缩选项，可在上层封装 QImage 缩放与质量参数后调用 writer.write。

```mermaid
flowchart TD
Start(["convertFile 入口"]) --> Read["QImageReader 读取"]
Read --> ReadOK{"读取成功?"}
ReadOK --> |否| ErrRead["返回: 读取失败"]
ReadOK --> |是| EnsureDir["确保输出目录"]
EnsureDir --> DirOK{"目录可用?"}
DirOK --> |否| ErrDir["返回: 目录不可用"]
DirOK --> |是| Write["QImageWriter 写入"]
Write --> WriteOK{"写入成功?"}
WriteOK --> |否| ErrWrite["返回: 写盘失败"]
WriteOK --> |是| Ok["返回空串(成功)"]
```

**图表来源**
- [ImageConverter.cpp:68-89](file://src/converter/ImageConverter.cpp#L68-L89)

**章节来源**
- [ImageConverter.h:8-21](file://src/converter/ImageConverter.h#L8-L21)
- [ImageConverter.cpp:33-66](file://src/converter/ImageConverter.cpp#L33-L66)
- [ImageConverter.cpp:68-89](file://src/converter/ImageConverter.cpp#L68-L89)

### RasterConverter：栅格转换器
- 功能要点
  - 导出格式：GeoTIFF、PNG、JPEG、JPEG 2000、Erdas IMG、BMP、GIF、ENVI 等。
  - 驱动查找：根据输出扩展名映射到 GDAL 驱动短名。
  - 转换流程：打开栅格 -> 创建目标驱动 -> CreateCopy 复制 -> 关闭资源。
- 关键方法
  - getExportFormats：返回支持的栅格格式及驱动。
  - getImportFormatsFilter：生成导入过滤器。
  - driverFromExt：扩展名到驱动的映射。
  - convertFile：执行栅格转换。
- 错误处理
  - 不支持的输出格式、驱动不可用、打开失败、写盘失败均返回错误信息。
- 注意事项
  - 当前实现为直拷式转换，未显式设置投影变换或重采样策略；如需高级控制，应在上层封装 GDAL 配置项。

```mermaid
flowchart TD
Start(["convertFile 入口"]) --> Init["ensureGdalRegistered()"]
Init --> Driver{"找到驱动?"}
Driver --> |否| ErrDriver["返回: 驱动不可用"]
Driver --> |是| OpenSrc["打开栅格"]
OpenSrc --> OpenOK{"打开成功?"}
OpenOK --> |否| ErrOpen["返回: 打开失败"]
OpenOK --> |是| EnsureDir["确保输出目录"]
EnsureDir --> Create["driver->CreateCopy(...)"]
Create --> CreateOK{"创建成功?"}
CreateOK --> |否| ErrCreate["返回: 写盘失败"]
CreateOK --> |是| Close["关闭数据集"]
Close --> Ok["返回空串(成功)"]
```

**图表来源**
- [RasterConverter.cpp:65-99](file://src/converter/RasterConverter.cpp#L65-L99)

**章节来源**
- [RasterConverter.h:9-29](file://src/converter/RasterConverter.h#L9-L29)
- [RasterConverter.cpp:19-63](file://src/converter/RasterConverter.cpp#L19-L63)
- [RasterConverter.cpp:65-99](file://src/converter/RasterConverter.cpp#L65-L99)

### VectorConverter：矢量转换器
- 功能要点
  - 导出格式：ESRI Shapefile、GeoJSON、KML、GeoPackage、GML、CSV、MapInfo TAB、DXF 等。
  - 图层复制：将源数据集的所有图层复制到目标数据集，保留属性字段。
  - 转换流程：打开矢量 -> 创建目标驱动 -> 删除已有输出 -> 创建新数据集 -> 复制图层 -> 关闭资源。
- 关键方法
  - getExportFormats：返回支持的矢量格式及驱动。
  - getImportFormatsFilter：生成导入过滤器。
  - driverFromExt：扩展名到驱动的映射。
  - convertFile：执行矢量转换。
- 错误处理
  - 不支持的输出格式、驱动不可用、打开失败、写盘失败均返回错误信息。
- 拓扑与属性
  - 当前实现通过 CopyLayer 复制图层，尽量保留属性；拓扑一致性取决于源数据与目标驱动的能力。

```mermaid
flowchart TD
Start(["convertFile 入口"]) --> Init["ensureGdalRegistered()"]
Init --> Driver{"找到驱动?"}
Driver --> |否| ErrDriver["返回: 驱动不可用"]
Driver --> |是| OpenSrc["打开矢量"]
OpenSrc --> OpenOK{"打开成功?"}
OpenOK --> |否| ErrOpen["返回: 打开失败"]
OpenOK --> |是| EnsureDir["确保输出目录"]
EnsureDir --> DeleteOld{"输出存在则删除"}
DeleteOld --> CreateDst["driver->Create(...)"]
CreateDst --> CreateOK{"创建成功?"}
CreateOK --> |否| ErrCreate["返回: 写盘失败"]
CreateOK --> |是| CopyLayers["copyAllLayers(src,dst)"]
CopyLayers --> CopyOK{"复制成功?"}
CopyOK --> |否| ErrCopy["返回: 写盘失败"]
CopyOK --> |是| Close["关闭数据集"]
Close --> Ok["返回空串(成功)"]
```

**图表来源**
- [VectorConverter.cpp:86-125](file://src/converter/VectorConverter.cpp#L86-L125)

**章节来源**
- [VectorConverter.h:9-29](file://src/converter/VectorConverter.h#L9-L29)
- [VectorConverter.cpp:40-84](file://src/converter/VectorConverter.cpp#L40-L84)
- [VectorConverter.cpp:86-125](file://src/converter/VectorConverter.cpp#L86-L125)

### ConvertWorker：转换工作器
- 功能要点
  - 任务描述：ConvertTask 包含文件列表、目标扩展名、输出目录、文件类别、是否覆盖已有输出。
  - 串行执行：逐个文件计算输出路径，跳过或失败处理，统计成功/失败数量。
  - 进度与结果：发出 progress、fileFinished、finished 信号，供 UI 更新。
  - 取消机制：m_cancelled 原子标记，线程安全；在每轮循环前检查。
- 关键方法
  - cancel：置位取消标记。
  - run：主循环，分发到对应转换器。
  - convertOne：按 FileCategory 分派到 Model/Image/Raster/Vector 转换器。
- 错误恢复
  - 单个文件失败不影响后续文件；累计 failures 列表并在 finished 中上报。
  - 若 overwriteExisting=false 且输出已存在，视为失败并记录原因。

```mermaid
classDiagram
class ConvertWorker {
+cancel() void
+run(task) void
-convertOne(task,input,output) QString
-m_cancelled atomic<bool>
}
class ConvertTask {
+files QStringList
+outputFormat QString
+outputDir QString
+category FileCategory
+overwriteExisting bool
}
class ModelConverter
class ImageConverter
class RasterConverter
class VectorConverter
ConvertWorker --> ConvertTask : "消费"
ConvertWorker --> ModelConverter : "分派"
ConvertWorker --> ImageConverter : "分派"
ConvertWorker --> RasterConverter : "分派"
ConvertWorker --> VectorConverter : "分派"
```

**图表来源**
- [ConvertWorker.h:11-47](file://src/converter/ConvertWorker.h#L11-L47)
- [ConvertWorker.cpp:23-104](file://src/converter/ConvertWorker.cpp#L23-L104)

**章节来源**
- [ConvertWorker.h:11-47](file://src/converter/ConvertWorker.h#L11-L47)
- [ConvertWorker.cpp:13-104](file://src/converter/ConvertWorker.cpp#L13-L104)

## 依赖关系分析
- 转换器对外部库的依赖
  - ModelConverter：依赖 osgDB/WriteFile 与 Assimp 读写导出。
  - ImageConverter：依赖 Qt 的 QImageReader/QImageWriter。
  - RasterConverter/VectorConverter：依赖 GDAL/OGR。
- 内部依赖
  - FormatRegistry：提供编译期候选格式，结合运行时能力筛选。
  - PathUtils：路径工具，确保父目录存在、UTF-8/本地编码转换、输出路径计算。
  - GdalInit：GDAL 注册与初始化。

```mermaid
graph LR
MC["ModelConverter"] --> OSG["osgDB"]
MC --> AI["Assimp"]
IC["ImageConverter"] --> QT["Qt QImage"]
RC["RasterConverter"] --> GDAL["GDAL"]
VC["VectorConverter"] --> OGR["OGR"]
MC --> FR["FormatRegistry"]
IC --> FR
RC --> GI["GdalInit"]
VC --> GI
MC --> PU["PathUtils"]
IC --> PU
RC --> PU
VC --> PU
```

**图表来源**
- [ModelConverter.cpp:1-19](file://src/converter/ModelConverter.cpp#L1-L19)
- [ImageConverter.cpp:1-10](file://src/converter/ImageConverter.cpp#L1-L10)
- [RasterConverter.cpp:1-10](file://src/converter/RasterConverter.cpp#L1-L10)
- [VectorConverter.cpp:1-10](file://src/converter/VectorConverter.cpp#L1-L10)

**章节来源**
- [FormatRegistry.h](file://src/core/FormatRegistry.h)
- [PathUtils.h](file://src/core/PathUtils.h)
- [GdalInit.h](file://src/core/GdalInit.h)

## 性能与限制
- 模型导出
  - OSG 原生导出通常更快且保真度高；Assimp 需中间步骤，可能丢失纹理文件。
  - 中文路径会触发临时目录中转，带来额外 I/O。
- 图片转换
  - 基于 Qt 的读写，性能良好；如需缩放/压缩，应在上层进行以避免重复解码/编码。
- 栅格/矢量转换
  - 当前实现为直拷式（栅格）或图层复制（矢量），未显式设置投影变换或重采样策略；大数据集建议在上层配置 GDAL 选项以提升性能与精度。
- 批量处理
  - ConvertWorker 串行执行，避免并发竞争；可通过 UI 层拆分多个任务或使用多线程队列扩展。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 常见问题
  - 输入文件不存在：检查路径与权限。
  - 不支持的输出格式：使用对应转换器的 getExportFormats 确认运行时可用性。
  - GDAL 驱动不可用：确保 GDAL 已正确注册与安装。
  - 写盘失败：检查输出目录是否存在、是否有写入权限、磁盘空间是否充足。
  - 中文路径问题：转换器已做临时目录中转；如仍失败，检查系统编码与权限。
- 调试建议
  - 关注 fileFinished 的信号 error 字段，定位失败文件与原因。
  - 查看 Logger 输出的开始/结束日志，确认任务范围与统计结果。
  - 对于模型导出，优先尝试 OSG 原生格式，排除 Assimp 中继带来的差异。

**章节来源**
- [ConvertWorker.cpp:59-103](file://src/converter/ConvertWorker.cpp#L59-L103)
- [ModelConverter.cpp:144-176](file://src/converter/ModelConverter.cpp#L144-L176)
- [ImageConverter.cpp:68-89](file://src/converter/ImageConverter.cpp#L68-L89)
- [RasterConverter.cpp:65-99](file://src/converter/RasterConverter.cpp#L65-L99)
- [VectorConverter.cpp:86-125](file://src/converter/VectorConverter.cpp#L86-L125)

## 结论
PicModelViewerTool 的转换器API以清晰的职责划分与统一的错误约定（空串表示成功）提供了稳定可靠的批量转换能力。ModelConverter 兼顾 OSG 与 Assimp 双后端；ImageConverter 基于 Qt 提供高效图片转换；RasterConverter 与 VectorConverter 基于 GDAL/OGR 完成地理数据转换；ConvertWorker 提供线程安全的任务调度与进度反馈。建议在需要高级控制（如投影变换、重采样、压缩）时在上层封装相应参数，并结合 FormatRegistry 与运行时能力筛选，以获得最佳兼容性与性能。