# 异步模型加载器 (AsyncModelLoader)

<cite>
**本文引用的文件**   
- [AsyncModelLoader.h](file://src/loader/AsyncModelLoader.h)
- [AsyncModelLoader.cpp](file://src/loader/AsyncModelLoader.cpp)
- [ModelLoader.h](file://src/loader/ModelLoader.h)
- [ModelLoader.cpp](file://src/loader/ModelLoader.cpp)
- [MainWindowNav.cpp](file://src/ui/MainWindowNav.cpp)
- [MainWindow.cpp](file://src/ui/MainWindow.cpp)
- [tst_loader.cpp](file://tests/tst_loader.cpp)
</cite>

## 目录

1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与调优](#性能与调优)
8. [故障排查](#故障排查)
9. [结论](#结论)

## 简介

`AsyncModelLoader` 是一个线程安全的异步模型加载器，用于把耗时的 `osgDB` / `Assimp` 解析过程从主线程移出到独立工作线程执行。它通过任务队列串行调度、信号槽跨线程通信、原子状态标志和互斥锁保护共享数据，确保界面在加载大模型时不会“假死”，同时避免第三方库的线程安全问题。

该组件对外暴露简洁的请求接口：调用方只需传入文件路径即可排队加载；内部负责线程生命周期管理、取消、结果回传与忙闲状态同步。

## 项目结构

本模块位于 `src/loader`，与 UI 层通过信号槽解耦。UI 层持有 `AsyncModelLoader` 实例并连接其信号以更新状态栏、处理结果或响应取消。

```mermaid
graph TB
subgraph "UI 层"
MainWindow["MainWindow<br/>创建并持有 AsyncModelLoader"]
Nav["MainWindowNav<br/>连接信号槽"]
end
subgraph "加载层"
AsyncLoader["AsyncModelLoader<br/>线程调度/队列/状态"]
Loader["ModelLoader<br/>实际解析 osgDB/Assimp"]
end
subgraph "底层库"
OSG["osgDB"]
Assimp["Assimp"]
end
MainWindow --> AsyncLoader
Nav --> AsyncLoader
AsyncLoader --> Loader
Loader --> OSG
Loader --> Assimp
```

**图表来源**
- [MainWindow.cpp:188-212](file://src/ui/MainWindow.cpp#L188-L212)
- [MainWindowNav.cpp:273-285](file://src/ui/MainWindowNav.cpp#L273-L285)
- [AsyncModelLoader.cpp:9-26](file://src/loader/AsyncModelLoader.cpp#L9-L26)
- [ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)

**章节来源**
- [MainWindow.cpp:188-212](file://src/ui/MainWindow.cpp#L188-L212)
- [MainWindowNav.cpp:273-285](file://src/ui/MainWindowNav.cpp#L273-L285)

## 核心组件

- `AsyncModelLoader`：封装线程、队列、状态与信号槽，提供 `requestLoad`、`cancel`、`isBusy`、`currentPath` 等接口。
- `ModelLoader`：实际加载逻辑，优先使用 `osgDB`，失败回退 `Assimp`，返回值语义的 `ModelLoadResult`。
- `ModelLoadResult`：包含节点、统计信息、文件路径与错误信息，可安全跨线程传递。

关键设计要点：

- 所有请求在同一后台线程串行执行，避免 `osgDB` 插件注册等非线程安全行为。
- 通过 `QThread::started` 启动队列处理，`QThread::finished` 延迟销毁 `ModelLoader`。
- 使用 `QMutex` 保护队列与忙闲状态，使用 `std::atomic<bool>` 表达取消与关闭标志。
- 信号槽自动将回调排入接收者线程（通常是主线程），实现线程间安全通信。

**章节来源**
- [AsyncModelLoader.h:16-55](file://src/loader/AsyncModelLoader.h#L16-L55)
- [AsyncModelLoader.cpp:9-26](file://src/loader/AsyncModelLoader.cpp#L9-L26)
- [ModelLoader.h:34-43](file://src/loader/ModelLoader.h#L34-L43)
- [ModelLoader.h:49-82](file://src/loader/ModelLoader.h#L49-L82)

## 架构总览

下图展示从 UI 发起加载到结果返回的完整时序，包括线程切换、队列处理与信号回传。

```mermaid
sequenceDiagram
participant UI as "主线程/UI"
participant AL as "AsyncModelLoader"
participant WT as "工作线程"
participant ML as "ModelLoader"
participant DB as "osgDB/Assimp"
UI->>AL : requestLoad(filePath)
AL->>AL : 加锁检查重复/合并
AL->>AL : 加入队列
AL->>AL : invokeMethod(processQueue, QueuedConnection)
Note over AL,WT : 切换到工作线程执行 processQueue
WT->>AL : processQueue()
AL->>AL : 取队首路径，设置 activePath/busy
AL-->>UI : emit loadStarted(path)
AL->>ML : loadResult(path)
ML->>DB : 读取/转换模型
DB-->>ML : Node/Scene
ML-->>AL : ModelLoadResult
alt 已取消或正在关闭
AL-->>UI : emit loadCancelled()
else 正常完成
AL-->>UI : emit loadResultReady(result)
end
AL->>AL : 更新 busy/activePath
AL-->>UI : emit busyChanged(isBusy())
```

**图表来源**
- [AsyncModelLoader.cpp:70-88](file://src/loader/AsyncModelLoader.cpp#L70-L88)
- [AsyncModelLoader.cpp:103-160](file://src/loader/AsyncModelLoader.cpp#L103-L160)
- [ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)

## 详细组件分析

### 线程与生命周期管理

- 构造时创建 `QThread` 并以 `this` 为父对象，保证析构顺序正确。
- `ModelLoader` 通过 `moveToThread` 迁移到工作线程，确保所有加载操作在工作线程执行。
- 连接 `QThread::started` 启动队列处理，`QThread::finished` 延迟销毁 `ModelLoader`。
- 析构时设置关闭标志、清空队列、`quit()` 等待线程退出；若超时则分离线程以避免强杀导致的崩溃风险。

```mermaid
flowchart TD
Start(["构造"]) --> CreateThread["创建 QThread(this)"]
CreateThread --> MoveLoader["new ModelLoader + moveToThread"]
MoveLoader --> ConnectSignals["连接 started/finished"]
ConnectSignals --> StartThread["m_thread->start()"]
StartThread --> Ready(["就绪"])
Ready --> Request["requestLoad(filePath)"]
Request --> Enqueue{"是否重复/活跃?"}
Enqueue --> |是| Ignore["忽略请求"]
Enqueue --> |否| AddQueue["加入队列"]
AddQueue --> Kick["invokeMethod(processQueue)"]
Kick --> Process["processQueue() 工作线程"]
Process --> Load["ModelLoader.loadResult()"]
Load --> Result{"取消/关闭?"}
Result --> |是| Cancel["emit loadCancelled()"]
Result --> |否| Emit["emit loadResultReady()"]
Emit --> Busy["setBusy()/busyChanged()"]
Cancel --> Busy
Busy --> Next{"队列非空?"}
Next --> |是| Process
Next --> |否| End(["空闲"])
```

**图表来源**
- [AsyncModelLoader.cpp:9-26](file://src/loader/AsyncModelLoader.cpp#L9-L26)
- [AsyncModelLoader.cpp:70-88](file://src/loader/AsyncModelLoader.cpp#L70-L88)
- [AsyncModelLoader.cpp:103-160](file://src/loader/AsyncModelLoader.cpp#L103-L160)

**章节来源**
- [AsyncModelLoader.cpp:9-26](file://src/loader/AsyncModelLoader.cpp#L9-L26)
- [AsyncModelLoader.cpp:28-54](file://src/loader/AsyncModelLoader.cpp#L28-L54)

### 任务队列与并发控制

- 使用 `QStringList m_queue` 保存待加载路径。
- `QMutex m_mutex` 保护队列、`m_activePath`、`m_busy` 的读写。
- `std::atomic<bool> m_cancelRequested` 与 `m_shuttingDown` 表示取消与关闭状态，无需加锁即可跨线程读取。
- `requestLoad` 会跳过当前活跃路径与队列中已有路径，避免重复加载；首次入队时通过 `Qt::QueuedConnection` 触发 `processQueue`。
- `processQueue` 在工作线程内循环取出路径，设置 `activePath` 与 `busy`，完成后清理并判断是否继续。

```mermaid
classDiagram
class AsyncModelLoader {
-QThread* m_thread
-ModelLoader* m_loader
-QMutex m_mutex
-QStringList m_queue
-QString m_activePath
-bool m_busy
-atomic<bool> m_cancelRequested
-atomic<bool> m_shuttingDown
+requestLoad(filePath)
+cancel()
+isBusy() bool
+currentPath() QString
-processQueue()
-setBusy(busy)
}
class ModelLoader {
+loadResult(filePath) ModelLoadResult
+loadFile(filePath) Node*
+getModelInfo() ModelInfo
+getSupportedFormats() QStringList
+getSupportedFormatsFilter() QStringList
+isOSGFormat(ext) bool
+isAssimpFormat(ext) bool
-loadWithOSG(filePath) Node*
-loadWithAssimp(filePath) Node*
-calculateModelInfo(node, filePath, loaderUsed) void
-countGeometry(node, ...) void
}
AsyncModelLoader --> ModelLoader : "在工作线程调用"
```

**图表来源**
- [AsyncModelLoader.h:16-55](file://src/loader/AsyncModelLoader.h#L16-L55)
- [ModelLoader.h:49-82](file://src/loader/ModelLoader.h#L49-L82)

**章节来源**
- [AsyncModelLoader.cpp:70-88](file://src/loader/AsyncModelLoader.cpp#L70-L88)
- [AsyncModelLoader.cpp:103-160](file://src/loader/AsyncModelLoader.cpp#L103-L160)

### 信号槽机制与主线程通信

- `loadStarted(const QString&)`：开始加载某路径时发出，UI 可用于显示状态栏提示。
- `loadResultReady(const ModelLoadResult&)`：加载成功或失败的结果，UI 负责渲染或提示错误。
- `loadCancelled()`：用户取消或关闭时发出，UI 需重置加载状态与批次计数。
- `busyChanged(bool)`：忙闲状态变化，UI 可据此禁用按钮或显示进度。

由于信号槽默认按连接类型排队，即使从工作线程发出，接收者（通常为主线程）也会在主线程执行回调，从而避免直接访问 UI 资源。

```mermaid
sequenceDiagram
participant AL as "AsyncModelLoader(工作线程)"
participant UI as "MainWindow(主线程)"
AL-->>UI : loadStarted(path)
AL-->>UI : loadResultReady(result)
AL-->>UI : loadCancelled()
AL-->>UI : busyChanged(true/false)
```

**图表来源**
- [AsyncModelLoader.cpp:131-151](file://src/loader/AsyncModelLoader.cpp#L131-L151)
- [AsyncModelLoader.cpp:162-166](file://src/loader/AsyncModelLoader.cpp#L162-L166)
- [MainWindowNav.cpp:273-285](file://src/ui/MainWindowNav.cpp#L273-L285)

**章节来源**
- [AsyncModelLoader.h:34-38](file://src/loader/AsyncModelLoader.h#L34-L38)
- [MainWindowNav.cpp:273-285](file://src/ui/MainWindowNav.cpp#L273-L285)

### 内存管理与资源释放策略

- `ModelLoadResult` 采用值语义，包含 `osg::ref_ptr<osg::Node>`，通过引用计数自动管理节点生命周期。
- `ModelLoader::loadResult` 在失败或检测到致命 OSG 问题时显式 `unref` 释放节点，避免泄漏。
- `AsyncModelLoader` 析构时等待工作线程退出；若超时则分离线程，避免强杀导致第三方库处于分配/IO 中间而崩溃。
- `ModelLoader` 通过 `moveToThread` 迁移到工作线程，由 `QThread::finished` 信号延迟销毁，确保无残留任务。

```mermaid
flowchart TD
LoadStart["开始加载"] --> TryOSG["尝试 osgDB"]
TryOSG --> SuccessOSG{"成功?"}
SuccessOSG --> |是| CalcInfo["计算统计信息"]
SuccessOSG --> |否| TryAssimp["尝试 Assimp"]
TryAssimp --> SuccessAssimp{"成功?"}
SuccessAssimp --> |是| CalcInfo
SuccessAssimp --> |否| FinalTry["再次尝试 osgDB"]
FinalTry --> FinalSuccess{"成功?"}
FinalSuccess --> |是| CalcInfo
FinalSuccess --> |否| Fail["记录错误/返回空节点"]
CalcInfo --> Return["返回 ModelLoadResult"]
Fail --> Release["必要时 unref 释放节点"]
Release --> Return
```

**图表来源**
- [ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)
- [AsyncModelLoader.cpp:28-54](file://src/loader/AsyncModelLoader.cpp#L28-L54)

**章节来源**
- [ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)
- [AsyncModelLoader.cpp:28-54](file://src/loader/AsyncModelLoader.cpp#L28-L54)

### 错误处理、超时控制与取消操作

- 错误处理：`ModelLoader::loadResult` 对文件不存在、格式不支持、OSG 致命问题等情况设置 `error` 字段并返回空节点；UI 可通过 `isValid()` 判断。
- 超时控制：析构时 `wait(15000)` 等待线程退出；若仍在解析则分离线程，避免阻塞进程退出。
- 取消操作：`cancel()` 清空队列并置位 `m_cancelRequested`；`processQueue` 在每次加载后检查取消标志，丢弃结果并发送 `loadCancelled`。

```mermaid
flowchart TD
Cancel["用户调用 cancel()"] --> ClearQueue["清空队列"]
ClearQueue --> SetFlag["设置 m_cancelRequested = true"]
SetFlag --> CheckBusy{"是否忙碌?"}
CheckBusy --> |是| Log["记录日志"]
CheckBusy --> |否| End(["结束"])
Log --> End
ProcessLoop["processQueue 循环"] --> Load["ModelLoader.loadResult()"]
Load --> CheckCancel{"取消/关闭?"}
CheckCancel --> |是| Discard["丢弃结果/emit loadCancelled()"]
CheckCancel --> |否| EmitResult["emit loadResultReady()"]
Discard --> UpdateBusy["更新 busy/activePath"]
EmitResult --> UpdateBusy
UpdateBusy --> Continue{"队列非空?"}
Continue --> |是| ProcessLoop
Continue --> |否| Idle(["空闲"])
```

**图表来源**
- [AsyncModelLoader.cpp:90-101](file://src/loader/AsyncModelLoader.cpp#L90-L101)
- [AsyncModelLoader.cpp:135-151](file://src/loader/AsyncModelLoader.cpp#L135-L151)
- [ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)

**章节来源**
- [AsyncModelLoader.cpp:90-101](file://src/loader/AsyncModelLoader.cpp#L90-L101)
- [AsyncModelLoader.cpp:135-151](file://src/loader/AsyncModelLoader.cpp#L135-L151)
- [ModelLoader.cpp:95-166](file://src/loader/ModelLoader.cpp#L95-L166)

## 依赖关系分析

- `AsyncModelLoader` 依赖 `QThread`、`QMutex`、`QObject`、`QStringList` 与 `std::atomic`。
- 通过 `ModelLoader` 间接依赖 `osgDB`、`Assimp`、`FormatRegistry`、`Logger`、`PathUtils`。
- UI 层通过信号槽与 `AsyncModelLoader` 解耦，不直接访问线程或加载细节。

```mermaid
graph LR
Async["AsyncModelLoader"] --> Qt["Qt 基础(QThread/QMutex/QObject)"]
Async --> Model["ModelLoader"]
Model --> OSG["osgDB"]
Model --> AI["Assimp"]
Model --> FR["FormatRegistry"]
Model --> LG["Logger"]
Model --> PU["PathUtils"]
UI["MainWindow/MainWindowNav"] --> Async
```

**图表来源**
- [AsyncModelLoader.h:3-9](file://src/loader/AsyncModelLoader.h#L3-L9)
- [ModelLoader.cpp:1-25](file://src/loader/ModelLoader.cpp#L1-L25)
- [MainWindow.cpp:188-212](file://src/ui/MainWindow.cpp#L188-L212)
- [MainWindowNav.cpp:273-285](file://src/ui/MainWindowNav.cpp#L273-L285)

**章节来源**
- [AsyncModelLoader.h:3-9](file://src/loader/AsyncModelLoader.h#L3-L9)
- [ModelLoader.cpp:1-25](file://src/loader/ModelLoader.cpp#L1-L25)

## 性能与调优

- 串行化加载：同一后台线程串行执行，避免 `osgDB` 插件注册的线程安全问题，降低竞争开销。
- 去重合并：相同路径的连续请求被合并，减少重复 I/O 与解析。
- 值语义结果：`ModelLoadResult` 通过 `osg::ref_ptr` 管理节点，避免裸指针所有权混乱。
- 非 ASCII 路径处理：必要时复制到临时 ASCII 目录，规避第三方库路径兼容性问题。
- 建议：
  - 对于超大模型，可在 UI 层限制并发请求数量，避免队列过长。
  - 结合 `busyChanged` 与 `currentPath` 提供用户可见的进度反馈。
  - 合理设置析构等待时间，平衡用户体验与资源释放。

[本节为通用指导，不直接分析具体文件]

## 故障排查

- 界面卡死：确认 `requestLoad` 未在主线程阻塞；检查 `processQueue` 是否正确切换到工作线程。
- 结果未到达：检查 `loadResultReady` 是否被连接；确认 `ModelLoadResult.error` 是否为空。
- 取消无效：确认 `cancel()` 在加载过程中调用；检查 `m_cancelRequested` 是否在 `processQueue` 中被读取。
- 线程泄漏：确认析构路径上 `quit()` 与 `wait()` 被调用；若超时，线程会被分离，避免强杀。
- 测试用例：参考 `asyncLoader` 测试，验证信号触发与结果有效性。

**章节来源**
- [AsyncModelLoader.cpp:28-54](file://src/loader/AsyncModelLoader.cpp#L28-L54)
- [AsyncModelLoader.cpp:103-160](file://src/loader/AsyncModelLoader.cpp#L103-L160)
- [tst_loader.cpp:31-40](file://tests/tst_loader.cpp#L31-L40)

## 结论

`AsyncModelLoader` 通过线程隔离、队列串行、信号槽通信与原子状态标志，实现了安全高效的异步模型加载。它在避免界面卡顿的同时，妥善处理了错误、取消与资源释放，适合在大模型场景下提升用户体验。配合 UI 层的信号连接与状态反馈，可提供完整的异步加载体验。

[本节为总结性内容，不直接分析具体文件]