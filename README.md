# PicModelViewerTool

基于 **Qt 6 + OpenSceneGraph + Assimp** 的桌面三维模型查看与编辑工具，面向工程模型的浏览、属性编辑、批量转换与可视化前处理。

---

## 主要功能

### 模型加载与浏览
- 通过 Assimp 解析 40+ 主流模型格式（FBX / OBJ / STL / DAE / 3DS / PLY / GLTF 等），由 `AssimpToOSGConverter` 转为 OSG 场景图渲染。
- OSG `osgViewer` 嵌入 Qt `QOpenGLWidget`，支持轨迹球操作、拾取选择、自定义投影裁剪面。
- 多种显示模式：实体 / 线框 / 实体+线框 / 点云。
- 欢迎页 `WelcomeWidget` 展示最近文件与拖拽入口。

### 模型信息与场景树
- `ModelInfoDock`：顶点 / 三角形 / 包围盒 / 材质 / 纹理 / 加载耗时统计。
- `SceneTreeDock`：场景图层级树，节点选中与可见性切换，与 3D 视图双向联动。

### 节点编辑器（NodeEditorDock）
节点级 Tab 化属性编辑，未选中节点时自动降级到场景根：
- **Transform**：平移 / 旋转 / 缩放，自动包装非 Transform 节点。
- **Material**：环境光 / 漫反射 / 镜面 / 自发光 / 透明度 / 预设。
- **Texture**：贴图加载、UV 缩放（缺失 UV 时自动生成 planar UV，并以内联提示告知用户）。
- **Mesh**：网格简化（osgUtil::Simplifier 子树驱动）+ 法线重算（SmoothingVisitor）。
- **Scene**：背景色、光照、相机参数等场景级开关。
- 全部操作通过 `EditCommand.h` 的命令模式接入 `QUndoStack`，支持撤销 / 重做。

### 前处理特效（PreProcessDock + PreProcessManager）
按枚举分类的可视化效果集合：
- 模型炸开（子物体级 / 顶点级，幅度自适应模型尺度，可逆动画）。
- 离散模式选择、参数实时调节，状态由 PreProcessManager 集中持有。

### 批量格式转换（BatchConvertDialog）
- 多文件选择 → 目标格式选择 → 一次性转换。
- 复用 `ModelConverter` 与中文路径安全处理逻辑。

### 多语言
- 内置中 / 英文翻译（`translations/ModelViewer_zh_CN.ts` / `ModelViewer_en.ts`），运行时切换。
- 切换后 DockWidget 通过 `retranslateUi()` 同步刷新（含动态构建的子控件）。

---

## 技术栈

| 组件 | 版本 / 路径（开发环境） |
|---|---|
| Qt | 6.10.1 (msvc2022_64) — Core / Gui / Widgets / OpenGL / OpenGLWidgets / Xml / Svg / LinguistTools |
| OpenSceneGraph | 3.6.5 — `E:/Program/osg/osg` |
| Assimp | 6.0.6 (vc143-mt) — `3rdparty/assimp` |
| 编译器 | MSVC 2022 (v143) |
| C++ 标准 | C++17 |
| 构建系统 | CMake ≥ 3.21，多配置生成器（Visual Studio 17 2022） |

---

## 目录结构

```
PicModelViewerTool/
├── CMakeLists.txt
├── README.md
├── .github/workflows/         # CI（编译 + 单测 + 格式检查）
├── resources/                 # 图标 / QSS / qrc
├── translations/              # ts 翻译源（.qm 由构建生成并直接嵌入，见下）
├── tests/                     # QTest 自动化测试
└── src/
    ├── main.cpp
    ├── core/                  # 基础服务：设置、日志、格式注册、国际化、路径
    ├── loader/                # 模型 / GDAL 栅格 / GDAL 矢量加载
    ├── converter/             # 格式转换（模型 / 图片 / 栅格 / 矢量）
    ├── commands/              # QUndoStack 命令对象
    ├── render/                # OSG 视口与前后处理（不依赖 core / loader）
    └── ui/                    # 主窗口、Dock 面板、预览控件、主题
```

---

## 构建与运行

### 依赖准备
按 `CMakeLists.txt` 顶部路径变量配置本机依赖（或修改下列变量为本机实际位置）：

```cmake
set(Qt6_DIR    "D:/qt/6.10.1/msvc2022_64/lib/cmake/Qt6")
set(OSG_DIR    "E:/Program/osg/osg")
# Assimp 默认即工程内 3rdparty/assimp，一般无需修改
set(ASSIMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/assimp")
```

### 构建（Release）
项目仅维护 Release 配置。Visual Studio 多配置生成器示例：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

构建产物：`build/bin/Release/PicModelViewerTool.exe`

构建过程会自动：
- 调用 `lupdate` / `lrelease` 把 `.ts` 生成到构建目录，并把构建出来的 `.qm`
  直接编译进可执行文件（运行时从 `:/translations/` 取用，**不再回写源码目录**，
  改完 `.ts` 直接构建即可生效）；
