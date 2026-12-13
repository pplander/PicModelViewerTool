# 图片转换器 (ImageConverter)

<cite>
**本文引用的文件**   
- [src/converter/ImageConverter.h](file://src/converter/ImageConverter.h)
- [src/converter/ImageConverter.cpp](file://src/converter/ImageConverter.cpp)
- [src/core/FormatRegistry.h](file://src/core/FormatRegistry.h)
- [src/core/FormatRegistry.cpp](file://src/core/FormatRegistry.cpp)
- [src/converter/ConvertWorker.h](file://src/converter/ConvertWorker.h)
- [src/converter/ConvertWorker.cpp](file://src/converter/ConvertWorker.cpp)
- [src/ui/BatchConvertDialog.h](file://src/ui/BatchConvertDialog.h)
- [src/ui/BatchConvertDialog.cpp](file://src/ui/BatchConvertDialog.cpp)
</cite>

## 目录

1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与优化](#性能与优化)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：使用示例](#附录使用示例)

## 简介

本技术文档围绕 `ImageConverter` 图片转换器展开，系统说明其在应用中的职责、支持的图像格式、批量转换流程、错误恢复策略以及可扩展点。该组件基于 Qt 的 `QImageReader` 与 `QImageWriter` 实现无状态、线程安全的图片格式转换，并通过统一的格式注册表与批量任务工作器协同工作，为模型查看器提供稳定可靠的图片处理能力。

## 项目结构

与图片转换直接相关的代码分布在以下模块：

- 转换器层：`ImageConverter`、`RasterConverter`、`ModelConverter`、`VectorConverter`
- 格式注册中心：`FormatRegistry`
- 批量任务执行：`ConvertWorker`
- 用户界面：`BatchConvertDialog`

```mermaid
graph TB
UI["批量转换对话框<br/>BatchConvertDialog"] --> Worker["批量任务工作器<br/>ConvertWorker"]
Worker --> ImageConv["图片转换器<br/>ImageConverter"]
Worker --> RasterConv["栅格转换器<br/>RasterConverter"]
Worker --> ModelConv["模型转换器<br/>ModelConverter"]
Worker --> VectorConv["矢量转换器<br/>VectorConverter"]
ImageConv --> FormatReg["格式注册表<br/>FormatRegistry"]
RasterConv --> GDAL["GDAL 驱动"]
ImageConv --> QtIO["Qt 图像读写<br/>QImageReader / QImageWriter"]
```

**图表来源**
- [src/ui/BatchConvertDialog.cpp:287-300](file://src/ui/BatchConvertDialog.cpp#L287-L300)
- [src/converter/ConvertWorker.cpp:23-42](file://src/converter/ConvertWorker.cpp#L23-L42)
- [src/converter/ImageConverter.cpp:33-47](file://src/converter/ImageConverter.cpp#L33-L47)
- [src/core/FormatRegistry.cpp:266-273](file://src/core/FormatRegistry.cpp#L266-L273)

**章节来源**
- [src/converter/ImageConverter.h:1-22](file://src/converter/ImageConverter.h#L1-L22)
- [src/converter/ImageConverter.cpp:1-90](file://src/converter/ImageConverter.cpp#L1-L90)
- [src/core/FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [src/core/FormatRegistry.cpp:1-307](file://src/core/FormatRegistry.cpp#L1-L307)
- [src/converter/ConvertWorker.h:1-48](file://src/converter/ConvertWorker.h#L1-L48)
- [src/converter/ConvertWorker.cpp:1-105](file://src/converter/ConvertWorker.cpp#L1-L105)
- [src/ui/BatchConvertDialog.h:1-120](file://src/ui/BatchConvertDialog.h#L1-L120)
- [src/ui/BatchConvertDialog.cpp:1-519](file://src/ui/BatchConvertDialog.cpp#L1-L519)

## 核心组件

### ImageConverter

`ImageConverter` 是图片格式转换的核心静态类，负责：

- 查询运行时可用的导出格式
- 生成导入对话框过滤器
- 执行单张图片的文件级转换

其设计强调无状态与线程安全，所有方法均为静态，可直接在工作线程调用。

**章节来源**
- [src/converter/ImageConverter.h:1-22](file://src/converter/ImageConverter.h#L1-L22)
- [src/converter/ImageConverter.cpp:1-90](file://src/converter/ImageConverter.cpp#L1-L90)

### FormatRegistry

`FormatRegistry` 是全应用唯一的格式知识来源，集中管理扩展名、类别、加载器与导出能力。它决定打开对话框过滤器、拖放分发、批量转换输入过滤等行为，避免扩展名列表散落多处。

**章节来源**
- [src/core/FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [src/core/FormatRegistry.cpp:1-307](file://src/core/FormatRegistry.cpp#L1-L307)

### ConvertWorker

`ConvertWorker` 在工作线程中串行执行批量转换任务，通过信号回报进度、完成结果与失败详情，并支持随时取消。它将任务按文件类别分发给对应的转换器。

**章节来源**
- [src/converter/ConvertWorker.h:1-48](file://src/converter/ConvertWorker.h#L1-L48)
- [src/converter/ConvertWorker.cpp:1-105](file://src/converter/ConvertWorker.cpp#L1-L105)

### BatchConvertDialog

`BatchConvertDialog` 提供图形化批量转换入口，包含源文件选择、输出格式选择、输出目录设置、进度显示与取消控制。它为模型、图片、矢量、栅格四类数据分别维护独立的转换面板。

**章节来源**
- [src/ui/BatchConvertDialog.h:1-120](file://src/ui/BatchConvertDialog.h#L1-L120)
- [src/ui/BatchConvertDialog.cpp:1-519](file://src/ui/BatchConvertDialog.cpp#L1-L519)

## 架构总览

下图展示从用户操作到实际转换执行的完整调用链。UI 层收集任务后创建 `ConvertTask`，由 `ConvertWorker` 在工作线程中串行处理；针对图片类别，最终调用 `ImageConverter::convertFile` 完成读取与写入。

```mermaid
sequenceDiagram
participant User as "用户"
participant Dialog as "批量转换对话框<br/>BatchConvertDialog"
participant Worker as "批量任务工作器<br/>ConvertWorker"
participant Registry as "格式注册表<br/>FormatRegistry"
participant Converter as "图片转换器<br/>ImageConverter"
participant Qt as "Qt 图像读写<br/>QImageReader / QImageWriter"
User->>Dialog : "选择图片文件、目标格式、输出目录"
Dialog->>Dialog : "构建 ConvertTask"
Dialog->>Worker : "run(task)"
Worker->>Registry : "获取图片导出格式"
Registry-->>Worker : "候选格式列表"
Worker->>Converter : "convertFile(input, format, output)"
Converter->>Qt : "reader.read()"
Qt-->>Converter : "QImage"
Converter->>Qt : "writer.write(image)"
Qt-->>Converter : "成功或错误信息"
Converter-->>Worker : "空字符串表示成功"
Worker-->>Dialog : "progress / fileFinished / finished"
Dialog-->>User : "进度与结果提示"
```

**图表来源**
- [src/ui/BatchConvertDialog.cpp:364-408](file://src/ui/BatchConvertDialog.cpp#L364-L408)
- [src/converter/ConvertWorker.cpp:44-104](file://src/converter/ConvertWorker.cpp#L44-L104)
- [src/converter/ImageConverter.cpp:68-89](file://src/converter/ImageConverter.cpp#L68-L89)
- [src/core/FormatRegistry.cpp:266-273](file://src/core/FormatRegistry.cpp#L266-L273)

## 详细组件分析

### 图片格式支持与兼容性检查

`ImageConverter` 的导出格式来源于两个层面的交集：

1. 运行时 Qt 插件提供的 `QImageWriter::supportedImageFormats()`
2. 编译期在 `FormatRegistry` 中声明的图片导出候选格式

这种“编译期候选 + 运行时筛选”的设计确保界面只展示真正可用的格式，避免因缺少插件导致的无效选项。

```mermaid
flowchart TD
Start(["开始"]) --> Runtime["查询运行时支持的图像格式"]
Runtime --> Candidate["读取 FormatRegistry 图片导出候选"]
Candidate --> Intersect{"取交集"}
Intersect --> |有可用格式| ExportList["返回可导出格式列表"]
Intersect --> |无可用格式| Empty["返回空列表"]
ExportList --> End(["结束"])
Empty --> End
```

**图表来源**
- [src/converter/ImageConverter.cpp:33-47](file://src/converter/ImageConverter.cpp#L33-L47)
- [src/core/FormatRegistry.cpp:266-273](file://src/core/FormatRegistry.cpp#L266-L273)

**章节来源**
- [src/converter/ImageConverter.cpp:33-47](file://src/converter/ImageConverter.cpp#L33-L47)
- [src/core/FormatRegistry.cpp:266-273](file://src/core/FormatRegistry.cpp#L266-L273)

### 导入过滤器与格式分类

导入过滤器由 `ImageConverter::getImportFormatsFilter()` 生成，优先列出运行时支持的扩展名，再补充常用格式的分组项，便于用户在对话框中快速筛选。

同时，`FormatRegistry` 将扩展名映射到文件类别，其中图片类别对应 Qt 解码路径。

**章节来源**
- [src/converter/ImageConverter.cpp:49-66](file://src/converter/ImageConverter.cpp#L49-L66)
- [src/core/FormatRegistry.cpp:31-41](file://src/core/FormatRegistry.cpp#L31-L41)
- [src/core/FormatRegistry.cpp:135-148](file://src/core/FormatRegistry.cpp#L135-L148)

### 图片转换流程与错误处理

`ImageConverter::convertFile` 的执行流程如下：

1. 使用 `QImageReader` 读取输入图片，并启用自动变换
2. 若读取失败，返回包含文件名与错误信息的字符串
3. 确保输出目录存在
4. 使用 `QImageWriter` 写入目标格式
5. 若写入失败，返回包含文件名与错误信息的字符串
6. 成功时返回空字符串

```mermaid
flowchart TD
Entry(["convertFile 入口"]) --> Read["QImageReader 读取图片"]
Read --> ReadOK{"读取成功?"}
ReadOK --> |否| ErrRead["返回读取失败原因"]
ReadOK --> |是| EnsureDir["确保输出目录存在"]
EnsureDir --> DirOK{"目录创建成功?"}
DirOK --> |否| ErrDir["返回目录创建失败原因"]
DirOK --> |是| Write["QImageWriter 写入图片"]
Write --> WriteOK{"写入成功?"}
WriteOK --> |否| ErrWrite["返回写入失败原因"]
WriteOK --> |是| Success["返回空字符串表示成功"]
ErrRead --> Exit(["结束"])
ErrDir --> Exit
ErrWrite --> Exit
Success --> Exit
```

**图表来源**
- [src/converter/ImageConverter.cpp:68-89](file://src/converter/ImageConverter.cpp#L68-L89)

**章节来源**
- [src/converter/ImageConverter.cpp:68-89](file://src/converter/ImageConverter.cpp#L68-L89)

### 批量转换的任务队列与并发控制

当前实现采用**单线程串行处理**策略：

- `ConvertWorker::run` 遍历任务文件列表
- 每个文件依次调用对应转换器
- 通过 `m_cancelled` 原子标记支持取消
- 通过信号向 UI 线程汇报进度与结果

虽然未使用多线程并发，但通过将任务放入独立 `QThread`，保证 UI 响应性。

```mermaid
classDiagram
class ConvertTask {
+QStringList files
+QString outputFormat
+QString outputDir
+FileCategory category
+bool overwriteExisting
}
class ConvertWorker {
-atomic~bool~ m_cancelled
+cancel() void
+run(task) void
-convertOne(task, inputPath, outputPath) QString
<<signals>>
+progress(current, total, fileName)
+fileFinished(fileName, error)
+finished(okCount, failCount, failures)
}
class ImageConverter {
+getExportFormats() QStringList
+getImportFormatsFilter() QStringList
+convertFile(inputPath, outputFormat, outputPath) QString
}
ConvertWorker --> ConvertTask : "接收任务"
ConvertWorker --> ImageConverter : "按类别调用"
```

**图表来源**
- [src/converter/ConvertWorker.h:11-48](file://src/converter/ConvertWorker.h#L11-L48)
- [src/converter/ConvertWorker.cpp:23-42](file://src/converter/ConvertWorker.cpp#L23-L42)
- [src/converter/ImageConverter.h:8-21](file://src/converter/ImageConverter.h#L8-L21)

**章节来源**
- [src/converter/ConvertWorker.h:11-48](file://src/converter/ConvertWorker.h#L11-L48)
- [src/converter/ConvertWorker.cpp:44-104](file://src/converter/ConvertWorker.cpp#L44-L104)

### 用户界面与交互流程

`BatchConvertDialog` 为每类数据提供独立的 `ConvertPanel`，支持添加文件、添加目录、移除、清空、选择输出格式与输出目录。启动转换后，对话框创建独立线程与工作器，并在完成后汇总成功与失败数量。

```mermaid
sequenceDiagram
participant Panel as "ConvertPanel"
participant Dialog as "BatchConvertDialog"
participant Thread as "QThread"
participant Worker as "ConvertWorker"
Panel->>Dialog : "inputsChanged"
Dialog->>Dialog : "updateConvertButton"
Dialog->>Dialog : "startConversion"
Dialog->>Thread : "new QThread"
Dialog->>Worker : "moveToThread(thread)"
Dialog->>Thread : "start()"
Thread->>Worker : "run(task)"
Worker-->>Dialog : "progress / fileFinished / finished"
Dialog-->>Panel : "更新按钮与状态"
```

**图表来源**
- [src/ui/BatchConvertDialog.cpp:273-328](file://src/ui/BatchConvertDialog.cpp#L273-L328)
- [src/ui/BatchConvertDialog.cpp:364-408](file://src/ui/BatchConvertDialog.cpp#L364-L408)
- [src/ui/BatchConvertDialog.cpp:420-454](file://src/ui/BatchConvertDialog.cpp#L420-L454)

**章节来源**
- [src/ui/BatchConvertDialog.cpp:273-328](file://src/ui/BatchConvertDialog.cpp#L273-L328)
- [src/ui/BatchConvertDialog.cpp:364-408](file://src/ui/BatchConvertDialog.cpp#L364-L408)
- [src/ui/BatchConvertDialog.cpp:420-454](file://src/ui/BatchConvertDialog.cpp#L420-L454)

## 依赖关系分析

`ImageConverter` 依赖 `FormatRegistry` 获取图片导出候选格式，并通过 Qt 图像读写接口完成实际转换。`ConvertWorker` 作为统一调度者，根据文件类别分派到具体转换器。

```mermaid
graph LR
ImageConverter["ImageConverter"] --> FormatRegistry["FormatRegistry"]
ImageConverter --> QtReader["QImageReader"]
ImageConverter --> QtWriter["QImageWriter"]
ConvertWorker["ConvertWorker"] --> ImageConverter
ConvertWorker --> RasterConverter["RasterConverter"]
ConvertWorker --> ModelConverter["ModelConverter"]
ConvertWorker --> VectorConverter["VectorConverter"]
BatchConvertDialog["BatchConvertDialog"] --> ConvertWorker
```

**图表来源**
- [src/converter/ImageConverter.cpp:1-4](file://src/converter/ImageConverter.cpp#L1-L4)
- [src/converter/ConvertWorker.cpp:1-9](file://src/converter/ConvertWorker.cpp#L1-L9)
- [src/ui/BatchConvertDialog.cpp:1-10](file://src/ui/BatchConvertDialog.cpp#L1-L10)

**章节来源**
- [src/converter/ImageConverter.cpp:1-4](file://src/converter/ImageConverter.cpp#L1-L4)
- [src/converter/ConvertWorker.cpp:1-9](file://src/converter/ConvertWorker.cpp#L1-L9)
- [src/ui/BatchConvertDialog.cpp:1-10](file://src/ui/BatchConvertDialog.cpp#L1-L10)

## 性能与优化

当前实现的性能特征与建议如下：

- **I/O 密集**：图片转换主要受磁盘 I/O 与编解码影响，建议在高吞吐场景下评估并行化策略
- **串行处理**：当前 `ConvertWorker` 串行执行，适合中小规模任务；大规模任务可考虑任务队列与线程池
- **格式校验前置**：通过 `FormatRegistry` 与运行时查询提前过滤不可用格式，减少无效转换
- **目录预创建**：转换前确保输出目录存在，避免重复判断与异常分支
- **内存占用**：`QImage` 全图加载适用于常规尺寸图片，超大分辨率图片需评估分块或流式处理方案

[本节为通用指导，不直接分析具体文件]

## 故障排查指南

常见问题与定位思路：

- **读取失败**：检查输入文件是否损坏、编码是否受支持、路径是否存在
- **写入失败**：检查输出目录权限、目标格式是否被 Qt 插件支持、磁盘空间是否充足
- **格式不可用**：确认 `FormatRegistry` 中的候选格式与运行时 `QImageWriter` 支持集合的交集非空
- **批量任务中断**：检查是否触发了取消标记，查看日志中的失败条目与错误信息
- **UI 无响应**：确认转换任务运行在独立线程，且进度信号正确回传到主线程

**章节来源**
- [src/converter/ImageConverter.cpp:72-89](file://src/converter/ImageConverter.cpp#L72-L89)
- [src/converter/ConvertWorker.cpp:59-103](file://src/converter/ConvertWorker.cpp#L59-L103)
- [src/ui/BatchConvertDialog.cpp:430-454](file://src/ui/BatchConvertDialog.cpp#L430-L454)

## 结论

`ImageConverter` 以简洁、无状态的方式实现了图片格式转换，结合 `FormatRegistry` 的集中式格式管理与 `ConvertWorker` 的批量任务调度，为应用提供了稳定可靠的图片处理能力。当前实现侧重稳定性与易用性，未来可在并发控制、质量参数调节与元数据处理方面进一步扩展。

[本节为总结性内容，不直接分析具体文件]

## 附录：使用示例

以下为典型使用场景的步骤说明（不包含具体代码）：

- **单张图片转换**
  - 调用 `ImageConverter::convertFile`，传入输入路径、目标格式与输出路径
  - 返回值空字符串表示成功，否则为失败原因
  - 参考路径：[src/converter/ImageConverter.cpp:68-89](file://src/converter/ImageConverter.cpp#L68-L89)

- **批量图片转换**
  - 在 `BatchConvertDialog` 的“图片”标签页添加文件或目录
  - 选择输出格式与输出目录
  - 点击“开始转换”，任务由 `ConvertWorker` 在工作线程中串行执行
  - 监听 `progress`、`fileFinished`、`finished` 信号获取进度与结果
  - 参考路径：[src/ui/BatchConvertDialog.cpp:364-408](file://src/ui/BatchConvertDialog.cpp#L364-L408)、[src/converter/ConvertWorker.cpp:44-104](file://src/converter/ConvertWorker.cpp#L44-L104)

- **格式兼容性检查**
  - 使用 `ImageConverter::getExportFormats()` 获取运行时可用的导出格式
  - 使用 `ImageConverter::getImportFormatsFilter()` 生成导入对话框过滤器
  - 参考路径：[src/converter/ImageConverter.cpp:33-66](file://src/converter/ImageConverter.cpp#L33-L66)

- **质量参数与尺寸调整**
  - 当前 `ImageConverter` 未暴露压缩质量与尺寸调整参数
  - 如需支持，可在 `convertFile` 中扩展 `QImageWriter` 的参数设置与 `QImage::scaled` 调用
  - 参考路径：[src/converter/ImageConverter.cpp:68-89](file://src/converter/ImageConverter.cpp#L68-L89)

- **色彩空间与元数据处理**
  - 当前实现未进行显式色彩空间转换或元数据保留/清理
  - 如需支持，可在读取后对 `QImage` 进行色彩空间转换，并在写入前处理元数据
  - 参考路径：[src/converter/ImageConverter.cpp:72-89](file://src/converter/ImageConverter.cpp#L72-L89)