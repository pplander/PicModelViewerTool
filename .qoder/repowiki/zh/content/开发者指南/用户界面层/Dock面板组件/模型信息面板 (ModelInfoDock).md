# 模型信息面板 (ModelInfoDock)

<cite>
**本文引用的文件**   
- [src/ui/ModelInfoDock.h](file://src/ui/ModelInfoDock.h)
- [src/ui/ModelInfoDock.cpp](file://src/ui/ModelInfoDock.cpp)
- [src/loader/ModelLoader.h](file://src/loader/ModelLoader.h)
- [src/loader/GdalRasterLoader.h](file://src/loader/GdalRasterLoader.h)
- [src/core/GdalVectorData.h](file://src/core/GdalVectorData.h)
- [src/loader/GdalVectorLoader.cpp](file://src/loader/GdalVectorLoader.cpp)
- [src/core/I18nManager.h](file://src/core/I18nManager.h)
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
10. [附录：扩展开发指南](#附录扩展开发指南)

## 简介

ModelInfoDock 是应用中的“模型信息面板”，用于以树形键值对的形式展示当前加载数据的元数据。它支持三类数据源：

- 3D 模型：显示文件信息、几何统计、包围盒，以及选中节点的层级与几何统计。
- 2D 图像与栅格：显示文件信息、图像属性或 GDAL 栅格元数据。
- GDAL 矢量数据集：显示数据集摘要（图层数、要素数、坐标系、范围）和选中要素的属性表。

该面板通过统一的 QTreeWidget 构建分组化的键值对视图，并在语言切换时重建界面文本，保证国际化一致性。

## 项目结构

ModelInfoDock 位于 UI 层，负责将来自 Loader 层的结构化数据转换为可视化信息。其关键文件如下：

```mermaid
graph TB
A["ModelInfoDock<br/>UI 面板"] --> B["QTreeWidget<br/>键值对树"]
A --> C["updateInfo()<br/>3D 模型汇总"]
A --> D["updateNodeInfo()<br/>选中节点"]
A --> E["showImageInfo()<br/>2D 图像"]
A --> F["showRasterInfo()<br/>GDAL 栅格"]
A --> G["showVectorInfo()<br/>矢量摘要"]
A --> H["showVectorFeatureInfo()<br/>选中要素"]
C --> I["ModelInfo<br/>模型统计"]
F --> J["GdalRasterMeta<br/>栅格元数据"]
G --> K["GdalVectorData<br/>矢量数据集"]
H --> L["GdalFeature<br/>单个要素"]
```

**图表来源**
- [src/ui/ModelInfoDock.h:20-78](file://src/ui/ModelInfoDock.h#L20-L78)
- [src/ui/ModelInfoDock.cpp:131-370](file://src/ui/ModelInfoDock.cpp#L131-L370)
- [src/loader/ModelLoader.h:10-32](file://src/loader/ModelLoader.h#L10-L32)
- [src/loader/GdalRasterLoader.h:7-15](file://src/loader/GdalRasterLoader.h#L7-L15)
- [src/core/GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

**章节来源**
- [src/ui/ModelInfoDock.h:1-79](file://src/ui/ModelInfoDock.h#L1-L79)
- [src/ui/ModelInfoDock.cpp:1-418](file://src/ui/ModelInfoDock.cpp#L1-L418)

## 核心组件

ModelInfoDock 的核心职责包括：

- 维护一个 QTreeWidget，以“属性 / 值”两列展示信息。
- 提供按数据类型分发的更新接口：3D 模型、图像、栅格、矢量。
- 管理“选中项”分组（Selected Node / Selected Feature），在切换选择时替换尾部分组。
- 实现国际化重绘机制，避免语言切换后出现旧语言残留。

关键成员与方法：

- m_treeWidget：树控件实例。
- m_selectionGroup：当前选中的分组（节点或要素）。
- m_rebuild：最近一次填充方式的回调，用于语言切换时重建内容。
- addGroup() / addKV()：分组与键值对的辅助方法。
- formatBytes() / pixelFormatName()：通用格式化方法。
- collectNodeStats()：递归统计节点下的顶点、面、可绘制对象数量。

**章节来源**
- [src/ui/ModelInfoDock.h:45-78](file://src/ui/ModelInfoDock.h#L45-L78)
- [src/ui/ModelInfoDock.cpp:60-127](file://src/ui/ModelInfoDock.cpp#L60-L127)

## 架构总览

ModelInfoDock 作为 UI 展示层，不直接访问底层数据源，而是接收由 Loader 层准备好的结构化数据。这种设计降低了耦合度，使面板专注于“如何展示”。

```mermaid
sequenceDiagram
participant Caller as "调用方"
participant Dock as "ModelInfoDock"
participant Tree as "QTreeWidget"
participant Model as "ModelInfo"
participant Raster as "GdalRasterMeta"
participant Vector as "GdalVectorData"
Caller->>Dock : updateInfo(ModelInfo)
Dock->>Tree : clear()
Dock->>Tree : addGroup("File Info")
Dock->>Tree : addKV(...)
Dock->>Tree : addGroup("Geometry")
Dock->>Tree : addKV(...)
Dock->>Tree : addGroup("Bounding Box")
Dock->>Tree : addKV(...)
Note over Dock : 记录 m_rebuild 回调
Caller->>Dock : showRasterInfo(filePath, meta, image)
Dock->>Tree : clear()
Dock->>Tree : addGroup("File Info")
Dock->>Tree : addGroup("Raster")
Dock->>Tree : addKV(...)
Note over Dock : 记录 m_rebuild 回调
Caller->>Dock : showVectorInfo(data)
Dock->>Dock : showVectorSummary(summary)
Dock->>Tree : clear()
Dock->>Tree : addGroup("File Info")
Dock->>Tree : addGroup("Vector")
Dock->>Tree : addGroup("Extent")
Note over Dock : 仅复制摘要字段，避免复制 features
```

**图表来源**
- [src/ui/ModelInfoDock.cpp:131-164](file://src/ui/ModelInfoDock.cpp#L131-L164)
- [src/ui/ModelInfoDock.cpp:244-277](file://src/ui/ModelInfoDock.cpp#L244-L277)
- [src/ui/ModelInfoDock.cpp:281-329](file://src/ui/ModelInfoDock.cpp#L281-L329)

## 详细组件分析

### 3D 模型信息展示

updateInfo() 负责展示 3D 模型的汇总信息，包括：

- 文件信息：文件名、路径、大小、格式、加载器。
- 几何统计：顶点数、面数、网格数、材质数、纹理数。
- 包围盒：最小点、最大点、尺寸。

该方法会清空现有内容，创建三个分组并写入键值对，最后记录 m_rebuild 回调以便语言切换时重建。

```mermaid
flowchart TD
Start(["updateInfo(info)"]) --> Clear["clearInfo()"]
Clear --> FileGroup["addGroup('File Info')"]
FileGroup --> KV1["addKV(文件名/路径/大小/格式/加载器)"]
KV1 --> GeoGroup["addGroup('Geometry')"]
GeoGroup --> KV2["addKV(顶点/面/网格/材质/纹理)"]
KV2 --> BBGroup["addGroup('Bounding Box')"]
BBGroup --> KV3["addKV(最小点/最大点/尺寸)"]
KV3 --> Rebuild["m_rebuild = updateInfo(info)"]
Rebuild --> End(["完成"])
```

**图表来源**
- [src/ui/ModelInfoDock.cpp:131-164](file://src/ui/ModelInfoDock.cpp#L131-L164)

**章节来源**
- [src/ui/ModelInfoDock.cpp:131-164](file://src/ui/ModelInfoDock.cpp#L131-L164)
- [src/loader/ModelLoader.h:10-32](file://src/loader/ModelLoader.h#L10-L32)

### 选中节点信息更新

updateNodeInfo() 用于展示当前选中 OSG 节点的信息，包括：

- 节点名称、类型、子节点数、节点掩码。
- 可绘制对象数、顶点数、面数（通过 collectNodeStats() 递归统计）。
- 包围盒的最小点、最大点、尺寸。

该方法使用 osg::observer_ptr 保护节点指针，防止语言切换期间节点被释放导致悬空引用。同时，它会替换“Selected Node”分组。

```mermaid
sequenceDiagram
participant Caller as "调用方"
participant Dock as "ModelInfoDock"
participant Guard as "osg : : observer_ptr<Node>"
participant Stats as "collectNodeStats()"
participant Tree as "QTreeWidget"
Caller->>Dock : updateNodeInfo(node)
Dock->>Guard : guard(node)
Dock->>Dock : m_rebuild = updateNodeInfo(guard.get())
Dock->>Tree : clearSelectionGroup()
alt node 为空
Dock-->>Caller : 返回
else node 有效
Dock->>Tree : addGroup("Selected Node")
Dock->>Tree : addKV(名称/类型/子节点数/掩码)
Dock->>Stats : collectNodeStats(node, ...)
Stats-->>Dock : drawableCount/vertexCount/faceCount
Dock->>Tree : addKV(Drawables/Vertices/Faces)
Dock->>Tree : addKV(BBox Min/Max/Size)
end
```

**图表来源**
- [src/ui/ModelInfoDock.cpp:166-209](file://src/ui/ModelInfoDock.cpp#L166-L209)
- [src/ui/ModelInfoDock.cpp:374-417](file://src/ui/ModelInfoDock.cpp#L374-L417)

**章节来源**
- [src/ui/ModelInfoDock.cpp:166-209](file://src/ui/ModelInfoDock.cpp#L166-L209)
- [src/ui/ModelInfoDock.cpp:374-417](file://src/ui/ModelInfoDock.cpp#L374-L417)

### 2D 图像属性显示

showImageInfo() 展示 2D 图像的元数据，包括：

- 文件信息：文件名、路径、大小、格式。
- 图像属性：宽度、高度、像素格式、像素位数、图像大小。

若图像指针为空，则显示“(no image)”状态。该方法同样使用 observer_ptr 保护图像指针，并记录 m_rebuild 回调。

```mermaid
flowchart TD
Start(["showImageInfo(filePath, image)"]) --> Guard["guard(image)"]
Guard --> Clear["clearInfo()"]
Clear --> FileGroup["addGroup('File Info')"]
FileGroup --> KV1["addKV(文件名/路径/大小/格式)"]
KV1 --> ImgCheck{"image 是否为空?"}
ImgCheck --> |否| ImgGroup["addGroup('Image')"]
ImgGroup --> KV2["addKV(宽度/高度/像素格式/像素位数/图像大小)"]
ImgCheck --> |是| Status["addKV(Status = '(no image)')"]
KV2 --> Rebuild["m_rebuild = showImageInfo(filePath, guard.get())"]
Status --> Rebuild
Rebuild --> End(["完成"])
```

**图表来源**
- [src/ui/ModelInfoDock.cpp:213-242](file://src/ui/ModelInfoDock.cpp#L213-L242)

**章节来源**
- [src/ui/ModelInfoDock.cpp:213-242](file://src/ui/ModelInfoDock.cpp#L213-L242)

### 栅格元数据显示

showRasterInfo() 展示 GDAL 栅格的元数据，包括：

- 文件信息：文件名、路径、大小、格式、加载器（固定为 GDAL）。
- 栅格属性：宽度、高度、波段数、数据类型、像素尺寸、坐标系。
- 显示信息：若存在 osg::Image，则显示宽度、高度、像素格式、图像大小。

该方法同样使用 observer_ptr 保护图像指针，并记录 m_rebuild 回调。

```mermaid
flowchart TD
Start(["showRasterInfo(filePath, meta, image)"]) --> Guard["guard(image)"]
Guard --> Clear["clearInfo()"]
Clear --> FileGroup["addGroup('File Info')"]
FileGroup --> KV1["addKV(文件名/路径/大小/格式/加载器)"]
KV1 --> RasGroup["addGroup('Raster')"]
RasGroup --> KV2["addKV(宽度/高度/波段数/数据类型/像素尺寸/CRS)"]
KV2 --> ImageCheck{"image 是否为空?"}
ImageCheck --> |是| Done["记录 m_rebuild"]
ImageCheck --> |否| DispGroup["addGroup('Display')"]
DispGroup --> KV3["addKV(宽度/高度/像素格式/图像大小)"]
KV3 --> Done
Done --> End(["完成"])
```

**图表来源**
- [src/ui/ModelInfoDock.cpp:244-277](file://src/ui/ModelInfoDock.cpp#L244-L277)
- [src/loader/GdalRasterLoader.h:7-15](file://src/loader/GdalRasterLoader.h#L7-L15)

**章节来源**
- [src/ui/ModelInfoDock.cpp:244-277](file://src/ui/ModelInfoDock.cpp#L244-L277)
- [src/loader/GdalRasterLoader.h:7-15](file://src/loader/GdalRasterLoader.h#L7-L15)

### 矢量数据集与要素信息显示

showVectorInfo() 将 GdalVectorData 转换为轻量级的 VectorSummary，仅复制展示所需字段，避免复制可能很大的 features 列表。随后调用 showVectorSummary() 渲染。

showVectorSummary() 展示：

- 文件信息：文件名、路径、大小、格式、加载器（GDAL/OGR）。
- 矢量摘要：几何类型、图层数、要素数、显示数（若截断则标注 truncated）、坐标系。
- 范围：最小 X/Y、最大 X/Y、宽度、高度。

showVectorFeatureInfo() 展示选中要素的详细信息，包括：

- 基础信息：FID、图层名、几何类型。
- 几何信息：点坐标或环数/点数。
- 属性表：遍历 attributes 生成嵌套分组。

```mermaid
sequenceDiagram
participant Caller as "调用方"
participant Dock as "ModelInfoDock"
participant Summary as "VectorSummary"
participant Tree as "QTreeWidget"
Caller->>Dock : showVectorInfo(data)
Dock->>Summary : 复制 filePath/format/crs/geomType/counts/bbox
Dock->>Dock : showVectorSummary(summary)
Dock->>Tree : clearInfo()
Dock->>Tree : addGroup("File Info")
Dock->>Tree : addGroup("Vector")
Dock->>Tree : addGroup("Extent")
Note over Dock : 记录 m_rebuild 回调
Caller->>Dock : showVectorFeatureInfo(feat)
Dock->>Tree : clearSelectionGroup()
Dock->>Tree : addGroup("Selected Feature")
Dock->>Tree : addKV(FID/Layer/Geometry)
alt isPoint
Dock->>Tree : addKV(Coord)
else
Dock->>Tree : addKV(Rings/Points)
end
Dock->>Tree : addGroup("Attributes")
Dock->>Tree : addKV(key/value for each attribute)
```

**图表来源**
- [src/ui/ModelInfoDock.cpp:281-329](file://src/ui/ModelInfoDock.cpp#L281-L329)
- [src/ui/ModelInfoDock.cpp:331-370](file://src/ui/ModelInfoDock.cpp#L331-L370)
- [src/core/GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

**章节来源**
- [src/ui/ModelInfoDock.cpp:281-370](file://src/ui/ModelInfoDock.cpp#L281-L370)
- [src/core/GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

### VectorSummary 结构体的设计目的

VectorSummary 是一个轻量级展示结构，仅包含 showVectorInfo() 所需的字段：

- filePath、format、crs、geomType：文件与几何基本信息。
- featureCount、displayedCount、layerCount、truncated：计数与截断标志。
- minX/minY/maxX/maxY：范围信息。

其设计目的是避免在语言切换时复制整个 GdalVectorData.features 列表，从而降低内存占用和重建开销。

**章节来源**
- [src/ui/ModelInfoDock.h:49-58](file://src/ui/ModelInfoDock.h#L49-L58)
- [src/ui/ModelInfoDock.cpp:281-296](file://src/ui/ModelInfoDock.cpp#L281-L296)

### 树形结构的动态构建机制

ModelInfoDock 使用 QTreeWidget 构建分组化树：

- addGroup()：创建加粗、展开的分组节点。
- addKV()：在分组下添加键值对，并为值列设置 tooltip。
- clearSelectionGroup()：替换尾部“选中项”分组，避免重复追加。

键列宽度固定为 118 像素，值列拉伸填充，避免长字段名挤压值列。

**章节来源**
- [src/ui/ModelInfoDock.cpp:20-32](file://src/ui/ModelInfoDock.cpp#L20-L32)
- [src/ui/ModelInfoDock.cpp:60-76](file://src/ui/ModelInfoDock.cpp#L60-L76)
- [src/ui/ModelInfoDock.cpp:106-117](file://src/ui/ModelInfoDock.cpp#L106-L117)

### 国际化支持与 retranslateUI()

ModelInfoDock 通过 changeEvent() 响应 QEvent::LanguageChange，触发 retranslateUI()：

- 更新窗口标题和 View 菜单项文本。
- 重置树头标签为 tr("Property") 和 tr("Value")。
- 调用 m_rebuild 回调重建内容，确保所有 tr() 结果使用新语言。

m_rebuild 回调在每次填充内容时被赋值，捕获当前上下文（如 filePath、info、observer_ptr），保证重建时数据有效。

```mermaid
flowchart TD
Event["changeEvent(LanguageChange)"] --> Retranslate["retranslateUI()"]
Retranslate --> Title["setWindowTitle(tr('Info'))"]
Title --> Toggle["toggleViewAction()->setText(title)"]
Toggle --> Header["m_treeWidget->setHeaderLabels(Property/Value)"]
Header --> RebuildCheck{"m_rebuild 是否存在?"}
RebuildCheck --> |是| CallRebuild["调用 m_rebuild()"]
RebuildCheck --> |否| End(["结束"])
CallRebuild --> End
```

**图表来源**
- [src/ui/ModelInfoDock.cpp:34-58](file://src/ui/ModelInfoDock.cpp#L34-L58)

**章节来源**
- [src/ui/ModelInfoDock.cpp:34-58](file://src/ui/ModelInfoDock.cpp#L34-L58)
- [src/core/I18nManager.h:8-41](file://src/core/I18nManager.h#L8-L41)

## 依赖关系分析

ModelInfoDock 依赖以下数据结构和方法：

- ModelInfo：3D 模型汇总信息。
- GdalRasterMeta：GDAL 栅格元数据。
- GdalVectorData / GdalFeature：GDAL 矢量数据集与要素。
- osg::Node / osg::Image：OSG 图形对象。

```mermaid
classDiagram
class ModelInfoDock {
+clearInfo()
+updateInfo(info)
+updateNodeInfo(node)
+showImageInfo(filePath, image)
+showRasterInfo(filePath, meta, image)
+showVectorInfo(data)
+showVectorFeatureInfo(feat)
-addGroup(title)
-addKV(group, key, value)
-formatBytes(bytes)
-pixelFormatName(glFormat)
-collectNodeStats(node, vertexCount, faceCount, drawableCount)
-clearSelectionGroup()
-m_treeWidget
-m_selectionGroup
-m_rebuild
}
class ModelInfo {
+fileName
+filePath
+format
+fileSize
+vertexCount
+faceCount
+meshCount
+materialCount
+textureCount
+boundingBoxMinX
+boundingBoxMaxX
+loaderUsed
}
class GdalRasterMeta {
+crs
+dataType
+bandCount
+width
+height
+pixelSizeX
+pixelSizeY
}
class GdalVectorData {
+filePath
+format
+crs
+geomType
+featureCount
+displayedCount
+truncated
+layerCount
+minX
+maxX
+features
}
class GdalFeature {
+rings
+isPoint
+point
+isLine
+fid
+layerName
+geometryType
+attributes
}
ModelInfoDock --> ModelInfo : "显示汇总"
ModelInfoDock --> GdalRasterMeta : "显示栅格"
ModelInfoDock --> GdalVectorData : "显示矢量摘要"
ModelInfoDock --> GdalFeature : "显示要素详情"
```

**图表来源**
- [src/ui/ModelInfoDock.h:20-78](file://src/ui/ModelInfoDock.h#L20-L78)
- [src/loader/ModelLoader.h:10-32](file://src/loader/ModelLoader.h#L10-L32)
- [src/loader/GdalRasterLoader.h:7-15](file://src/loader/GdalRasterLoader.h#L7-L15)
- [src/core/GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

**章节来源**
- [src/ui/ModelInfoDock.h:20-78](file://src/ui/ModelInfoDock.h#L20-L78)
- [src/loader/ModelLoader.h:10-32](file://src/loader/ModelLoader.h#L10-L32)
- [src/loader/GdalRasterLoader.h:7-15](file://src/loader/GdalRasterLoader.h#L7-L15)
- [src/core/GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

## 性能考量

ModelInfoDock 实现了多项性能优化策略：

- 延迟重建：m_rebuild 回调仅在语言切换时执行，避免频繁重建。
- 大数据集截断：GdalVectorLoader 限制 MAX_FEATURES，GdalRasterLoader 对超大栅格进行降采样。
- 轻量摘要：VectorSummary 仅复制展示字段，避免复制 features 列表。
- 指针保护：使用 osg::observer_ptr 防止悬空引用。
- 固定列宽：键列固定宽度，避免布局抖动。

这些策略共同保证了面板在大模型、大栅格、大矢量数据集下的响应性。

[本节为通用性能指导，无需具体文件分析]

## 故障排查指南

常见问题及解决方案：

- 语言切换后文本未更新：检查 retranslateUI() 是否被调用，确认 m_rebuild 回调已正确赋值。
- 选中节点信息异常：确认 updateNodeInfo() 中 osg::observer_ptr 是否有效，避免节点提前释放。
- 矢量信息显示不完整：检查 GdalVectorLoader 的 MAX_FEATURES 限制，确认 truncated 标志是否正确设置。
- 栅格显示模糊：确认 GdalRasterLoader 的降采样逻辑是否符合预期。

**章节来源**
- [src/ui/ModelInfoDock.cpp:34-58](file://src/ui/ModelInfoDock.cpp#L34-L58)
- [src/ui/ModelInfoDock.cpp:166-209](file://src/ui/ModelInfoDock.cpp#L166-L209)
- [src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
- [src/loader/GdalRasterLoader.cpp:35-84](file://src/loader/GdalRasterLoader.cpp#L35-L84)

## 结论

ModelInfoDock 通过统一的数据分发接口和灵活的树形结构，为 3D 模型、图像、栅格和矢量数据提供了清晰的元数据展示。其国际化支持、性能优化和指针保护机制确保了在不同数据规模和语言环境下的稳定性与响应性。

[本节为总结性内容，无需具体文件分析]

## 附录：扩展开发指南

若要扩展 ModelInfoDock 以支持新的数据类型，建议遵循以下步骤：

1. 定义新的数据结构（类似 ModelInfo、GdalRasterMeta、GdalVectorData）。
2. 在 ModelInfoDock.h 中添加新的 public 接口（如 showNewDataTypeInfo()）。
3. 在 ModelInfoDock.cpp 中实现该方法，使用 addGroup() 和 addKV() 构建分组。
4. 如需国际化，确保所有字符串使用 tr()，并在 m_rebuild 回调中捕获必要上下文。
5. 测试语言切换和数据量边界情况，确保性能与稳定性。

示例路径参考：

- 新增接口声明：[src/ui/ModelInfoDock.h:30-40](file://src/ui/ModelInfoDock.h#L30-L40)
- 实现模板：[src/ui/ModelInfoDock.cpp:131-164](file://src/ui/ModelInfoDock.cpp#L131-L164)
- 国际化处理：[src/ui/ModelInfoDock.cpp:34-58](file://src/ui/ModelInfoDock.cpp#L34-L58)

**章节来源**
- [src/ui/ModelInfoDock.h:30-40](file://src/ui/ModelInfoDock.h#L30-L40)
- [src/ui/ModelInfoDock.cpp:131-164](file://src/ui/ModelInfoDock.cpp#L131-L164)
- [src/ui/ModelInfoDock.cpp:34-58](file://src/ui/ModelInfoDock.cpp#L34-L58)