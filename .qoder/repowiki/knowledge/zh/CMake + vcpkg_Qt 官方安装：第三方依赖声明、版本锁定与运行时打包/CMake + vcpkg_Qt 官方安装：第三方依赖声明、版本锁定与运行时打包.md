---
kind: dependency_management
name: CMake + vcpkg/Qt 官方安装：第三方依赖声明、版本锁定与运行时打包
category: dependency_management
scope:
    - '**'
source_files:
    - CMakeLists.txt
    - CMakePresets.json
    - .github/workflows/ci.yml
    - cmake/PackageRuntime.cmake
---

## 1. 使用的系统与工具

- **构建系统**：CMake ≥ 3.21（`cmake_minimum_required(VERSION 3.21)`），通过 `CMakeLists.txt` 统一编排 core / render / ui 三层静态库与可执行程序。
- **包管理器**：CI 中通过 **vcpkg** 安装 OpenSceneGraph、Assimp、GDAL（`vcpkg install openscenegraph:x64-windows assimp:x64-windows gdal:x64-windows`），并缓存到 `.vcpkg-cache` 与 `C:/vcpkg/installed`；Qt 则通过 `jurplel/install-qt-action@v4` 以固定版本 `6.8.3` 安装到 `QT_ROOT_DIR`。
- **本地开发**：所有第三方路径通过 CMake cache 变量或环境变量覆盖——`QTDIR`、`OSG_ROOT`、`ASSIMP_ROOT`、`GDAL_ROOT`，默认指向源码树下的 `3rdparty/<pkg>` 预编译目录（见第 2 节）。
- **发布打包**：`cmake/PackageRuntime.cmake` 脚本在 POST_BUILD 后把主程序、Qt/OSG/Assimp/GDAL DLL、插件、数据目录与 MSVC 运行库汇总到 `bin/win64_release`，并做完整性自检。

## 2. 关键文件

| 文件 | 作用 |
|---|---|
| `CMakeLists.txt` | 顶层依赖发现（`find_package(Qt6 ...)`、`find_path/find_library` 查找 OSG/Assimp/GDAL）、目标链接、部署与打包 |
| `CMakePresets.json` | VS2022 x64 / Ninja Release 等预设，注入 `QTDIR`、`OSG_ROOT`、`MODELVIEWER_BUILD_TESTS` |
| `.github/workflows/ci.yml` | CI 中用 vcpkg + Qt 官方安装动作拉取依赖并构建测试 |
| `cmake/PackageRuntime.cmake` | 便携包组装与必需文件校验 |
| `resources/resources.qrc` | Qt 资源清单（图标、QSS 样式表） |
| `translations/*.ts` | Qt Linguist 翻译源，由 `qt_create_translation` 生成 `.qm` 嵌入二进制 |

## 3. 架构与约定

### 3.1 依赖分层与可见性
- `modelviewer_core`：静态库，`PUBLIC` 暴露 Qt Core/Gui/Widgets/OpenGL/OpenGLWidgets，`PRIVATE` 链接 OSG 各组件、OpenThreads、Assimp、GDAL；头文件目录通过 `target_include_directories` 的 PUBLIC/PRIVATE 区分，避免把 OSG/Assimp/GDAL 头泄漏给下游。
- `modelviewer_render`：仅依赖 Qt + OSG，不依赖 core/loader，便于单测复用。
- `modelviewer_ui`：依赖 `modelviewer_core` + `modelviewer_render`，额外链接 Qt Svg/Xml。
- 可执行目标 `PicModelViewerTool` 只链接 `modelviewer_ui`，形成清晰的单向依赖图。

### 3.2 版本来源
- **Qt**：版本号硬编码在 CI 的 `install-qt-action` 参数 `version: '6.8.3'`；项目内通过 `PROJECT_VERSION 1.7.2` 定义应用版本，并通过 `MODELVIEWER_VERSION` 编译宏传入代码。
- **OSG / Assimp / GDAL**：无独立版本字段，版本由 `3rdparty/<pkg>` 目录内容或 vcpkg 安装的包决定；CI 中通过 `-DOSG_ROOT=$dep -DASSIMP_ROOT=$dep -DGDAL_ROOT=$dep` 指向 vcpkg 安装根。
- **MSVC 运行时**：通过 `InstallRequiredSystemLibraries` 推导 `CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS`，再传给 `PackageRuntime.cmake` 的 `VC_RUNTIME_LIBS`。

