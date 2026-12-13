# 转换工作器 (ConvertWorker)

<cite>
**本文档引用的文件**   
- [ConvertWorker.h](file://src/converter/ConvertWorker.h)
- [ConvertWorker.cpp](file://src/converter/ConvertWorker.cpp)
- [FormatRegistry.h](file://src/core/FormatRegistry.h)
- [ImageConverter.h](file://src/converter/ImageConverter.h)
- [ModelConverter.h](file://src/converter/ModelConverter.h)
- [RasterConverter.h](file://src/converter/RasterConverter.h)
- [VectorConverter.h](file://src/converter/VectorConverter.h)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能考量](#性能考量)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录](#附录)

## 简介
本技术文档围绕 ConvertWorker 转换工作器，系统性解析其任务队列管理、生命周期、多线程调度、错误处理与监控能力。ConvertWorker 以“值语义”的 ConvertTask 描述一次批量转换任务，在工作线程中串行执行每个文件的转换，并通过 Qt 信号向 UI 线程汇报进度、单文件完成状态和最终结果。它通过原子取消标记支持随时取消，并借助 FormatRegistry 与具体转换器（模型、图像、栅格、矢量）完成实际的文件格式转换。

## 项目结构
ConvertWorker 位于 src/converter 目录，属于“转换器层”，负责编排不同数据类型的转换流程；其输入输出路径、类别判定与扩展名过滤由 core/FormatRegistry 提供；具体转换逻辑委托给 ImageConverter、ModelConverter、RasterConverter、VectorConverter。

```mermaid
graph TB
subgraph "转换器层"
CW["ConvertWorker<br/>批量转换编排"]
IC["ImageConverter<br/>图像转换"]
MC["ModelConverter<br/>模型转换"]
RC["RasterConverter<br/>栅格转换"]
VC["VectorConverter<br/>矢量转换"]
end
subgraph "核心服务"
FR["FormatRegistry<br/>格式注册与分类"]
PU["PathUtils<br/>路径工具"]
LOG["Logger<br/>日志"]
GDAL["GDAL 初始化<br/>ensureGdalRegistered"]
end
CW --> FR
CW --> PU
CW --> LOG
CW --> IC
CW --> MC
CW --> RC
CW --> VC
RC --> GDAL
VC --> GDAL
```

**图表来源** 
- [ConvertWorker.cpp:1-105](file://src/converter/ConvertWorker.cpp#L1-L105)
- [ConvertWorker.h:1-48](file://src/converter/ConvertWorker.h#L1-L48)
- [FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [ImageConverter.h:1-22](file://src/converter/ImageConverter.h#L1-L22)
- [ModelConverter.h:1-45](file://src/converter/ModelConverter.h#L1-L45)
- [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)
- [VectorConverter.h:1-30](file://src/converter/VectorConverter.h#L1-L30)

**章节来源**
- [ConvertWorker.h:1-48](file://src/converter/ConvertWorker.h#L1-L48)
- [ConvertWorker.cpp:1-105](file://src/converter/ConvertWorker.cpp#L1-L105)
- [FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)

## 核心组件
- ConvertTask：描述一次批量转换任务的值类型结构体，包含输入文件列表、目标扩展名、输出目录、文件类别以及是否覆盖已存在输出等字段。该结构体可安全跨线程拷贝。
- ConvertWorker：基于 QObject 的工作者类，提供 run() 槽函数用于启动批量转换，cancel() 用于线程安全取消，并通过 progress、fileFinished、finished 三个信号向调用方（通常为 UI 线程）反馈进度、单文件完成状态和最终统计。
- 具体转换器：ImageConverter、ModelConverter、RasterConverter、VectorConverter 均提供静态 convertFile 接口，返回空字符串表示成功，否则返回失败原因。
- FormatRegistry：提供文件类别判定、扩展名集合、导入导出过滤器等能力，供上层统一决策。

**章节来源**
- [ConvertWorker.h:11-47](file://src/converter/ConvertWorker.h#L11-L47)
- [ConvertWorker.cpp:23-42](file://src/converter/ConvertWorker.cpp#L23-L42)
- [ImageConverter.h:1-22](file://src/converter/ImageConverter.h#L1-L22)
- [ModelConverter.h:1-45](file://src/converter/ModelConverter.h#L1-L45)
- [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)
- [VectorConverter.h:1-30](file://src/converter/VectorConverter.h#L1-L30)
- [FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)

## 架构总览
ConvertWorker 作为编排者，将任务按 FileCategory 分派到对应转换器。栅格与矢量转换在首次使用前会确保 GDAL 已注册。整个流程通过 Qt 的信号槽机制实现线程间通信，保证 UI 响应性。

```mermaid
sequenceDiagram
participant UI as "UI 线程"
participant Worker as "ConvertWorker(工作线程)"
participant Path as "PathUtils"
participant Cat as "FormatRegistry"
participant Conv as "具体转换器"
participant Log as "Logger"
UI->>Worker : run(ConvertTask)
Worker->>Log : 记录开始信息
loop 遍历 files
Worker->>UI : progress(current,total,fileName)
Worker->>Path : outputPathFor(input,outputDir,format)
alt 不覆盖且输出已存在
Worker->>UI : fileFinished(fileName,"output already exists")
else 正常转换
Worker->>Cat : 根据 category 选择转换器
Worker->>Conv : convertFile(input,format,output)
Conv-->>Worker : 空串=成功, 非空=失败原因
Worker->>UI : fileFinished(fileName,error)
end
end
Worker->>UI : finished(okCount,failCount,failures)
```

**图表来源** 
- [ConvertWorker.cpp:44-104](file://src/converter/ConvertWorker.cpp#L44-L104)
- [ConvertWorker.h:35-41](file://src/converter/ConvertWorker.h#L35-L41)
- [FormatRegistry.h:31-41](file://src/core/FormatRegistry.h#L31-L41)

## 详细组件分析

### ConvertWorker 任务队列与生命周期
- 任务队列：ConvertTask.files 为待处理文件列表，run() 内部按顺序逐个处理，形成“隐式队列”。当前实现为串行执行，无显式优先级队列或并发控制。
- 生命周期：
  - 创建：构造 ConvertWorker 对象，通常 moveToThread 后由线程事件循环驱动。
  - 启动：UI 线程通过信号槽触发 run(task)。
  - 执行：逐文件计算输出路径、检查覆盖策略、调用具体转换器。
  - 回调：每步 emit progress/fileFinished，结束时 emit finished。
  - 取消：cancel() 置位原子标记，run() 在每次迭代前检查，达到即停止。
- 资源分配：未使用线程池或互斥锁；GDAL 仅在栅格/矢量转换前确保注册。

```mermaid
flowchart TD
Start(["run(task)"]) --> Init["重置取消标记<br/>初始化计数与失败列表"]
Init --> Empty{"files 为空?"}
Empty --> |是| FinishEarly["emit finished(0,0,[])"] --> End(["结束"])
Empty --> |否| LoopStart["i = 0"]
LoopStart --> CheckCancel{"m_cancelled ?"}
CheckCancel --> |是| CancelLog["记录取消日志"] --> EmitFinish["emit finished(ok,fail,failures)"] --> End
CheckCancel --> |否| NextFile["取 inputPath / fileName"]
NextFile --> EmitProgress["emit progress(i+1,total,fileName)"]
EmitProgress --> OutPath["计算 outputPath"]
OutPath --> Overwrite{"overwriteExisting=false 且输出存在?"}
Overwrite --> |是| FailOne["failCount++<br/>记录失败<br/>emit fileFinished(fileName,'output already exists')"] --> Continue
Overwrite --> |否| EnsureDir["确保父目录存在"]
EnsureDir --> Convert["convertOne(category,input,output)"]
Convert --> Result{"error 是否为空?"}
Result --> |是| OkOne["okCount++"] --> EmitOk["emit fileFinished(fileName,'')"] --> Continue
Result --> |否| FailOne2["failCount++<br/>记录失败<br/>emit fileFinished(fileName,error)"] --> Continue
Continue --> Inc["i++"] --> More{"i < total ?"}
More --> |是| LoopStart
More --> |否| Done["记录完成日志<br/>emit finished(okCount,failCount,failures)"] --> End
```

**图表来源** 
- [ConvertWorker.cpp:44-104](file://src/converter/ConvertWorker.cpp#L44-L104)

**章节来源**
- [ConvertWorker.h:21-47](file://src/converter/ConvertWorker.h#L21-L47)
- [ConvertWorker.cpp:18-21](file://src/converter/ConvertWorker.cpp#L18-L21)
- [ConvertWorker.cpp:44-104](file://src/converter/ConvertWorker.cpp#L44-L104)

### 任务优先级与并发控制
- 优先级：当前实现没有显式的优先级队列，任务按 ConvertTask.files 的顺序依次执行。
- 并发控制：run() 为串行循环，未使用线程池或并发原语；cancel() 通过原子布尔变量实现线程安全的“请求取消”，但不会中断正在进行的 I/O 或第三方库调用。
- 资源分配：未进行显式资源配额或限流；GDAL 仅在需要时确保注册。

**章节来源**
- [ConvertWorker.cpp:44-104](file://src/converter/ConvertWorker.cpp#L44-L104)
- [ConvertWorker.h:32-33](file://src/converter/ConvertWorker.h#L32-L33)

### 多线程环境下的任务调度
- 调度方式：ConvertWorker 继承自 QObject，典型用法是 moveToThread 后由线程的事件循环触发 run() 槽。主线程仅接收信号，避免阻塞 UI。
- 线程安全：m_cancelled 使用 std::atomic<bool>，可在任意线程设置；run() 在每次迭代前读取该标记。
- 负载均衡：由于串行执行，不存在负载分配问题；若需并行，应引入线程池与任务队列（当前代码未实现）。

**章节来源**
- [ConvertWorker.h:21-33](file://src/converter/ConvertWorker.h#L21-L33)
- [ConvertWorker.cpp:44-104](file://src/converter/ConvertWorker.cpp#L44-L104)

### 错误处理机制
- 单文件错误：convertOne 调用具体转换器，若返回非空错误字符串，则计入 failCount 并加入 failures 列表，同时 emit fileFinished(fileName, error)。
- 覆盖冲突：当 overwriteExisting=false 且输出已存在时，直接视为失败，记录提示并跳过转换。
- 取消：cancel() 置位 m_cancelled，run() 在下一轮循环开始时检测并提前结束，发出最终 finished 信号。
- 回滚：当前实现未对已生成的输出做自动回滚；如需回滚，应在上层捕获失败并删除已生成文件。
- 状态同步：通过 progress、fileFinished、finished 三个信号将中间状态与最终结果同步到 UI 线程。

```mermaid
flowchart TD
A["convertOne(...)"] --> B{"category 匹配?"}
B --> |Model| M["ModelConverter.convertFile(...)"]
B --> |Image| I["ImageConverter.convertFile(...)"]
B --> |Raster| R["ensureGdalRegistered()<br/>RasterConverter.convertFile(...)"]
B --> |Vector| V["ensureGdalRegistered()<br/>VectorConverter.convertFile(...)"]
B --> |Unknown| E["返回 'Unsupported file category'"]
M --> C["返回空串=成功, 否则失败原因"]
I --> C
R --> C
V --> C
E --> C
```

**图表来源** 
- [ConvertWorker.cpp:23-42](file://src/converter/ConvertWorker.cpp#L23-L42)

**章节来源**
- [ConvertWorker.cpp:23-42](file://src/converter/ConvertWorker.cpp#L23-L42)
- [ConvertWorker.cpp:77-99](file://src/converter/ConvertWorker.cpp#L77-L99)

### 性能监控功能
- 进度跟踪：progress(current,total,fileName) 每处理一个文件发送一次，可用于更新 UI 进度条。
- 耗时统计：当前未内置耗时统计；可在外部封装 run() 前后计时，或使用 Logger 记录关键节点时间戳。
- 资源使用：未暴露内存/CPU 指标；可通过外部监控手段采集。

**章节来源**
- [ConvertWorker.cpp:59-60](file://src/converter/ConvertWorker.cpp#L59-L60)
- [ConvertWorker.cpp:73-73](file://src/converter/ConvertWorker.cpp#L73-L73)
- [ConvertWorker.cpp:102-103](file://src/converter/ConvertWorker.cpp#L102-L103)

### 使用示例与最佳实践
- 创建工作线程：将 ConvertWorker 实例 moveToThread 到独立 QThread，并在该线程的事件循环中触发 run()。
- 提交任务：构造 ConvertTask，设置 files、outputFormat、outputDir、category、overwriteExisting，通过信号槽调用 run(task)。
- 监听结果：连接 progress、fileFinished、finished 信号，更新 UI 并收集失败项。
- 取消任务：在需要时调用 cancel()，注意它会在下一次循环检查点生效。
- 异步结果处理：所有回调均在 ConvertWorker 所在线程发出，Qt 默认跨线程信号槽会将其投递到接收者线程（通常是 UI 线程），因此可直接更新界面。

[本节为概念性指导，不直接分析具体源码]

## 依赖关系分析
ConvertWorker 依赖以下模块：
- FormatRegistry：提供 FileCategory 枚举及类别判定方法，决定转换分派。
- 具体转换器：ImageConverter、ModelConverter、RasterConverter、VectorConverter 提供静态 convertFile 接口。
- PathUtils：用于计算输出路径并确保父目录存在。
- Logger：记录开始、取消、失败等信息。
- GDAL 初始化：栅格/矢量转换前确保 GDAL 已注册。

```mermaid
classDiagram
class ConvertWorker {
+run(task)
+cancel()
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
class FormatRegistry {
+categoryOf(path) FileCategory
+isSupported(path) bool
+importExtensions(cat) QStringList
+allExtensions() QStringList
}
class ImageConverter {
+convertFile(input,format,output) QString
}
class ModelConverter {
+convertFile(input,format,output) QString
}
class RasterConverter {
+convertFile(input,format,output) QString
}
class VectorConverter {
+convertFile(input,format,output) QString
}
ConvertWorker --> ConvertTask : "使用"
ConvertWorker --> FormatRegistry : "类别判定"
ConvertWorker --> ImageConverter : "分派"
ConvertWorker --> ModelConverter : "分派"
ConvertWorker --> RasterConverter : "分派"
ConvertWorker --> VectorConverter : "分派"
```

**图表来源** 
- [ConvertWorker.h:11-47](file://src/converter/ConvertWorker.h#L11-L47)
- [ConvertWorker.cpp:23-42](file://src/converter/ConvertWorker.cpp#L23-L42)
- [FormatRegistry.h:7-41](file://src/core/FormatRegistry.h#L7-L41)
- [ImageConverter.h:1-22](file://src/converter/ImageConverter.h#L1-L22)
- [ModelConverter.h:1-45](file://src/converter/ModelConverter.h#L1-L45)
- [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)
- [VectorConverter.h:1-30](file://src/converter/VectorConverter.h#L1-L30)

**章节来源**
- [ConvertWorker.h:11-47](file://src/converter/ConvertWorker.h#L11-L47)
- [ConvertWorker.cpp:23-42](file://src/converter/ConvertWorker.cpp#L23-L42)
- [FormatRegistry.h:7-41](file://src/core/FormatRegistry.h#L7-L41)

## 性能考量
- 串行执行：run() 内为简单 for 循环，适合中小规模批量任务；大规模任务建议在上层引入线程池与任务队列以提升吞吐。
- I/O 密集：文件读写与第三方库调用可能成为瓶颈；可考虑分批处理与背压策略。
- 取消粒度：cancel() 在循环边界检查，无法中断正在执行的 I/O；对于长耗时操作，可在具体转换器内部增加取消点。
- 日志开销：频繁日志会影响性能，建议在高频路径减少日志或采用采样策略。

[本节为通用指导，不直接分析具体源码]

## 故障排查指南
- 输出已存在：当 overwriteExisting=false 且输出文件已存在时，会直接失败并提示“output already exists”。请确认覆盖策略或清理旧输出。
- 不支持的类别：若 task.category 为 Unknown，convertOne 返回“Unsupported file category”。请确保正确设置 FileCategory。
- 取消无效：cancel() 只在循环检查点生效，若某次转换耗时较长，需等待其完成后才会退出。请在 UI 上提示用户“正在取消，请稍候”。
- GDAL 未注册：栅格/矢量转换前会调用 ensureGdalRegistered()，若初始化失败，后续转换可能报错。请检查 GDAL 环境与插件加载。
- 失败汇总：finished 信号携带 okCount、failCount 与 failures 列表，可在 UI 中展示失败明细以便定位问题。

**章节来源**
- [ConvertWorker.cpp:77-83](file://src/converter/ConvertWorker.cpp#L77-L83)
- [ConvertWorker.cpp:27-41](file://src/converter/ConvertWorker.cpp#L27-L41)
- [ConvertWorker.cpp:62-68](file://src/converter/ConvertWorker.cpp#L62-L68)
- [ConvertWorker.cpp:102-103](file://src/converter/ConvertWorker.cpp#L102-L103)

## 结论
ConvertWorker 提供了简洁可靠的批量转换编排能力，通过值语义的任务描述、原子取消标记与 Qt 信号槽机制，实现了线程安全与 UI 响应性。当前实现为串行执行，未包含优先级队列、线程池与自动回滚；如需更高吞吐与更细粒度的控制，可在上层扩展任务队列、并发调度与失败重试策略。

[本节为总结性内容，不直接分析具体源码]

## 附录
- 关键 API 路径参考：
  - 任务结构与工作者定义：[ConvertWorker.h:11-47](file://src/converter/ConvertWorker.h#L11-L47)
  - 批量转换主循环与回调：[ConvertWorker.cpp:44-104](file://src/converter/ConvertWorker.cpp#L44-L104)
  - 类别分派与转换器调用：[ConvertWorker.cpp:23-42](file://src/converter/ConvertWorker.cpp#L23-L42)
  - 文件格式与类别定义：[FormatRegistry.h:7-41](file://src/core/FormatRegistry.h#L7-L41)
  - 各转换器接口：
    - [ImageConverter.h:1-22](file://src/converter/ImageConverter.h#L1-L22)
    - [ModelConverter.h:1-45](file://src/converter/ModelConverter.h#L1-L45)
    - [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)
    - [VectorConverter.h:1-30](file://src/converter/VectorConverter.h#L1-L30)