- 复制 OSG dll、`osgPlugins-3.6.5` 插件目录、Assimp dll 到输出目录。

> 若本机 Qt 未附带 Linguist 工具（无 `qt_create_translation`），构建会退回
> 嵌入 `translations/` 下已提交的 `.qm`，此时才需要手动跑 `lrelease`。

### 运行
直接运行 `build/bin/Release/PicModelViewerTool.exe`，可通过命令行参数或拖拽打开模型文件。

### 运行测试
单元测试开关 `MODELVIEWER_BUILD_TESTS` 默认开启，可用 `-DMODELVIEWER_BUILD_TESTS=OFF` 关闭。

```powershell
# 构建测试目标（基础用例）
cmake --build build --config Release --target tst_formatregistry tst_pathutils `
    tst_settingsservice tst_logger tst_pipeline

# 构建需要真实 OpenGL 上下文的功能用例
cmake --build build --config Release --target tst_loader tst_render `
    tst_viewers tst_nodeeditor tst_mainwindow

# 运行全部测试（10 个用例，含 GL 用例约需 40 秒）
ctest --test-dir build -C Release --output-on-failure

# 只跑某个用例（ctest 名：FormatRegistry / PathUtils / SettingsService /
# Logger / Pipeline / Loader / Render / Viewers / NodeEditor / MainWindow）
ctest --test-dir build -C Release -R SettingsService --output-on-failure
build/tests/Release/tst_mainwindow.exe preferencesDialogRoundTrip
```

`ctest` 已通过 `ENVIRONMENT` / `ENVIRONMENT_MODIFICATION` 自动注入 Qt、OSG、Assimp、GDAL 的 DLL 与数据目录，直接命令行运行测试程序时需自行把这些目录加入 `PATH`。

### 打包便携版（拷到其它机器直接运行）

```powershell
cmake --build build --config Release --target package_runtime
```

输出目录 `build/bin/win64_release`（可用 `-DMODELVIEWER_PACKAGE_DIR=...` 改写），内容：

| 内容 | 说明 |
|---|---|
| `PicModelViewerTool.exe` | 主程序（翻译 `.qm`、图标、QSS 均编入 Qt 资源） |
| `Qt6*.dll`、`platforms/` 等插件目录 | 由 `windeployqt` 部署 |
| `osg*.dll`、`osgPlugins-3.6.5/` | OSG 运行库与全部 Release 格式插件（不含调试版与 `.pdb`） |
| `assimp-vc143-mt.dll` | Assimp 运行库 |
| `gdal.dll`、`proj_9.dll` 及传递依赖 | GDAL 及其 delay-load 依赖（`qhull_r` / `gif` / `tinyxml2` / `libpq` 等） |
| `gdal-data/`、`proj-data/` | 地理数据；启动时按 exe 同级目录设置 `GDAL_DATA` / `PROJ_LIB` |
| `vcruntime140*.dll`、`msvcp140*.dll` | MSVC 运行时，目标机器无需预装 VC++ 可再发行组件 |

把整个目录拷到任意 64 位 Windows 机器即可运行。打包脚本最后会做完整性自检，
缺任一必需文件（exe / 平台插件 / OSG 插件 / GDAL 数据 / VC 运行时）就直接报错，
不会产出一个“看起来完整”却起不来的目录。

> `3rdparty/` 不入库，从源码重建依赖时需保证 `3rdparty/gdal/bin` 内包含上述
> GDAL delay-load 依赖（缺 `qhull_r.dll` 会在启动阶段直接弹“找不到 DLL”）。

---

## 撤销 / 重做

所有编辑性操作通过命令对象进入 `QUndoStack`：

| 命令 | 触发位置 |
|---|---|
| `TransformCommand` | NodeEditorDock → Transform |
| `MaterialCommand` | NodeEditorDock → Material |
| `TextureCommand` | NodeEditorDock → Texture |
| `SimplifyCommand` / `RecomputeNormalsCommand` | NodeEditorDock → Mesh |
| `SceneStateCommand` | NodeEditorDock → Scene |

工具栏左上角的弧形箭头按钮即 Undo / Redo。

---

## 开发约定

- **构建配置**：仅使用 Release，所有 `cmake --build` 必须显式 `--config Release`。
- **新增 UI 字符串**：用 `tr(...)` 包裹，最后 `lupdate -no-obsolete` 同步两份 `.ts`，再 `lrelease`。
- **DockWidget 国际化**：动态构建的子控件需在 `retranslateUi()` 中重建标签；如布局复杂可整体重建 Dock。
- **OSG 节点修改**：避免让模型节点 multi-parent；如需 overlay 走 `DEEP_COPY_NODES` 浅克隆，且按"懒构建 / 用完即拆"策略管理生命周期。

---

## License

本项目当前未声明开源许可证，使用前请联系作者确认授权范围。