### 3.3 调试/Release 双配置处理
- OSG 各库名按 Debug/Release 后缀（`osg`/`osgd` 等）分别 `find_library`，再用 generator expression `$<IF:$<CONFIG:...>>` 选择；Assimp 同理（`assimp-vc143-mt` / `assimp-vc143-mtd`）。
- 运行时部署时，`modelviewer_deploy_runtime` 会拷贝 `${OSG_BIN_DIR}/*.dll` 与 `${ASSIMP_BIN_DIR}/assimp-vc143-mt.dll` 等，`PackageRuntime.cmake` 显式排除 `_debug_dlls` 列表中的 `*d.dll` 变体。

### 3.4 翻译资源
- `translations/*.ts` 是受版本管理的源；`qt_create_translation` 生成 `.qm` 到构建目录，再通过自定义函数 `modelviewer_embed_translations` 以 `:/translations/ModelViewer_xx.qm` 别名嵌入资源。若环境缺少 LinguistTools，回退到源码目录已提交的 `.qm`，保证界面翻译不失效。

### 3.5 便携包约束
- `PackageRuntime.cmake` 末尾列出 `_required_files`（`PicModelViewerTool.exe`、`platforms/qwindows.dll`、`Qt6Core.dll`、`Qt6Widgets.dll`、`osg.dll`、`osgDB.dll`、`gdal.dll`、`proj_9.dll`、`qhull_r.dll`、`tinyxml2.dll`、`gif.dll`、`gdal-data/gdalvrt.xsd`、`proj-data/proj.db`），任一缺失即 `FATAL_ERROR`，构成发布包的硬性约束。

## 4. 约定与约束

- **依赖发现入口**：所有第三方路径必须通过 `-D` 缓存变量或同名环境变量提供（`QTDIR`、`OSG_ROOT`、`ASSIMP_ROOT`、`GDAL_ROOT`），否则 `find_package`/`find_library` 失败并给出 `message(FATAL_ERROR ...)` 提示。
- **Qt 模块**：必须包含 `Core Gui Widgets OpenGL OpenGLWidgets Xml Svg`；可选 `LinguistTools Test`（`QUIET`）。
- **警告策略**：MSVC 下启用 `/utf-8 /permissive- /W4` 并屏蔽大量第三方噪声（`/wd4100 /wd4099 /wd4458`）；非 MSVC 使用 `-Wall -Wextra`；`MODELVIEWER_WARNINGS_AS_ERRORS=ON` 时才开启 `/WX` / `-Werror`。
- **C++ 标准**：强制 `CMAKE_CXX_STANDARD 17`，`CMAKE_CXX_STANDARD_REQUIRED ON`，关闭扩展。
- **AUTOMOC/AUTORCC/AUTOUIC**：全部打开，Qt 元对象、资源、UI 自动处理。
- **测试开关**：`MODELVIEWER_BUILD_TESTS` 控制是否 `enable_testing()` 并 `add_subdirectory(tests)`，且要求 `TARGET Qt6::Test` 存在。
- **Windows 部署**：POST_BUILD 阶段调用 `windeployqt`（可用时）并复制 OSG/Assimp/GDAL DLL、插件目录、`gdal-data`/`proj-data`；`package_runtime` 目标最终产出 `bin/win64_release`。
- **CI 行为**：`hygiene` job 仅对变更的 C++ 文件运行 `clang-format --dry-run --Werror --style=file`；`build-test` job 跳过需要真实 GPU 的用例（`-E "^(Loader|Render|Viewers|NodeEditor|MainWindow)$"`），这些用例需在本地带 GPU 的机器上运行。
- **vcpkg 缓存**：CI 将 `.vcpkg-cache` 与 `C:/vcpkg/installed` 作为 actions/cache 键，key 基于 `hashFiles('.github/workflows/ci.yml')`，确保依赖二进制跨构建稳定复用。
