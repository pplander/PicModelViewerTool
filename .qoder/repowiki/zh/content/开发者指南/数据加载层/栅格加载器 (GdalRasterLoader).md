# 栅格加载器 (GdalRasterLoader)

<cite>
**本文引用的文件**
- [GdalRasterLoader.h](file://src/loader/GdalRasterLoader.h)
- [GdalRasterLoader.cpp](file://src/loader/GdalRasterLoader.cpp)
- [GdalInit.h](file://src/core/GdalInit.h)
- [GdalInit.cpp](file://src/core/GdalInit.cpp)
- [AsyncGdalLoader.h](file://src/loader/AsyncGdalLoader.h)
- [AsyncGdalLoader.cpp](file://src/loader/AsyncGdalLoader.cpp)
- [RasterConverter.h](file://src/converter/RasterConverter.h)
- [RasterConverter.cpp](file://src/converter/RasterConverter.cpp)
- [MainWindowFileOps.cpp](file://src/ui/MainWindowFileOps.cpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与内存优化](#性能与内存优化)
8. [可视化与渲染建议](#可视化与渲染建议)
9. [错误处理、数据验证与兼容性测试](#错误处理数据验证与兼容性测试)
10. [结论](#结论)

## 简介
本技术文档围绕 GdalRasterLoader 栅格加载器，系统说明 GDAL 库的集成方式、地理空间数据的读取机制、支持的栅格格式及其特性、坐标与投影信息的提取、像素数据处理流程、颜色通道映射策略、透明度处理、大规模栅格数据的分块与降采样策略、内存优化方法，以及可视化渲染和性能调优实践。同时给出错误处理、数据验证与兼容性测试的实践指南，帮助开发者在工程中使用该加载器安全、高效地加载与展示栅格数据。

## 项目结构
GdalRasterLoader 位于 src/loader 下，负责通过 GDAL 打开栅格数据集，提取元数据（坐标系、数据类型、波段数、尺寸、像素大小），将多波段栅格转换为 OSG 图像，并返回给上层 UI 或转换模块使用。GDAL 的进程级初始化与清理由 core/GdalInit 提供。异步加载由 loader/AsyncGdalLoader 封装，避免主线程阻塞。导出格式能力由 converter/RasterConverter 暴露。

```mermaid
graph TB
subgraph "加载层"
A["GdalRasterLoader<br/>栅格读取与像素处理"]
B["AsyncGdalLoader<br/>后台串行队列"]
end
subgraph "核心基础设施"
C["GdalInit<br/>GDAL注册与销毁"]
end
subgraph "转换与导出"
D["RasterConverter<br/>导出驱动与过滤器"]
end
subgraph "UI 调用方"
E["MainWindowFileOps<br/>统计信息更新与状态提示"]
end
E --> B
B --> A
A --> C
E --> D
```

**图表来源**
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)
- [GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)
- [AsyncGdalLoader.cpp:10-44](file://src/loader/AsyncGdalLoader.cpp#L10-L44)
- [RasterConverter.cpp:19-31](file://src/converter/RasterConverter.cpp#L19-L31)
- [MainWindowFileOps.cpp:460-470](file://src/ui/MainWindowFileOps.cpp#L460-L470)

**章节来源**
- [GdalRasterLoader.h:7-29](file://src/loader/GdalRasterLoader.h#L7-L29)
- [GdalRasterLoader.cpp:11-33](file://src/loader/GdalRasterLoader.cpp#L11-L33)
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [AsyncGdalLoader.h:16-85](file://src/loader/AsyncGdalLoader.h#L16-L85)
- [RasterConverter.h:7-29](file://src/converter/RasterConverter.h#L7-L29)

## 核心组件
- GdalRasterLoader：静态接口，负责打开 GDAL 数据集、读取元数据、执行像素归一化与通道映射、生成 osg::Image。
- GdalInit：进程级 GDAL 注册与销毁，确保驱动可用且释放资源。
- AsyncGdalLoader：单后台线程串行队列，封装栅格/矢量加载请求，避免主线程阻塞。
- RasterConverter：导出格式列表与驱动映射，支持 GeoTIFF、PNG、JPEG、JPEG2000、Erdas IMG、BMP、GIF、ENVI 等。
- MainWindowFileOps：接收加载结果，更新统计信息与状态栏。

**章节来源**
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)
- [GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)
- [AsyncGdalLoader.cpp:10-44](file://src/loader/AsyncGdalLoader.cpp#L10-L44)
- [RasterConverter.cpp:19-31](file://src/converter/RasterConverter.cpp#L19-L31)
- [MainWindowFileOps.cpp:460-470](file://src/ui/MainWindowFileOps.cpp#L460-L470)

## 架构总览
GdalRasterLoader 作为栅格读取的核心实现，遵循“打开数据集 → 校验维度与波段 → 计算输出尺寸（大图像降采样）→ 填充元数据 → 逐波段读取与统计归一化 → 构建 RGBA 图像”的流程。GDAL 初始化由 ensureGdalRegistered 保证一次注册；关闭时由 shutdownGdal 统一释放。异步加载器将请求入队并在后台线程串行执行，完成后以信号形式回传结果。

```mermaid
sequenceDiagram
participant UI as "界面层"
participant Async as "AsyncGdalLoader"
participant Loader as "GdalRasterLoader"
participant GDAL as "GDAL 驱动"
participant Init as "GdalInit"
UI->>Async : requestRaster(filePath)
Async->>Async : enqueue()
Async->>Loader : load(filePath, meta, errorMsg)
Loader->>Init : ensureGdalRegistered()
Init-->>Loader : 已注册
Loader->>GDAL : GDALOpen(只读)
GDAL-->>Loader : Dataset
Loader->>GDAL : GetRasterXSize/YSize/Count
Loader->>GDAL : GetGeoTransform / GetProjectionRef
Loader->>GDAL : GetStatistics / ComputeStatistics
Loader->>GDAL : RasterIO(按波段读取)
GDAL-->>Loader : 浮点波段数据
Loader->>Loader : 归一化到 0-255
Loader->>Loader : 构建 osg : : Image(RGBA)
Loader-->>Async : osg : : Image + meta
Async-->>UI : rasterReady(result)
```

**图表来源**
- [AsyncGdalLoader.cpp:122-133](file://src/loader/AsyncGdalLoader.cpp#L122-L133)
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)
- [GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)

## 详细组件分析

### GdalRasterLoader：栅格读取与像素处理
- 支持的输入扩展名集合包含 tif/tiff/img/vrt/nc/hdf/h4/h5/adf/asc/dem/dt0/dt1/dt2/grd/bil/bsq/bip/ecw/jp2/sid/ers/pix/rst/sdat/aig/ntf/nitf 等。
- isRasterFile 用于判断扩展名是否属于栅格类型；supportedFormatsFilter 生成文件选择器的过滤字符串。
- load 流程：
  - 确保 GDAL 已注册。
  - 以只读方式打开数据集，失败则设置 errorMsg 并返回空。
  - 获取全尺寸 fullW/fullH 与波段数 bands，若无效则关闭并返回错误。
  - 对长边超过 4096 的数据集进行缩放，得到 outW/outH。
  - 填充 GdalRasterMeta：宽度、高度、波段数、数据类型、像素大小（从仿射变换 gt[1]/gt[5] 取绝对值）、CRS（WKT）。
  - 根据波段数量决定 useBands（最多 3），为每个波段读取整幅图像到 float 数组。
  - 使用 GetStatistics 或 ComputeStatistics 计算最小/最大值，进行线性归一化到 0-255。
  - 构建 osg::Image（RGBA，GL_UNSIGNED_BYTE），行序从 GDAL 顶部到底部翻转至 OSG 底部向上。
  - 通道映射：
    - 3 波段：R/G/B 取自前三个波段，Alpha=255。
    - 2 波段：灰度来自第一波段，Alpha 来自第二波段。
    - 1 波段：灰度图，Alpha=255。
  - 关闭数据集并返回 osg::Image。

```mermaid
flowchart TD
Start(["进入 load"]) --> Ensure["ensureGdalRegistered()"]
Ensure --> Open["GDALOpen(只读)"]
Open --> Check{"打开成功?"}
Check --> |否| Error["设置 errorMsg 并返回空"]
Check --> |是| Meta["读取尺寸/波段/仿射变换/投影"]
Meta --> Scale{"长边 > 4096 ?"}
Scale --> |是| Down["计算 outW/outH 缩放"]
Scale --> |否| Keep["保持 fullW/fullH"]
Down --> Bands["确定 useBands = min(bands,3)"]
Keep --> Bands
Bands --> Read["逐波段 RasterIO 读取到 float"]
Read --> Stats["GetStatistics/ComputeStatistics"]
Stats --> Normalize["归一化到 0-255"]
Normalize --> Build["分配 osg::Image(RGBA)"]
Build --> Map["通道映射与 Y 轴翻转"]
Map --> Close["GDALClose"]
Close --> Return(["返回 osg::Image"])
```

**图表来源**
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)

**章节来源**
- [GdalRasterLoader.cpp:11-33](file://src/loader/GdalRasterLoader.cpp#L11-L33)
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)

### GdalInit：GDAL 生命周期管理
- ensureGdalRegistered：进程内首次调用时执行 GDALAllRegister，后续调用直接返回。
- shutdownGdal：调用 GDALDestroyDriverManager 与 VSICleanupFileManager，避免 DLL 卸载阶段的崩溃问题。

**章节来源**
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)

### AsyncGdalLoader：异步加载与串行队列
- 创建独立 QThread，工作对象仅用于切到后台线程执行。
- requestRaster/requestVector 将请求入队，去重相同路径与类型。
- processQueue 在工作线程中串行处理队列，调用 GdalRasterLoader::load 或 GdalVectorLoader::load，完成后发射 rasterReady/vectorReady。
- 支持 cancel 清空队列与丢弃结果，shutdown 时等待线程结束。

```mermaid
classDiagram
class AsyncGdalLoader {
+bool isBusy()
+void requestRaster(filePath)
+void requestVector(filePath)
+void cancel()
-void enqueue(filePath, raster)
-void processQueue()
-void setBusy(busy)
-QThread* m_thread
-QObject* m_worker
-QMutex m_mutex
-QVector~Job~ m_queue
-bool m_busy
-atomic<bool> m_cancelRequested
-atomic<bool> m_shuttingDown
}
class Job {
+QString path
+bool raster
}
class GdalRasterLoader {
+static load(filePath, meta, errorMsg)
+static supportedFormatsFilter()
+static isRasterFile(ext)
}
AsyncGdalLoader --> GdalRasterLoader : "调用 load"
AsyncGdalLoader --> Job : "持有"
```

**图表来源**
- [AsyncGdalLoader.h:16-85](file://src/loader/AsyncGdalLoader.h#L16-L85)
- [AsyncGdalLoader.cpp:10-44](file://src/loader/AsyncGdalLoader.cpp#L10-L44)
- [AsyncGdalLoader.cpp:122-133](file://src/loader/AsyncGdalLoader.cpp#L122-L133)

**章节来源**
- [AsyncGdalLoader.h:16-85](file://src/loader/AsyncGdalLoader.h#L16-L85)
- [AsyncGdalLoader.cpp:10-44](file://src/loader/AsyncGdalLoader.cpp#L10-L44)
- [AsyncGdalLoader.cpp:122-133](file://src/loader/AsyncGdalLoader.cpp#L122-L133)

### RasterConverter：导出格式与驱动映射
- getExportFormats 返回支持的导出格式及对应 GDAL 驱动短名，包括 GeoTIFF、PNG、JPEG、JPEG2000、Erdas IMG、BMP、GIF、ENVI。
- driverFromExt 根据扩展名匹配驱动名称。
- getImportFormatsFilter 提供导入时的文件过滤器。

**章节来源**
- [RasterConverter.h:7-29](file://src/converter/RasterConverter.h#L7-L29)
- [RasterConverter.cpp:19-31](file://src/converter/RasterConverter.cpp#L19-L31)
- [RasterConverter.cpp:44-63](file://src/converter/RasterConverter.cpp#L44-L63)

### UI 集成：MainWindowFileOps
- 接收栅格加载结果后更新统计信息（宽、高、波段数、数据类型），并显示状态栏文本。

**章节来源**
- [MainWindowFileOps.cpp:460-470](file://src/ui/MainWindowFileOps.cpp#L460-L470)

## 依赖关系分析
- GdalRasterLoader 依赖 GDAL 驱动（gdal_priv.h）与 OSG Image。
- GdalInit 提供 GDAL 全局注册与销毁，被 GdalRasterLoader 与 RasterConverter 间接使用。
- AsyncGdalLoader 依赖 GdalRasterLoader 与 GdalVectorLoader，并通过 Qt 信号槽与 UI 交互。
- RasterConverter 依赖 GDAL 驱动管理器进行导出。

```mermaid
graph LR
GRL["GdalRasterLoader"] --> GDAL["GDAL 驱动"]
GRL --> OSG["osg::Image"]
GRL --> GI["GdalInit"]
AG["AsyncGdalLoader"] --> GRL
RC["RasterConverter"] --> GDAL
UI["MainWindowFileOps"] --> AG
```

**图表来源**
- [GdalRasterLoader.cpp:1-9](file://src/loader/GdalRasterLoader.cpp#L1-L9)
- [GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)
- [AsyncGdalLoader.cpp:122-133](file://src/loader/AsyncGdalLoader.cpp#L122-L133)
- [RasterConverter.cpp:19-31](file://src/converter/RasterConverter.cpp#L19-L31)

**章节来源**
- [GdalRasterLoader.cpp:1-9](file://src/loader/GdalRasterLoader.cpp#L1-L9)
- [GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)
- [AsyncGdalLoader.cpp:122-133](file://src/loader/AsyncGdalLoader.cpp#L122-L133)
- [RasterConverter.cpp:19-31](file://src/converter/RasterConverter.cpp#L19-L31)

## 性能与内存优化
- 大图像降采样：当全尺寸长边超过 4096 时，按比例缩放输出尺寸，降低显存占用与 I/O 压力。
- 像素归一化：使用 GetStatistics 或 ComputeStatistics 计算最小/最大值，线性映射到 0-255，提升对比度与显示效果。
- 内存布局：每波段数据以 std::vector<float> 存储，随后一次性写入 osg::Image 的 GL_RGBA 缓冲区，减少中间拷贝。
- 行序处理：GDAL 行序从上到下，OSG 从下到上，需在写入时翻转 Y 轴。
- 异步串行：AsyncGdalLoader 在同一后台线程串行执行，避免 GDAL 全局注册表非线程安全问题。
- 关闭顺序：在应用退出前调用 shutdownGdal，避免 DLL 卸载阶段崩溃。

**章节来源**
- [GdalRasterLoader.cpp:60-67](file://src/loader/GdalRasterLoader.cpp#L60-L67)
- [GdalRasterLoader.cpp:97-116](file://src/loader/GdalRasterLoader.cpp#L97-L116)
- [GdalRasterLoader.cpp:120-151](file://src/loader/GdalRasterLoader.cpp#L120-L151)
- [AsyncGdalLoader.cpp:10-44](file://src/loader/AsyncGdalLoader.cpp#L10-L44)
- [GdalInit.cpp:15-19](file://src/core/GdalInit.cpp#L15-L19)

## 可视化与渲染建议
- 色彩映射：当前实现将多波段栅格映射为 RGB 或灰度+Alpha，适合纹理贴图与基础可视化。对于科学数据，可在渲染管线中进行自定义着色器映射（如伪彩色、对数缩放）。
- 透明度：两波段情况下第二波段作为 Alpha；若需更精确透明度，建议在预处理阶段生成带透明通道的 PNG/JPEG2000。
- 分辨率控制：结合视距与屏幕分辨率动态调整 LOD，避免过高分辨率导致卡顿。
- 批量加载：使用 AsyncGdalLoader 的队列机制，避免 UI 阻塞；必要时限制并发任务数。

[本节为概念性指导，不直接分析具体文件]

## 错误处理、数据验证与兼容性测试
- 打开失败：GDALOpen 返回空时设置 errorMsg 并返回 nullptr。
- 维度与波段校验：fullW/fullH/bands 必须大于 0，否则关闭数据集并返回错误。
- 统计失败回退：GetStatistics 失败或 bMin==bMax 时尝试 ComputeStatistics；仍失败则使用默认范围 0-255。
- 数据类型与 CRS：dataType 来自首波段的 GDALGetDataTypeName；crs 来自 GetProjectionRef，为空时标记为 Unknown。
- 兼容性测试：
  - 覆盖常见栅格格式（GeoTIFF、PNG、JPEG、JPEG2000、Erdas IMG、ENVI 等）。
  - 验证不同波段数（1/2/3）与数据类型（整型、浮点）下的归一化与通道映射。
  - 验证超大图像的降采样与内存占用。
  - 验证异步队列的去重、取消与线程安全。

**章节来源**
- [GdalRasterLoader.cpp:42-58](file://src/loader/GdalRasterLoader.cpp#L42-L58)
- [GdalRasterLoader.cpp:97-116](file://src/loader/GdalRasterLoader.cpp#L97-L116)
- [GdalRasterLoader.cpp:70-86](file://src/loader/GdalRasterLoader.cpp#L70-L86)
- [RasterConverter.cpp:19-31](file://src/converter/RasterConverter.cpp#L19-L31)

## 结论
GdalRasterLoader 提供了稳定、高效的栅格数据加载能力，结合 GDAL 强大的格式支持与 OSG 的图形管线，能够在桌面应用中快速展示栅格数据。通过异步串行加载、大图像降采样、像素归一化与通道映射，系统在易用性与性能之间取得平衡。配合 RasterConverter 的导出能力与 UI 层的统计反馈，形成完整的栅格数据工作流。建议在科学可视化场景中引入自定义着色器与 LOD 策略，进一步提升渲染质量与交互体验。