# 异步GDAL加载器 (AsyncGdalLoader)

<cite>
**本文引用的文件**   
- [AsyncGdalLoader.h](file://src/loader/AsyncGdalLoader.h)
- [AsyncGdalLoader.cpp](file://src/loader/AsyncGdalLoader.cpp)
- [GdalRasterLoader.h](file://src/loader/GdalRasterLoader.h)
- [GdalRasterLoader.cpp](file://src/loader/GdalRasterLoader.cpp)
- [GdalVectorLoader.h](file://src/loader/GdalVectorLoader.h)
- [GdalVectorLoader.cpp](file://src/loader/GdalVectorLoader.cpp)
- [GdalInit.h](file://src/core/GdalInit.h)
- [GdalInit.cpp](file://src/core/GdalInit.cpp)
- [GdalVectorData.h](file://src/core/GdalVectorData.h)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与内存优化](#性能与内存优化)
8. [故障排除指南](#故障排除指南)
9. [结论](#结论)

## 简介
本文件为 AsyncGdalLoader 异步GDAL加载器的技术文档。该组件将GDAL栅格与矢量数据读取从主线程迁移到独立工作线程，避免大文件打开导致的界面“假死”。其设计要点包括：
- 单后台线程串行执行任务，规避GDAL全局注册表非线程安全的问题
- 基于队列的任务调度、取消与关闭流程
- 栅格数据的尺寸限制与像素值归一化，矢量数据的特征数上限控制
- 通过Qt信号槽实现跨线程结果回传与状态同步
- 统一的GDAL初始化与清理入口，降低崩溃风险

## 项目结构
与异步GDAL加载相关的代码集中在 loader 与 core 两个子目录中：
- loader：负责异步调度、栅格/矢量具体加载逻辑
- core：提供GDAL进程级初始化/清理以及矢量数据结构定义

```mermaid
graph TB
subgraph "loader"
A["AsyncGdalLoader<br/>异步调度"]
B["GdalRasterLoader<br/>栅格读取"]
C["GdalVectorLoader<br/>矢量读取"]
end
subgraph "core"
D["GdalInit<br/>GDAL初始化/清理"]
E["GdalVectorData<br/>矢量数据结构"]
end
A --> B
A --> C
B --> D
C --> D
C --> E
```

**图表来源** 
- [AsyncGdalLoader.h:40-84](file://src/loader/AsyncGdalLoader.h#L40-L84)
- [AsyncGdalLoader.cpp:10-44](file://src/loader/AsyncGdalLoader.cpp#L10-L44)
- [GdalRasterLoader.h:17-29](file://src/loader/GdalRasterLoader.h#L17-L29)
- [GdalVectorLoader.h:7-18](file://src/loader/GdalVectorLoader.h#L7-L18)
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

**章节来源**
- [AsyncGdalLoader.h:1-85](file://src/loader/AsyncGdalLoader.h#L1-L85)
- [AsyncGdalLoader.cpp:1-170](file://src/loader/AsyncGdalLoader.cpp#L1-L170)
- [GdalRasterLoader.h:1-30](file://src/loader/GdalRasterLoader.h#L1-L30)
- [GdalVectorLoader.h:1-19](file://src/loader/GdalVectorLoader.h#L1-L19)
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [GdalVectorData.h:1-36](file://src/core/GdalVectorData.h#L1-L36)

## 核心组件
- AsyncGdalLoader：异步调度器，维护工作线程、任务队列、取消标志与忙闲状态；对外暴露请求栅格/矢量接口，并通过信号返回结果。
- GdalRasterLoader：栅格读取器，负责打开GDAL数据集、统计信息计算、像素归一化、构建OSG图像并返回元数据。
- GdalVectorLoader：矢量读取器，遍历图层与要素，扁平化几何体，收集属性与边界框，返回结构化矢量数据。
- GdalInit：GDAL进程级注册与销毁封装，确保驱动管理器与VSI文件管理器的正确生命周期。
- GdalVectorData：矢量数据载体，包含要素列表、CRS、几何类型、显示计数与截断标记等。

**章节来源**
- [AsyncGdalLoader.h:40-84](file://src/loader/AsyncGdalLoader.h#L40-L84)
- [AsyncGdalLoader.cpp:10-170](file://src/loader/AsyncGdalLoader.cpp#L10-L170)
- [GdalRasterLoader.h:17-29](file://src/loader/GdalRasterLoader.h#L17-L29)
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)
- [GdalVectorLoader.h:7-18](file://src/loader/GdalVectorLoader.h#L7-L18)
- [GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)
- [GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

## 架构总览
异步GDAL加载的整体流程如下：
- 调用方在主线程发起 requestRaster / requestVector
- 任务被入队，若当前空闲则触发 processQueue
- processQueue 在工作线程内循环取出任务，调用对应 Loader 进行I/O与解析
- 结果通过 Qt 信号（rasterReady / vectorReady）回传到主线程
- 支持 cancel 清空队列并丢弃未完成的结果
- 析构时优雅退出工作线程，必要时强制终止

```mermaid
sequenceDiagram
participant UI as "主线程(调用方)"
participant AG as "AsyncGdalLoader"
participant WT as "工作线程"
participant RL as "GdalRasterLoader"
participant VL as "GdalVectorLoader"
UI->>AG : requestRaster(filePath)
UI->>AG : requestVector(filePath)
AG->>AG : enqueue()
AG->>WT : invokeMethod(processQueue)
WT->>AG : processQueue()
alt 栅格任务
WT->>RL : load(filePath, meta, error)
RL-->>WT : osg : : Image + meta
WT-->>UI : emit rasterReady(result)
else 矢量任务
WT->>VL : load(filePath, error)
VL-->>WT : unique_ptr<GdalVectorData>
WT-->>UI : emit vectorReady(result)
end
UI->>AG : cancel()
AG->>AG : clear queue & set cancel flag
```

**图表来源**
- [AsyncGdalLoader.cpp:52-91](file://src/loader/AsyncGdalLoader.cpp#L52-L91)
- [AsyncGdalLoader.cpp:93-163](file://src/loader/AsyncGdalLoader.cpp#L93-L163)
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)
- [GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)

## 详细组件分析

### AsyncGdalLoader：线程池管理与任务调度
- 线程模型
  - 使用单个 QThread 作为后台工作线程，所有GDAL操作在该线程串行执行，避免GDAL全局注册表的并发问题
  - 通过 QObject 的 moveToThread 机制，将 processQueue 的调用切到工作线程执行
- 任务队列
  - 内部维护 QVector<Job>，Job 包含路径与类型（栅格/矢量）
  - enqueue 去重相同请求，并在首次需要时通过 Qt::QueuedConnection 触发 processQueue
- 取消与关闭
  - cancel 清空队列并设置原子取消标志
  - 析构时设置 shuttingDown 标志，等待线程退出，超时则 terminate 并再次等待
- 忙闲状态
  - m_busy 与 busyChanged 信号用于通知界面当前是否忙碌
  - setBusy 在信号发出时自动排队到主线程，保证UI更新安全

```mermaid
flowchart TD
Start(["进入 processQueue"]) --> CheckThread{"是否在工作线程?"}
CheckThread --> |否| InvokeWorker["invokeMethod(m_worker, processQueue)"]
InvokeWorker --> End(["返回"])
CheckThread --> |是| LoopStart["循环取任务"]
LoopStart --> QueueEmpty{"队列为空或正在关闭?"}
QueueEmpty --> |是| SetIdle["m_busy=false"] --> End
QueueEmpty --> |否| TakeJob["取出 Job 并置 m_busy=true"]
TakeJob --> EmitBusy["emit busyChanged(true)"]
EmitBusy --> CancelCheck{"取消或关闭?"}
CancelCheck --> |是| SkipLoad["跳过加载"] --> MoreCheck["检查更多任务"]
CancelCheck --> |否| DoLoad{"栅格还是矢量?"}
DoLoad --> |栅格| LoadRaster["GdalRasterLoader::load(...)"]
DoLoad --> |矢量| LoadVector["GdalVectorLoader::load(...)"]
LoadRaster --> ResultCheck{"取消或关闭?"}
LoadVector --> ResultCheck
ResultCheck --> |是| LogDiscard["记录丢弃日志"] --> MoreCheck
ResultCheck --> |否| EmitResult["emit rasterReady/vectorReady"]
EmitResult --> MoreCheck["检查更多任务"]
MoreCheck --> |有且未取消| LoopStart
MoreCheck --> |无或取消| SetIdle["m_busy=false"] --> End
```

**图表来源**
- [AsyncGdalLoader.cpp:93-163](file://src/loader/AsyncGdalLoader.cpp#L93-L163)

**章节来源**
- [AsyncGdalLoader.h:40-84](file://src/loader/AsyncGdalLoader.h#L40-L84)
- [AsyncGdalLoader.cpp:10-44](file://src/loader/AsyncGdalLoader.cpp#L10-L44)
- [AsyncGdalLoader.cpp:52-91](file://src/loader/AsyncGdalLoader.cpp#L52-L91)
- [AsyncGdalLoader.cpp:93-170](file://src/loader/AsyncGdalLoader.cpp#L93-L170)

### GdalRasterLoader：栅格读取与I/O优化
- 打开与校验
  - 调用 ensureGdalRegistered 确保驱动已注册
  - GDALOpen 以只读模式打开，失败时返回错误信息
  - 校验宽高与波段数，非法则提前关闭并返回
- 尺寸限制与下采样
  - 对长边超过阈值的栅格进行缩放，限制输出尺寸，避免过大内存占用
- 元数据填充
  - 填充宽度、高度、波段数、数据类型、地理变换与投影WKT
- 像素读取与归一化
  - 读取波段数据到浮点缓冲区，计算统计量并进行线性归一化到0-255
  - 根据波段数量映射为RGBA或灰度+透明度
- OSG图像构建
  - 分配osg::Image，按行翻转Y轴后写入像素数据

```mermaid
flowchart TD
RStart(["load(filePath)"]) --> EnsureReg["ensureGdalRegistered()"]
EnsureReg --> OpenDS["GDALOpen(ReadOnly)"]
OpenDS --> OpenOk{"打开成功?"}
OpenOk --> |否| ReturnErr["返回错误信息"] --> REnd(["结束"])
OpenOk --> |是| Validate["校验宽高与波段数"]
Validate --> Valid{"有效?"}
Valid --> |否| CloseDS["GDALClose(ds)"] --> ReturnErr
Valid --> |是| Scale["计算输出尺寸(限制最大边)"]
Scale --> Meta["填充元数据(CRS/数据类型/像素大小)"]
Meta --> ReadBands["逐波段读取并统计"]
ReadBands --> Normalize["归一化到0-255"]
Normalize --> BuildImg["构建osg::Image(RGBA)"]
BuildImg --> CloseDS["GDALClose(ds)"]
CloseDS --> REnd
```

**图表来源**
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)

**章节来源**
- [GdalRasterLoader.h:17-29](file://src/loader/GdalRasterLoader.h#L17-L29)
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)

### GdalVectorLoader：矢量读取与扁平化
- 打开与基本信息
  - 使用 GDALOpenEx 以向量只读模式打开
  - 获取驱动名、图层数、CRS、几何类型与要素总数
- 边界框聚合
  - 累加各图层与要素的包围盒，得到整体minX/minY/maxX/maxY
- 要素扁平化
  - 提取属性字段，递归扁平化几何体（点、线、多边形及其集合）
  - 限制最大特征数，超出时设置 truncated 标记
- 资源释放
  - 逐个销毁OGRFeature，最后关闭数据集

```mermaid
flowchart TD
VStart(["load(filePath)"]) --> EnsureReg["ensureGdalRegistered()"]
EnsureReg --> OpenEx["GDALOpenEx(Vector, ReadOnly)"]
OpenEx --> OpenOk{"打开成功?"}
OpenOk --> |否| ReturnErr["返回错误信息"] --> VEnd(["结束"])
OpenOk --> |是| InitData["初始化GdalVectorData(格式/图层/CRS/几何类型)"]
InitData --> LoopLayers["遍历图层"]
LoopLayers --> GetExtent["获取图层范围并聚合bbox"]
GetExtent --> ResetRead["ResetReading()"]
ResetRead --> LoopFeats["遍历要素"]
LoopFeats --> ExtractAttrs["提取属性"]
ExtractAttrs --> FlattenGeom["扁平化几何(点/线/多边形)"]
FlattenGeom --> UpdateBbox["更新要素bbox"]
UpdateBbox --> DestroyFeat["DestroyFeature(feat)"]
DestroyFeat --> LimitCheck{"达到最大特征数?"}
LimitCheck --> |是| MarkTruncated["truncated=true"] --> BreakLoop["跳出循环"]
LimitCheck --> |否| LoopFeats
BreakLoop --> CloseDS["GDALClose(ds)"]
CloseDS --> VEnd
```

**图表来源**
- [GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)

**章节来源**
- [GdalVectorLoader.h:7-18](file://src/loader/GdalVectorLoader.h#L7-L18)
- [GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
- [GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

### GdalInit：GDAL初始化与清理
- ensureGdalRegistered：进程级一次性注册所有GDAL驱动
- shutdownGdal：按顺序销毁驱动管理器与VSI文件管理器，避免DLL卸载阶段崩溃

**章节来源**
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)

## 依赖关系分析
- AsyncGdalLoader 依赖 GdalRasterLoader 与 GdalVectorLoader 完成实际I/O
- 栅格与矢量加载均依赖 GdalInit 进行GDAL驱动注册
- 矢量加载结果使用 GdalVectorData 承载结构化数据

```mermaid
classDiagram
class AsyncGdalLoader {
+requestRaster(filePath)
+requestVector(filePath)
+cancel()
+isBusy() bool
-enqueue(filePath, raster)
-processQueue()
-setBusy(busy)
-m_thread
-m_worker
-m_queue
-m_busy
-m_cancelRequested
-m_shuttingDown
}
class GdalRasterLoader {
+load(filePath, meta, errorMsg) osg : : ref_ptr<Image>
+supportedFormatsFilter() QString
+isRasterFile(ext) bool
}
class GdalVectorLoader {
+load(filePath, errorMsg) unique_ptr<GdalVectorData>
+supportedFormatsFilter() QString
+isVectorFile(ext) bool
}
class GdalInit {
+ensureGdalRegistered() void
+shutdownGdal() void
}
class GdalVectorData {
+filePath QString
+format QString
+crs QString
+geomType QString
+featureCount int
+displayedCount int
+truncated bool
+layerCount int
+minX minY maxX maxY double
+features QVector<GdalFeature>
+isValid() bool
}
AsyncGdalLoader --> GdalRasterLoader : "调用栅格加载"
AsyncGdalLoader --> GdalVectorLoader : "调用矢量加载"
GdalRasterLoader --> GdalInit : "确保GDAL注册"
GdalVectorLoader --> GdalInit : "确保GDAL注册"
GdalVectorLoader --> GdalVectorData : "返回矢量数据"
```

**图表来源**
- [AsyncGdalLoader.h:40-84](file://src/loader/AsyncGdalLoader.h#L40-L84)
- [GdalRasterLoader.h:17-29](file://src/loader/GdalRasterLoader.h#L17-L29)
- [GdalVectorLoader.h:7-18](file://src/loader/GdalVectorLoader.h#L7-L18)
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

**章节来源**
- [AsyncGdalLoader.h:40-84](file://src/loader/AsyncGdalLoader.h#L40-L84)
- [GdalRasterLoader.h:17-29](file://src/loader/GdalRasterLoader.h#L17-L29)
- [GdalVectorLoader.h:7-18](file://src/loader/GdalVectorLoader.h#L7-L18)
- [GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

## 性能与内存优化
- 栅格尺寸限制
  - 对长边超过阈值的栅格进行缩放，减少像素缓冲与显存占用
- 像素归一化
  - 使用统计最小/最大值进行线性映射，提升可视化对比度
- 矢量特征数上限
  - 限制最大特征数，防止超大矢量导致内存暴涨
- 资源及时释放
  - 栅格与矢量均在完成后关闭GDAL数据集，矢量逐要素销毁，避免泄漏
- 线程安全
  - 单工作线程串行执行，避免GDAL全局状态竞争
- I/O优化建议
  - 合理设置批处理大小，避免过多并发请求堆积
  - 对重复请求进行去重，减少冗余I/O

[本节为通用指导，不直接分析具体文件]

## 故障排除指南
- 无法打开文件
  - 检查路径有效性、扩展名是否在支持列表中
  - 查看错误消息（栅格/矢量加载函数可返回errorMsg）
- 界面仍卡顿
  - 确认请求通过 AsyncGdalLoader 提交，而非直接在主线程调用GDAL
  - 检查是否频繁创建/销毁加载器实例，建议复用
- 取消无效
  - 确保在任务执行前或执行过程中调用 cancel
  - 注意取消仅丢弃尚未发出的结果，已在途结果可能仍会回调
- 崩溃或退出异常
  - 确保在应用退出前调用 shutdownGdal
  - 避免在多线程中直接访问GDAL对象，统一由工作线程处理

**章节来源**
- [AsyncGdalLoader.cpp:29-44](file://src/loader/AsyncGdalLoader.cpp#L29-L44)
- [GdalRasterLoader.cpp:35-154](file://src/loader/GdalRasterLoader.cpp#L35-L154)
- [GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
- [GdalInit.cpp:5-19](file://src/core/GdalInit.cpp#L5-L19)

## 结论
AsyncGdalLoader 通过单工作线程串行调度与Qt信号槽机制，实现了GDAL栅格与矢量数据的异步加载。配合栅格尺寸限制、矢量特征数上限与统一的GDAL生命周期管理，既保证了用户体验，也降低了内存与崩溃风险。建议在业务层复用加载器实例、合理使用取消与批量请求，以获得更稳定的性能表现。

[本节为总结性内容，不直接分析具体文件]