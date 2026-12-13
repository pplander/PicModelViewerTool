# API参考文档

<cite>
**本文档引用的文件**
- [README.md](file://README.md)
- [FormatRegistry.h](file://src/core/FormatRegistry.h)
- [SettingsService.h](file://src/core/SettingsService.h)
- [I18nManager.h](file://src/core/I18nManager.h)
- [Logger.h](file://src/core/Logger.h)
- [OSGWidget.h](file://src/render/OSGWidget.h)
- [PreProcessManager.h](file://src/render/PreProcessManager.h)
- [PostProcessManager.h](file://src/render/PostProcessManager.h)
- [ModelLoader.h](file://src/loader/ModelLoader.h)
- [AsyncModelLoader.h](file://src/loader/AsyncModelLoader.h)
- [GdalRasterLoader.h](file://src/loader/GdalRasterLoader.h)
- [GdalVectorLoader.h](file://src/loader/GdalVectorLoader.h)
- [ModelConverter.h](file://src/converter/ModelConverter.h)
- [ImageConverter.h](file://src/converter/ImageConverter.h)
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
7. [性能注意事项](#性能注意事项)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录](#附录)

## 简介
本 API 参考文档面向 PicModelViewerTool 的开发者与集成者，系统化梳理并记录以下公共接口：
- 核心API：FormatRegistry、SettingsService、I18nManager、Logger
- 渲染API：OSGWidget、PreProcessManager、PostProcessManager
- 加载器API：ModelLoader、AsyncModelLoader、GdalRasterLoader、GdalVectorLoader
- 转换器API：ModelConverter、ImageConverter、RasterConverter、VectorConverter

文档提供类定义、方法签名、参数说明、返回值语义、错误处理策略、使用模式与最佳实践，并给出版本兼容性与迁移建议。

## 项目结构
PicModelViewerTool 采用分层组织方式：
- core：基础服务（设置、日志、格式注册、国际化、路径）
- loader：模型与 GDAL 栅格/矢量数据加载
- converter：批量格式转换（模型/图片/栅格/矢量）
- render：OSG 视口与前后处理（不依赖 core/loader）
- ui：主窗口、Dock 面板、预览控件、主题等

```mermaid
graph TB
subgraph "核心"
FR["FormatRegistry"]
SS["SettingsService"]
I18N["I18nManager"]
LG["Logger"]
end
subgraph "渲染"
OSGW["OSGWidget"]
PPM["PreProcessManager"]
POST["PostProcessManager"]
end
subgraph "加载器"
ML["ModelLoader"]
AML["AsyncModelLoader"]
GRL["GdalRasterLoader"]
GVL["GdalVectorLoader"]
end
subgraph "转换器"
MC["ModelConverter"]
IC["ImageConverter"]
RC["RasterConverter"]
VC["VectorConverter"]
end
FR --> ML
FR --> MC
SS --> OSGW
I18N --> OSGW
LG --> ML
OSGW --> PPM
OSGW --> POST
AML --> ML
MC --> ML
RC --> GRL
VC --> GVL
```

图表来源
- [FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [SettingsService.h:1-52](file://src/core/SettingsService.h#L1-L52)
- [I18nManager.h:1-42](file://src/core/I18nManager.h#L1-L42)
- [Logger.h:1-43](file://src/core/Logger.h#L1-L43)
- [OSGWidget.h:1-367](file://src/render/OSGWidget.h#L1-L367)
- [PreProcessManager.h:1-115](file://src/render/PreProcessManager.h#L1-L115)
- [PostProcessManager.h:1-108](file://src/render/PostProcessManager.h#L1-L108)
- [ModelLoader.h:1-83](file://src/loader/ModelLoader.h#L1-L83)
- [AsyncModelLoader.h:1-56](file://src/loader/AsyncModelLoader.h#L1-L56)
- [GdalRasterLoader.h:1-30](file://src/loader/GdalRasterLoader.h#L1-L30)
- [GdalVectorLoader.h:1-19](file://src/loader/GdalVectorLoader.h#L1-L19)
- [ModelConverter.h:1-45](file://src/converter/ModelConverter.h#L1-L45)
- [ImageConverter.h:1-22](file://src/converter/ImageConverter.h#L1-L22)
- [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)
- [VectorConverter.h:1-30](file://src/converter/VectorConverter.h#L1-L30)

章节来源
- [README.md:56-74](file://README.md#L56-L74)

## 核心组件
本节聚焦应用级基础设施 API：格式注册、设置服务、国际化与日志。

- FormatRegistry
  - 职责：集中管理扩展名与类别（模型/图像/栅格/矢量），提供过滤器、导入导出格式查询。
  - 关键能力：按优先级判定类别、获取各类别可导入扩展名、生成打开对话框过滤器、汇总全部扩展名、导出格式候选（OSG/Assimp）。
  - 典型用法：打开对话框过滤、拖放分发、批量转换输入过滤。

- SettingsService
  - 职责：统一的应用设置入口，持久化界面偏好、最近文件、日志目录、按需渲染开关、窗口/Dock布局等。
  - 关键能力：初始化、读写最近文件、主题、撤销步数上限、最近文件条数、日志目录、按需渲染、目录记忆、窗口保存/恢复、清理。
  - 典型用法：启动时 initialize()，UI 切换主题/偏好后写入，退出时保存窗口几何。

- I18nManager
  - 职责：运行时语言切换与翻译资源加载。
  - 关键能力：单例、设置语言、查询当前语言及名称、系统语言探测、信号通知语言变更。
  - 典型用法：应用启动根据系统语言或用户选择加载翻译；切换后 UI 刷新。

- Logger
  - 职责：统一 Qt 日志与 OSG notify 落盘，便于诊断“无界面报错”。
  - 关键能力：init/shutdown、logFilePath、注入 Sink、info/warn/error、检测 OSG 致命问题、转发 OSG Notify。
  - 典型用法：应用启动 init(logDir)，异常分支 error(...)，加载失败时检查 fatalOsgIssueDetected()。

章节来源
- [FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [SettingsService.h:1-52](file://src/core/SettingsService.h#L1-L52)
- [I18nManager.h:1-42](file://src/core/I18nManager.h#L1-L42)
- [Logger.h:1-43](file://src/core/Logger.h#L1-L43)

## 架构总览
渲染管线围绕 OSGWidget 构建，前处理与后处理分别通过 PreProcessManager 与 PostProcessManager 接入。加载器负责将外部数据转换为 OSG 节点或图像/矢量数据，转换器负责跨格式导出。

```mermaid
sequenceDiagram
participant UI as "UI层"
participant AML as "AsyncModelLoader"
participant ML as "ModelLoader"
participant OSGW as "OSGWidget"
participant PPM as "PreProcessManager"
participant POST as "PostProcessManager"
UI->>AML : requestLoad(filePath)
AML-->>UI : loadStarted(filePath)
AML->>ML : loadResult(filePath)
ML-->>AML : ModelLoadResult(node, info, error)
AML-->>UI : loadResultReady(result)
UI->>OSGW : setSceneData(node)
UI->>PPM : attach(root), updateTime(t)
UI->>POST : setup(sceneWrapper, contentToRender, viewer, w, h)
POST-->>UI : hasEnabledEffects()
```

图表来源
- [AsyncModelLoader.h:1-56](file://src/loader/AsyncModelLoader.h#L1-L56)
- [ModelLoader.h:1-83](file://src/loader/ModelLoader.h#L1-L83)
- [OSGWidget.h:1-367](file://src/render/OSGWidget.h#L1-L367)
- [PreProcessManager.h:1-115](file://src/render/PreProcessManager.h#L1-L115)
- [PostProcessManager.h:1-108](file://src/render/PostProcessManager.h#L1-L108)

## 详细组件分析

### 核心API：FormatRegistry
- 类定义要点
  - FileCategory：枚举（Model/Image/Raster/Vector/Unknown）
  - FormatEntry：extension、category、loader、canImport
  - FormatRegistry：静态接口集合，提供类别判定、扩展名列表、过滤器生成、导出格式候选
- 关键方法与语义
  - entries()：返回全量注册条目
  - categoryOf()/isSupported()：按扩展名或路径判定类别与支持性
  - isModel/isImage/isRaster/isVector：便捷类别判断
  - importExtensions()/importExtensionsByLoader()：获取可导入扩展名（已排序）
  - allExtensions()：全部扩展名并集
  - globPatterns()/groupFilter()/allSupportedFilter()/importableFilter()：打开/导入对话框过滤器
  - imageExportFormats()/osgExportFormats()/assimpExportFormats()/modelExportFormats()：导出格式候选
  - categoryLabel()：类别标签
- 使用模式
  - 打开对话框：使用 groupFilter 或 allSupportedFilter
  - 拖放分发：使用 categoryOf 决定走哪个加载器
  - 批量转换：使用 modelExportFormats 与 imageExportFormats 作为输出候选

```mermaid
classDiagram
class FormatRegistry {
+entries() QVector~FormatEntry~
+categoryOf(extensionOrPath) FileCategory
+isSupported(extensionOrPath) bool
+isModel(extensionOrPath) bool
+isImage(extensionOrPath) bool
+isRaster(extensionOrPath) bool
+isVector(extensionOrPath) bool
+importExtensions(category) QStringList
+importExtensionsByLoader(loader) QStringList
+allExtensions() QStringList
+globPatterns(category) QStringList
+groupFilter(category) QString
+allSupportedFilter() QString
+importableFilter() QString
+imageExportFormats() QStringList
+osgExportFormats() QStringList
+assimpExportFormats() QStringList
+modelExportFormats() QStringList
+categoryLabel(category) QString
}
class FormatEntry {
+extension QString
+category FileCategory
+loader QString
+canImport bool
}
class FileCategory {
<<enum>>
+Model
+Image
+Raster
+Vector
+Unknown
}
FormatRegistry --> FormatEntry : "持有"
FormatEntry --> FileCategory : "分类"
```

图表来源
- [FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)

章节来源
- [FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)

### 核心API：SettingsService
- 类定义要点
  - 静态服务类，提供初始化、最近文件、主题、撤销步数上限、最近文件条数、日志目录、按需渲染、目录记忆、窗口保存/恢复、清理
- 关键方法与语义
  - initialize()：应用启动初始化
  - recentFiles()/setRecentFiles()：最近文件列表读写
  - theme()/setTheme()：主题整型值读写
  - undoLimit()/setUndoLimit()：撤销步数上限（默认100，范围5~1000）
  - maxRecentFiles()/setMaxRecentFiles()：最近文件条数（默认10，范围0~50，0=不记录）
  - logDirectory()/setLogDirectory()：日志目录（空串=系统临时目录默认位置）
  - onDemandRendering()/setOnDemandRendering()：按需渲染开关
  - lastDirectory()/setLastDirectory()：按 kind 记忆目录（model/image/raster/vector/convert）
  - restoreWindow()/saveWindow()：窗口与 Dock 布局持久化
  - clear()：清理所有设置
- 使用模式
  - 启动：initialize()，读取 lastDirectory(kind) 定位上次工作目录
  - UI：切换主题/偏好后立即 setXxx()
  - 退出：saveWindow(window)

章节来源
- [SettingsService.h:1-52](file://src/core/SettingsService.h#L1-L52)

### 核心API：I18nManager
- 类定义要点
  - 单例 QObject，Language 枚举（Chinese/English）
- 关键方法与语义
  - instance()：获取单例
  - setLanguage(Language)：设置语言并加载翻译
  - currentLanguage()/languageName()/currentLanguageName()：查询当前语言
  - systemLanguage()：探测系统语言
  - languageChanged：信号，通知语言变更
- 使用模式
  - 启动：根据 systemLanguage() 或用户选择调用 setLanguage()
  - 切换：监听 languageChanged 信号，触发 UI retranslateUi()

章节来源
- [I18nManager.h:1-42](file://src/core/I18nManager.h#L1-L42)

### 核心API：Logger
- 类定义要点
  - 静态日志服务，支持注入 Sink，自动附加时间戳与线程ID
- 关键方法与语义
  - init(logDir)/shutdown()：安装 Qt 消息处理器与 OSG NotifyHandler
  - logFilePath()：返回日志文件路径
  - setSink(Sink)：注入自定义落盘器（线程安全）
  - info/warn/error()：追加写日志
  - fatalOsgIssueDetected()/clearFatalOsgIssue()：标记/清除 OSG 致命问题
  - osgNotify(severity, message)：供 OSG NotifyHandler 转发
- 使用模式
  - 启动：init(logDir)
  - 业务：info(...) 常规信息，warn(...) 潜在风险，error(...) 失败原因
  - 加载后：检查 fatalOsgIssueDetected() 阻止残缺场景进入渲染

章节来源
- [Logger.h:1-43](file://src/core/Logger.h#L1-L43)

### 渲染API：OSGWidget
- 类定义要点
  - QOpenGLWidget 子类，封装 osgViewer::Viewer，提供显示模式、相机操纵器、标准视图、正交投影、剖切面、测量、离屏出图、光照/材质控制、选择高亮、前后处理管理器访问、按需渲染调度等
- 关键方法与语义
  - setSceneData()/appendSceneData()/getSceneData()/getModelRoot()：场景数据设置与追加
  - getViewer()：获取底层 Viewer
  - DisplayMode：Solid/Wireframe/Points/SolidAndWireframe，setDisplayMode/cycleDisplayMode/displayMode
  - ManipulatorType：Trackball/Flight/Drive/Terrain，setManipulatorType/manipulatorType
  - setBackgroundColor/backgroundColor/resetCamera/fitToView
  - StandardView：Front/Back/Left/Right/Top/Bottom/Isometric，setStandardView
  - setOrthographicProjection/isOrthographicProjection
  - sceneBounds/invalidateSceneBounds：包围盒缓存
  - SectionAxis/SectionOffset/SectionFlipped：剖切面控制
  - MeasureMode：NoMeasure/Distance/Angle/Area，setMeasureMode/clearMeasurements/measureItemCount
  - renderToImage(width,height,clearColor,outImage)：离屏出图
  - setLightEnabled/isLightEnabled、setTextureEnabled/isTextureEnabled、setBackfaceDrawingEnabled/isBackfaceDrawingEnabled
  - setOffscreenFramebufferEnabled/isOffscreenFramebufferEnabled
  - setLightPosition/lightPosition、ambient/diffuse/specular color、twoSidedLighting
  - selectNode/clearSelection/getSelectedNode、HIGHLIGHT_NODE_MASK
  - preProcessManager()/ensurePreProcessInitialized()
  - postProcessManager()/ensurePostProcessInitialized()/forcePostProcessRefresh()
  - sendOSGKeyEvent(key)
  - requestRender()/holdContinuousRendering(milliseconds)/setOnDemandRenderingEnabled/isRenderLoopActive
  - signals：sceneChanged/fpsChanged/nodeClicked/cursorWorldPosition/exitRequested/fullScreenToggleRequested/windowSizeScaleRequested/displayModeChanged/manipulatorChanged/lightEnabledChanged/textureEnabledChanged/backfaceDrawingEnabledChanged/offscreenFramebufferChanged/standardViewChanged/orthographicChanged/measureModeChanged
- 使用模式
  - 加载完成后 setSceneData(node)
  - 调整显示模式/相机/光照/纹理/背面绘制
  - 启用剖切面与测量
  - 通过 pre/post manager 启用特效
  - 按需渲染：requestRender()，动画回放用 holdContinuousRendering(ms)

```mermaid
classDiagram
class OSGWidget {
+setSceneData(node)
+appendSceneData(node)
+getSceneData() Node*
+getModelRoot() Node*
+getViewer() Viewer*
+setDisplayMode(mode)
+cycleDisplayMode()
+displayMode() DisplayMode
+setManipulatorType(type)
+manipulatorType() ManipulatorType
+setBackgroundColor(color)
+resetCamera()
+fitToView()
+setStandardView(view)
+setOrthographicProjection(enabled)
+isOrthographicProjection() bool
+sceneBounds() BoundingBox
+invalidateSceneBounds()
+setSectionEnabled(enabled)
+isSectionEnabled() bool
+setSectionAxis(axis)
+sectionAxis() SectionAxis
+setSectionOffset(ratio)
+sectionOffset() double
+setSectionFlipped(flipped)
+isSectionFlipped() bool
+sectionPlanePosition(outValue) bool
+setMeasureMode(mode)
+measureMode() MeasureMode
+measureItemCount() int
+clearMeasurements()
+renderToImage(w,h,clearColor,outImage) bool
+setLightEnabled(enabled)
+isLightEnabled() bool
+setTextureEnabled(enabled)
+isTextureEnabled() bool
+setBackfaceDrawingEnabled(enabled)
+isBackfaceDrawingEnabled() bool
+setOffscreenFramebufferEnabled(enabled)
+isOffscreenFramebufferEnabled() bool
+setLightPosition(pos)
+lightPosition() Vec4
+setAmbientColor(color)
+ambientColor() Vec4
+setDiffuseColor(color)
+diffuseColor() Vec4
+setSpecularColor(color)
+specularColor() Vec4
+setTwoSidedLighting(enabled)
+isTwoSidedLighting() bool
+selectNode(node)
+clearSelection()
+getSelectedNode() Node*
+preProcessManager() PreProcessManager*
+ensurePreProcessInitialized()
+postProcessManager() PostProcessManager*
+ensurePostProcessInitialized()
+forcePostProcessRefresh()
+sendOSGKeyEvent(key)
+requestRender()
+holdContinuousRendering(ms)
+setOnDemandRenderingEnabled(enabled)
+isRenderLoopActive() bool
}
```

图表来源
- [OSGWidget.h:1-367](file://src/render/OSGWidget.h#L1-L367)

章节来源
- [OSGWidget.h:1-367](file://src/render/OSGWidget.h#L1-L367)

### 渲染API：PreProcessManager
- 类定义要点
  - 顶点/片段级前处理效果管理器，Effect 枚举覆盖渲染风格、材质特效、环境氛围、动画变形、可视化诊断等
- 关键方法与语义
  - attach(osg::Group*) / detach()：挂载/卸载到场景根
  - updateTime(float)：更新全局时间 uniform
  - setEffectEnabled(Effect,bool) / isEffectEnabled(Effect)
  - setEffectParam0/setEffectParam1 / effectParam0/effectParam1
  - setEffectColor(Effect,r,g,b)
  - hasEnabledEffects()：是否存在启用的效果
- 使用模式
  - 在 OSGWidget.ensurePreProcessInitialized() 之后 attach(root)
  - 通过 setEffectEnabled 与 param/color 配置效果
  - 每帧 updateTime(t)

章节来源
- [PreProcessManager.h:1-115](file://src/render/PreProcessManager.h#L1-L115)

### 渲染API：PostProcessManager
- 类定义要点
  - 屏幕空间后处理管理器，基于 RTT 纹理与全屏 quad，单一 fragment shader 通过位掩码控制多滤镜叠加
- 关键方法与语义
  - setup(sceneWrapper,contentToRender,viewer,w,h) / detach(sceneWrapper) / resize(w,h)
  - updateTime(float)
  - setEffectEnabled(Effect,bool) / isEffectEnabled(Effect)
  - setEffectParam0/setEffectParam1 / effectParam0/effectParam1
  - isInitialized() / hasEnabledEffects()
- 使用模式
  - 在 OSGWidget.ensurePostProcessInitialized() 之后 setup(...)
  - 每帧 updateTime(t)
  - 关闭后处理时 detach(...)

章节来源
- [PostProcessManager.h:1-108](file://src/render/PostProcessManager.h#L1-L108)

### 加载器API：ModelLoader
- 类定义要点
  - 模型加载器，优先 osgDB，失败回退 Assimp；每次调用独立实例，可在工作线程使用
- 数据结构
  - ModelInfo：文件级统计（顶点/面/网格/材质/纹理计数、包围盒、动画标志与数量、加载器来源）
  - ModelLoadResult：值语义结果（node、info、filePath、error）
- 关键方法与语义
  - loadResult(filePath)：返回完整结果（不抛异常，失败时 result.error 非空）
  - loadFile(filePath)：兼容旧接口，返回节点所有权（1 引用）
  - getModelInfo()：获取统计信息
  - getSupportedFormats()/getSupportedFormatsFilter()：支持的格式与过滤器
  - isOSGFormat()/isAssimpFormat()：按扩展名判断加载器来源
- 使用模式
  - 直接调用 loadResult(filePath) 获取结果，检查 isValid()/error
  - 通过 getSupportedFormatsFilter() 生成打开对话框过滤器

章节来源
- [ModelLoader.h:1-83](file://src/loader/ModelLoader.h#L1-L83)

### 加载器API：AsyncModelLoader
- 类定义要点
  - 异步模型加载器，将耗时解析放入独立线程，主线程仅负责界面反馈；同一后台线程串行执行请求
- 关键方法与语义
  - isBusy()/currentPath()：忙状态与当前路径
  - requestLoad(filePath)：请求加载（重复排队，相同路径连续请求合并）
  - cancel()：清空队列并丢弃正在加载的结果
  - signals：loadStarted/loadResultReady/loadCancelled/busyChanged
- 使用模式
  - 连接 loadResultReady 信号接收 ModelLoadResult
  - 长时间加载时显示进度，cancel() 取消排队

章节来源
- [AsyncModelLoader.h:1-56](file://src/loader/AsyncModelLoader.h#L1-L56)

### 加载器API：GdalRasterLoader
- 类定义要点
  - GDAL 栅格加载器，返回 osg::Image 与元数据
- 数据结构
  - GdalRasterMeta：CRS、数据类型、波段数、宽高、像素尺寸
- 关键方法与语义
  - load(filePath, meta, errorMsg)：加载栅格为 Image，可选填充元数据与错误信息
  - supportedFormatsFilter()：GDAL 栅格导入过滤器
  - isRasterFile(ext)：按扩展名判断是否为栅格
- 使用模式
  - 调用 load(...) 获取 Image，若 errorMsg 非空则提示用户

章节来源
- [GdalRasterLoader.h:1-30](file://src/loader/GdalRasterLoader.h#L1-L30)

### 加载器API：GdalVectorLoader
- 类定义要点
  - GDAL/OGR 矢量加载器，返回 GdalVectorData 智能指针
- 关键方法与语义
  - load(filePath, errorMsg)：加载矢量数据，errorMsg 非空表示失败
  - supportedFormatsFilter()：GDAL 矢量导入过滤器
  - isVectorFile(ext)：按扩展名判断是否为矢量
- 使用模式
  - 调用 load(...) 获取 unique_ptr<GdalVectorData>，检查 errorMsg

章节来源
- [GdalVectorLoader.h:1-19](file://src/loader/GdalVectorLoader.h#L1-L19)

### 转换器API：ModelConverter
- 类定义要点
  - 模型格式导出（OSG 写盘 / Assimp 导出），无状态静态类
- 关键方法与语义
  - getOSGExportFormats()/getAssimpExportFormats()/getAllExportFormats()：导出格式列表
  - getExportFormatsFilter()：导出对话框过滤器
  - isOSGExportFormat()/isAssimpExportFormat()：按格式判断
  - convertFile(inputPath,outputFormat,outputPath)：文件转文件，返回空字符串表示成功
  - exportNode(node,outputPath)：内存场景直接写盘（Assimp 需先落临时 .obj）
- 使用模式
  - 批量转换：遍历输入文件，调用 convertFile(...)
  - 内存导出：exportNode(...) 后检查返回值

章节来源
- [ModelConverter.h:1-45](file://src/converter/ModelConverter.h#L1-L45)

### 转换器API：ImageConverter
- 类定义要点
  - 图片格式转换（QImageReader/QImageWriter），无状态静态类
- 关键方法与语义
  - getExportFormats()：QImageWriter 实际支持且界面可选的导出格式
  - getImportFormatsFilter()：导入过滤器
  - convertFile(inputPath,outputFormat,outputPath)：文件转文件，返回空字符串表示成功
- 使用模式
  - 批量转换：调用 convertFile(...)

章节来源
- [ImageConverter.h:1-22](file://src/converter/ImageConverter.h#L1-L22)

### 转换器API：RasterConverter
- 类定义要点
  - 栅格数据格式转换（GDAL），无状态静态类
- 数据结构
  - FormatInfo：label、extension、driver（GDAL 驱动短名）
- 关键方法与语义
  - getExportFormats()：导出格式列表
  - getImportFormatsFilter()：导入过滤器
  - convertFile(inputPath,outputFormat,outputPath)：文件转文件，返回空字符串表示成功
- 使用模式
  - 批量转换：调用 convertFile(...)

章节来源
- [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)

### 转换器API：VectorConverter
- 类定义要点
  - 矢量数据格式转换（GDAL/OGR），无状态静态类
- 数据结构
  - FormatInfo：label、extension、driver（GDAL/OGR 驱动短名）
- 关键方法与语义
  - getExportFormats()：导出格式列表
  - getImportFormatsFilter()：导入过滤器
  - convertFile(inputPath,outputFormat,outputPath)：文件转文件，返回空字符串表示成功
- 使用模式
  - 批量转换：调用 convertFile(...)

章节来源
- [VectorConverter.h:1-30](file://src/converter/VectorConverter.h#L1-L30)

## 依赖关系分析
- 核心层（core）被渲染与加载器间接依赖：
  - FormatRegistry 为加载器与转换器提供扩展名与类别决策
  - SettingsService 为 UI 与渲染提供偏好与布局持久化
  - I18nManager 为 UI 提供语言切换
  - Logger 贯穿加载与转换的错误诊断
- 渲染层（render）不依赖 core/loader，保持解耦
- 加载器层（loader）依赖 core（如 FormatRegistry）与第三方库（OSG/Assimp/GDAL）
- 转换器层（converter）依赖 core（如 FormatRegistry）与第三方库（OSG/Assimp/GDAL）

```mermaid
graph LR
FR["FormatRegistry"] --> ML["ModelLoader"]
FR --> MC["ModelConverter"]
SS["SettingsService"] --> OSGW["OSGWidget"]
I18N["I18nManager"] --> OSGW
LG["Logger"] --> ML
ML --> OSGW
AML --> ML
MC --> ML
RC --> GRL["GdalRasterLoader"]
VC --> GVL["GdalVectorLoader"]
OSGW --> PPM["PreProcessManager"]
OSGW --> POST["PostProcessManager"]
```

图表来源
- [FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [SettingsService.h:1-52](file://src/core/SettingsService.h#L1-L52)
- [I18nManager.h:1-42](file://src/core/I18nManager.h#L1-L42)
- [Logger.h:1-43](file://src/core/Logger.h#L1-L43)
- [ModelLoader.h:1-83](file://src/loader/ModelLoader.h#L1-L83)
- [AsyncModelLoader.h:1-56](file://src/loader/AsyncModelLoader.h#L1-L56)
- [ModelConverter.h:1-45](file://src/converter/ModelConverter.h#L1-L45)
- [GdalRasterLoader.h:1-30](file://src/loader/GdalRasterLoader.h#L1-L30)
- [GdalVectorLoader.h:1-19](file://src/loader/GdalVectorLoader.h#L1-L19)
- [OSGWidget.h:1-367](file://src/render/OSGWidget.h#L1-L367)
- [PreProcessManager.h:1-115](file://src/render/PreProcessManager.h#L1-L115)
- [PostProcessManager.h:1-108](file://src/render/PostProcessManager.h#L1-L108)

## 性能注意事项
- 按需渲染：OSGWidget 默认按需渲染，静止后停止常驻 60fps；动画回放使用 holdContinuousRendering(ms) 保证连续出帧
- 撤销步数上限：SettingsService::undoLimit() 限制深拷贝快照数量，避免线性增长内存
- 后处理通道：PostProcessManager 使用单 RTT 纹理与全屏 quad，避免额外 FBO 往返
- 加载器串行：AsyncModelLoader 在同一后台线程串行执行，避免 osgDB 插件注册的非线程安全问题
- 包围盒缓存：OSGWidget::sceneBounds() 带缓存，加载/追加场景后失效，减少重复计算

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 日志定位
  - 启动 Logger::init(logDir)，使用 info/warn/error 记录关键步骤
  - 加载结束后检查 Logger::fatalOsgIssueDetected()，必要时阻止场景进入渲染管线
- 加载失败
  - ModelLoader::loadResult(...) 的 result.error 非空时提示用户
  - GdalRasterLoader::load(...) 与 GdalVectorLoader::load(...) 的 errorMsg 非空时提示用户
- 转换失败
  - ModelConverter::convertFile(...) 与 ImageConverter/RasterConverter/VectorConverter::convertFile(...) 返回非空字符串表示失败原因
- 渲染问题
  - 关闭按需渲染以排查显示问题：OSGWidget::setOnDemandRenderingEnabled(false)
  - 检查后处理是否初始化：PostProcessManager::isInitialized()

章节来源
- [Logger.h:1-43](file://src/core/Logger.h#L1-L43)
- [ModelLoader.h:1-83](file://src/loader/ModelLoader.h#L1-L83)
- [GdalRasterLoader.h:1-30](file://src/loader/GdalRasterLoader.h#L1-L30)
- [GdalVectorLoader.h:1-19](file://src/loader/GdalVectorLoader.h#L1-L19)
- [ModelConverter.h:1-45](file://src/converter/ModelConverter.h#L1-L45)
- [ImageConverter.h:1-22](file://src/converter/ImageConverter.h#L1-L22)
- [RasterConverter.h:1-30](file://src/converter/RasterConverter.h#L1-L30)
- [VectorConverter.h:1-30](file://src/converter/VectorConverter.h#L1-L30)
- [OSGWidget.h:1-367](file://src/render/OSGWidget.h#L1-L367)
- [PostProcessManager.h:1-108](file://src/render/PostProcessManager.h#L1-L108)

## 结论
本文档系统化梳理了 PicModelViewerTool 的核心、渲染、加载器与转换器四大类公共 API，提供了类定义、方法签名、参数与返回值语义、错误处理策略、使用模式与最佳实践。结合架构图与流程图，读者可以快速理解各组件的职责边界与协作方式，并在实际项目中正确集成与扩展。

[本节为总结，不直接分析具体文件]

## 附录

### 版本兼容性信息与迁移指南
- 技术栈与版本
  - Qt 6.10.1（Core/Gui/Widgets/OpenGL/OpenGLWidgets/Xml/Svg/LinguistTools）
  - OpenSceneGraph 3.6.5
  - Assimp 6.0.6
  - C++17，CMake ≥ 3.21
- 构建与运行
  - 仅维护 Release 配置，cmake --build ... --config Release
  - 打包便携版目标 package_runtime，自动复制 OSG/Assimp/GDAL 依赖
- 迁移建议
  - 从旧版加载接口迁移：优先使用 ModelLoader::loadResult(...) 替代 loadFile(...)，并通过 ModelLoadResult 获取 info 与 error
  - 从硬编码扩展名迁移：统一使用 FormatRegistry 提供的过滤器与类别判定
  - 从手动日志迁移：使用 Logger::init/logFilePath/info/warn/error，并在加载后检查 fatalOsgIssueDetected()
  - 从手动设置迁移：使用 SettingsService 统一管理主题、撤销上限、最近文件、日志目录、按需渲染与窗口布局
  - 从手动国际化迁移：使用 I18nManager::instance().setLanguage(...) 并监听 languageChanged 信号刷新 UI

章节来源
- [README.md:43-53](file://README.md#L43-L53)
- [README.md:78-159](file://README.md#L78-L159)
- [FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [ModelLoader.h:1-83](file://src/loader/ModelLoader.h#L1-L83)
- [Logger.h:1-43](file://src/core/Logger.h#L1-L43)
- [SettingsService.h:1-52](file://src/core/SettingsService.h#L1-L52)
- [I18nManager.h:1-42](file://src/core/I18nManager.h#L1-L42)