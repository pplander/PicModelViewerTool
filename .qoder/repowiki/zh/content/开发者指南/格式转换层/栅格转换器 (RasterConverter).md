# 栅格转换器 (RasterConverter)

<cite>
**本文引用的文件**   
- [RasterConverter.h](file://src/converter/RasterConverter.h)
- [RasterConverter.cpp](file://src/converter/RasterConverter.cpp)
- [GdalInit.h](file://src/core/GdalInit.h)
- [GdalInit.cpp](file://src/core/GdalInit.cpp)
- [PathUtils.h](file://src/core/PathUtils.h)
- [GdalRasterLoader.h](file://src/loader/GdalRasterLoader.h)
- [GdalRasterLoader.cpp](file://src/loader/GdalRasterLoader.cpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与内存特性](#性能与内存特性)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：使用示例与最佳实践](#附录使用示例与最佳实践)

## 简介
本文件为 RasterConverter 栅格转换器的技术文档，聚焦地理空间栅格数据的格式转换机制与 GDAL 集成。当前实现提供无状态的静态接口，用于在后台线程中安全调用，支持将输入栅格转换为 GeoTIFF、PNG、JPEG、JPEG2000、Erdas IMG、BMP、GIF、ENVI 等常见格式，并通过 GDAL 驱动完成数据源读取与写入。同时，本文档梳理了加载器 GdalRasterLoader 的预处理流程（统计信息提取、波段映射、分辨率缩放），以及 GDAL 初始化与清理的生命周期管理。

需要说明的是：当前仓库中的 RasterConverter 主要承担“格式转换”职责；重投影、坐标系统转换、裁剪、波段选择等高级处理逻辑在当前代码中未直接实现，但可通过扩展 GDAL 能力或结合加载器元数据进行后续增强。

## 项目结构
与栅格转换相关的核心源码位于 converter 与 loader 子目录，GDAL 生命周期封装于 core 子目录。

```mermaid
graph TB
subgraph "converter"
RC["RasterConverter<br/>格式转换入口"]
end
subgraph "core"
GI["GdalInit<br/>GDAL 注册/销毁"]
PU["PathUtils<br/>路径与编码工具"]
end
subgraph "loader"
GL["GdalRasterLoader<br/>栅格加载与预处理"]
end
RC --> GI
RC --> PU
RC -.->|"可选扩展"| GL
```

**图表来源**
- [RasterConverter.cpp:1-100](file://src/converter/RasterConverter.cpp#L1-L100)
- [GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)
- [PathUtils.h:1-27](file://src/core/PathUtils.h#L1-L27)
- [GdalRasterLoader.cpp:1-155](file://src/loader/GdalRasterLoader.cpp#L1-L155)

**章节来源**
- [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)
- [RasterConverter.cpp:1-100](file://src/converter/RasterConverter.cpp#L1-L100)
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)
- [PathUtils.h:1-27](file://src/core/PathUtils.h#L1-L27)
- [GdalRasterLoader.h:1-30](file://src/loader/GdalRasterLoader.h#L1-L30)
- [GdalRasterLoader.cpp:1-155](file://src/loader/GdalRasterLoader.cpp#L1-L155)

## 核心组件
- RasterConverter：提供导出格式列表、导入过滤器、以及基于 GDAL 的 convertFile 转换函数。所有方法均为静态，适合在工作线程中调用。
- GdalInit：负责 GDAL 的全局注册与销毁，避免 DLL 卸载阶段的崩溃问题。
- PathUtils：统一路径生成、父目录创建与非 ASCII 路径探测，并提供 UTF-8/本地编码转换工具。
- GdalRasterLoader：负责栅格数据加载、尺寸缩放、统计信息计算、波段到 RGBA 的映射，并输出 OSG::Image。

**章节来源**
- [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [PathUtils.h:1-27](file://src/core/PathUtils.h#L1-L27)
- [GdalRasterLoader.h:1-30](file://src/loader/GdalRasterLoader.h#L1-L30)

## 架构总览
下图展示了 RasterConverter 在格式转换过程中的关键交互：确保 GDAL 已注册、根据扩展名解析目标驱动、打开输入数据集、创建输出数据集并关闭资源。

```mermaid
sequenceDiagram
participant Caller as "调用方"
participant RC as "RasterConverter"
participant GI as "GdalInit"
participant GDAL as "GDAL 驱动/数据集"
participant PU as "PathUtils"
Caller->>RC : convertFile(inputPath, outputFormat, outputPath)
RC->>GI : ensureGdalRegistered()
RC->>RC : driverFromExt(outputFormat)
RC->>GDAL : GetDriverByName(driverName)
alt 驱动可用
RC->>GDAL : GDALOpenEx(输入路径, 只读)
RC->>PU : ensureParentDirectory(outputPath)
RC->>GDAL : CreateCopy(输出路径, 源数据集)
GDAL-->>RC : 成功/失败
RC->>GDAL : Close(输出/输入)
RC-->>Caller : 空字符串表示成功，否则错误消息
else 驱动不可用
RC-->>Caller : 返回不支持格式的错误消息
end
```

**图表来源**
- [RasterConverter.cpp:65-99](file://src/converter/RasterConverter.cpp#L65-L99)
- [GdalInit.cpp:5-13](file://src/core/GdalInit.cpp#L5-L13)
- [PathUtils.h:12-15](file://src/core/PathUtils.h#L12-L15)

## 详细组件分析

### RasterConverter：格式转换入口
- 导出格式与驱动映射：通过 getExportFormats 返回支持的导出格式及其 GDAL 驱动短名；driverFromExt 根据扩展名解析驱动。
- 导入过滤器：getImportFormatsFilter 提供常用栅格格式的筛选字符串，便于 UI 层展示。
- 转换流程：convertFile 确保 GDAL 已注册，查找目标驱动，打开输入栅格，创建输出数据集，最后关闭资源并返回结果。

```mermaid
flowchart TD
Start(["开始"]) --> EnsureReg["确保 GDAL 已注册"]
EnsureReg --> ResolveDrv["根据扩展名解析驱动"]
ResolveDrv --> DrvOk{"驱动存在?"}
DrvOk -- "否" --> ErrDrv["返回不支持格式错误"]
DrvOk -- "是" --> OpenSrc["打开输入栅格"]
OpenSrc --> SrcOk{"打开成功?"}
SrcOk -- "否" --> ErrOpen["返回打开失败错误"]
SrcOk -- "是" --> EnsureDir["确保输出目录存在"]
EnsureDir --> CreateDst["CreateCopy 创建输出"]
CreateDst --> DstOk{"写入成功?"}
DstOk -- "否" --> ErrWrite["返回写入失败错误"]
DstOk -- "是" --> CloseRes["关闭输入/输出"]
CloseRes --> Success(["返回空字符串表示成功"])
ErrDrv --> End(["结束"])
ErrOpen --> End
ErrWrite --> End
Success --> End
```

**图表来源**
- [RasterConverter.cpp:19-42](file://src/converter/RasterConverter.cpp#L19-L42)
- [RasterConverter.cpp:65-99](file://src/converter/RasterConverter.cpp#L65-L99)

**章节来源**
- [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)
- [RasterConverter.cpp:1-100](file://src/converter/RasterConverter.cpp#L1-L100)

### GdalInit：GDAL 生命周期管理
- ensureGdalRegistered：进程级一次性注册所有 GDAL 驱动，避免重复注册开销。
- shutdownGdal：按 GDAL 顺序销毁驱动管理器与 VSI 文件管理器，防止 DLL 卸载阶段访问空指针导致的崩溃。

```mermaid
classDiagram
class GdalInit {
+ensureGdalRegistered() void
+shutdownGdal() void
}
```

**图表来源**
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)

**章节来源**
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)

### PathUtils：路径与编码适配
- outputPathFor：生成输出路径（目录+输入文件名+扩展名）。
- ensureParentDirectory：确保输出目录存在。
- containsNonAscii：检测非 ASCII 字符（中文路径）。
- toLocal8Bit/toUtf8：在不同第三方库之间进行编码转换（OSG 本地编码 vs Assimp/GDAL UTF-8）。

```mermaid
classDiagram
class PathUtils {
+outputPathFor(inputPath, outputDir, outputExt) QString
+ensureParentDirectory(filePath) bool
+containsNonAscii(text) bool
+toLocal8Bit(text) std : : string
+toUtf8(text) std : : string
}
```

**图表来源**
- [PathUtils.h:1-27](file://src/core/PathUtils.h#L1-L27)

**章节来源**
- [PathUtils.h:1-27](file://src/core/PathUtils.h#L1-L27)

### GdalRasterLoader：栅格加载与预处理
- 扩展名白名单：包含 tif/tiff/img/vrt/nc/hdf/h4/h5/adf/asc/dem/dt0/dt1/dt2/grd/bil/bsq/bip/ecw/jp2/sid/ers/pix/rst/sdat/aig/ntf/nitf 等。
- isRasterFile/supportedFormatsFilter：判断是否为栅格及生成过滤字符串。
- load：打开栅格数据集，获取维度与波段数，对超大栅格进行长边最大 4096 的缩放；填充元数据（CRS、数据类型、像素大小）；计算每波段统计信息（最小值、最大值、均值、标准差），必要时重新计算；读取波段数据并进行归一化到 0–255；构建 OSG::Image（RGBA，底部行优先），并根据波段数量进行 RGB/灰度/透明度映射。

```mermaid
flowchart TD
LStart(["开始"]) --> OpenDS["打开 GDAL 数据集"]
OpenDS --> CheckDims{"维度/波段有效?"}
CheckDims -- "否" --> LErr["返回错误并关闭"]
CheckDims -- "是" --> Scale["计算缩放比例(长边<=4096)"]
Scale --> Meta["填充元数据(CRS/数据类型/像素大小)"]
Meta --> Stats["计算波段统计(最小/最大/均值/标准差)"]
Stats --> ReadBand["读取波段数据(GDT_Float32)"]
ReadBand --> Normalize["归一化到 0-255"]
Normalize --> BuildImg["构建 OSG::Image(RGBA, 翻转Y轴)"]
BuildImg --> LEnd(["返回 osg::Image"])
LErr --> LEnd
```

**图表来源**
- [GdalRasterLoader.cpp:11-16](file://src/loader/GdalRasterLoader.cpp#L11-L16)
- [GdalRasterLoader.cpp:22-33](file://src/loader/GdalRasterLoader.cpp#L22-L33)
- [GdalRasterLoader.cpp:35-155](file://src/loader/GdalRasterLoader.cpp#L35-L155)

**章节来源**
- [GdalRasterLoader.h:1-30](file://src/loader/GdalRasterLoader.h#L1-L30)
- [GdalRasterLoader.cpp:1-155](file://src/loader/GdalRasterLoader.cpp#L1-L155)

## 依赖关系分析
- RasterConverter 依赖 GdalInit 进行 GDAL 注册，依赖 PathUtils 进行路径与编码处理，并通过 GDAL API 直接与驱动和数据集交互。
- GdalRasterLoader 同样依赖 GdalInit，并在加载过程中读取 CRS、像素大小等元数据，但不执行重投影或裁剪。

```mermaid
graph LR
RC["RasterConverter"] --> GI["GdalInit"]
RC --> PU["PathUtils"]
RC --> GDAL["GDAL API"]
GL["GdalRasterLoader"] --> GI
GL --> GDAL
```

**图表来源**
- [RasterConverter.cpp:1-100](file://src/converter/RasterConverter.cpp#L1-L100)
- [GdalRasterLoader.cpp:1-155](file://src/loader/GdalRasterLoader.cpp#L1-L155)
- [GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)

**章节来源**
- [RasterConverter.cpp:1-100](file://src/converter/RasterConverter.cpp#L1-L100)
- [GdalRasterLoader.cpp:1-155](file://src/loader/GdalRasterLoader.cpp#L1-L155)
- [GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)

## 性能与内存特性
- 大栅格缩放：GdalRasterLoader 对长边超过 4096 的栅格进行缩放，降低内存占用与渲染压力。
- 统计信息优化：优先尝试 GetStatistics，若失败或最小等于最大则回退 ComputeStatistics，避免无效计算。
- 数据类型与归一化：读取为 Float32 后归一化到 0–255，减少精度损失的同时保证可视化范围合理。
- 资源释放：RasterConverter 与 GdalRasterLoader 均在完成后显式关闭数据集，避免内存泄漏。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 驱动不可用：当目标扩展名无法解析为已知驱动时，convertFile 返回“不支持的输出格式”。检查 getExportFormats 与 driverFromExt 的映射。
- 打开失败：GDALOpenEx 返回空指针时，返回“打开栅格失败”。确认输入路径正确且 GDAL 支持该格式。
- 写入失败：CreateCopy 返回空指针时，返回“写入栅格失败”。检查输出目录权限与磁盘空间。
- GDAL 生命周期：确保在应用退出前调用 shutdownGdal，避免 DLL 卸载阶段崩溃。

**章节来源**
- [RasterConverter.cpp:65-99](file://src/converter/RasterConverter.cpp#L65-L99)
- [GdalInit.cpp:15-20](file://src/core/GdalInit.cpp#L15-L20)

## 结论
RasterConverter 提供了简洁、无状态、可在线程中调用的栅格格式转换能力，依托 GDAL 驱动完成数据读写。GdalRasterLoader 实现了栅格加载与基础预处理（统计、缩放、波段映射），适用于可视化场景。当前实现未包含重投影、坐标系统转换、裁剪与波段选择等高级功能，但这些能力可通过扩展 GDAL 接口或在调用链中引入相应模块来实现。

[本节为总结性内容，不直接分析具体文件]

## 附录：使用示例与最佳实践

- 基本格式转换
  - 步骤：调用 convertFile，传入输入路径、输出扩展名（如 tif）、输出路径。
  - 要点：确保 GDAL 已注册；输出目录存在；目标驱动可用。
  - 参考路径：[RasterConverter.cpp:65-99](file://src/converter/RasterConverter.cpp#L65-L99)

- 批量转换
  - 步骤：遍历输入文件列表，为每个文件生成输出路径（可使用 PathUtils::outputPathFor），然后调用 convertFile。
  - 要点：并发调用时需保证 GdalInit 仅注册一次；注意线程安全与错误收集。
  - 参考路径：[PathUtils.h:12-15](file://src/core/PathUtils.h#L12-L15), [RasterConverter.cpp:19-42](file://src/converter/RasterConverter.cpp#L19-L42)

- 加载与可视化
  - 步骤：使用 GdalRasterLoader::load 读取栅格，获取元数据（CRS、数据类型、像素大小）与 OSG::Image。
  - 要点：超大栅格自动缩放；统计信息用于归一化；波段映射至 RGBA。
  - 参考路径：[GdalRasterLoader.cpp:35-155](file://src/loader/GdalRasterLoader.cpp#L35-L155)

- 质量控制与坏值处理
  - 现状：当前加载器通过统计信息归一化，未显式处理坏值（如 NaN、NoData）。
  - 建议：在读取波段后可根据数据集的 NoData 掩码或统计异常值进行替换或剔除，再执行归一化。
  - 参考路径：[GdalRasterLoader.cpp:94-116](file://src/loader/GdalRasterLoader.cpp#L94-L116)

- 精度保持策略
  - 现状：读取为 Float32 后归一化到 0–255，适合可视化；如需高精度保存，应在转换环节保留原始数据类型或使用浮点输出格式。
  - 建议：在 RasterConverter 中增加参数控制输出数据类型与压缩选项，以平衡体积与精度。
  - 参考路径：[RasterConverter.cpp:65-99](file://src/converter/RasterConverter.cpp#L65-L99)

- 重投影与坐标系统转换
  - 现状：当前代码未实现重投影；仅读取 CRS 元数据。
  - 建议：在转换流程中引入 GDAL 重投影能力（例如 Warp 或 SetProjection），根据目标坐标系与像素大小调整输出。
  - 参考路径：[GdalRasterLoader.cpp:78-86](file://src/loader/GdalRasterLoader.cpp#L78-L86)

- 裁剪与波段选择
  - 现状：未实现裁剪与波段选择。
  - 建议：在读取波段时指定感兴趣区域（ROI）与波段索引，再进行归一化与输出。
  - 参考路径：[GdalRasterLoader.cpp:94-116](file://src/loader/GdalRasterLoader.cpp#L94-L116)