---
kind: build_system
name: CMake 构建编排与 Qt/OSG/GDAL 依赖部署
category: build_system
scope:
    - '**'
source_files:
    - CMakeLists.txt
    - CMakePresets.json
    - .github/workflows/ci.yml
    - cmake/PackageRuntime.cmake
    - tests/CMakeLists.txt
---

## 1. 构建系统总览

项目使用 **CMake 3.21+** 作为唯一构建入口，顶层 `CMakeLists.txt` 统一编排三层静态库（`modelviewer_core`、`modelviewer_render`、`modelviewer_ui`）、主程序 `PicModelViewerTool`、Qt 资源与翻译、可选单元测试以及 Windows 便携发布包。CI 通过 GitHub Actions 在 `windows-latest` 上以 Visual Studio 17 2022 生成器完成配置、编译与 ctest 运行。

## 2. 关键文件

- `CMakeLists.txt`：项目根 CMake 脚本，定义版本 `1.7.2`、全局编译选项、第三方依赖查找、三层静态库、可执行程序、翻译嵌入、运行时部署、安装规则与测试子目录。
- `CMakePresets.json`：提供 `base` / `vs2022` / `vs2022-tests` / `ninja-release` configure preset 及对应的 build/test preset，默认输出到 `build/<presetName>`。
- `.github/workflows/ci.yml`：触发分支为 `main` 的 push 与 PR；包含 `hygiene`（clang-format + 尾空白检查）和 `build-test`（vcpkg 装 OSG/Assimp/GDAL，install-qt-action 装 Qt 6.8.3，cmake 配置后 Release 并行构建并 ctest）两个 job。
- `cmake/PackageRuntime.cmake`：独立 CMake 脚本，由 `package_runtime` 自定义目标调用，把 exe、DLL、Qt 插件、OSG 插件、GDAL/PROJ 数据、MSVC 运行库汇总到 `bin/win64_release` 并做完整性自检。
- `tests/CMakeLists.txt`：基于 QtTest 的测试注册表，按模块拆分为多个 `tst_*` 可执行目标，并通过 `add_test` 注册到 ctest。

## 3. 架构与约定

### 3.1 分层静态库
- `modelviewer_core`：无 UI 依赖的核心库，链接 Qt Core/Gui/Widgets/OpenGL/OpenGLWidgets 以及 OSG、Assimp、GDAL。
- `modelviewer_render`：仅依赖 Qt + OSG，与数据加载/业务逻辑解耦，便于单测复用。
- `modelviewer_ui`：UI 层，PUBLIC 依赖前两者，PRIVATE 链接 Qt Svg/Xml。
- 三者均通过 `target_include_directories(... PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)` 暴露 `src/` 头目录。

### 3.2 第三方依赖发现策略
- Qt6：通过 `-DQTDIR=<路径>` 或环境变量 `QTDIR` 注入 `CMAKE_PREFIX_PATH`，`find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Xml Svg)`，LinguistTools/Test 用 QUIET。
- OpenSceneGraph：`-DOSG_ROOT` 或 `OSG_ROOT` 环境变量，手工 `find_path` + `find_library` 分别取 Debug/Release 库名（如 `osg`/`osgd`），并用 generator expression `$<IF:$<CONFIG:...>>` 自动切换。
- Assimp：默认从 `${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/assimp` 查找，Debug 缺失时回退到 Release 库。
- GDAL：默认从 `${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/gdal` 查找，同时导出 `GDAL_DATA_DIR` / `PROJ_DATA_DIR`。
- 所有第三方路径均可通过 `-D` 参数覆盖，未找到时 `message(FATAL_ERROR ...)` 终止配置。

### 3.3 多配置与构建类型
- 若未指定 `CMAKE_BUILD_TYPE` 且非多配置生成器，则强制 `Release`。
- MSVC 下启用 `/utf-8 /permissive- /W4` 并屏蔽若干噪声警告（C4100/C4099/C4458），`MODELVIEWER_WARNINGS_AS_ERRORS` 开启 `/WX`；GCC/Clang 下启用 `-Wall -Wextra`，同样支持 `-Werror`。
- C++ 标准固定为 C++17，关闭扩展。

### 3.4 翻译与资源
- `translations/*.ts` 通过 `qt_create_translation` 生成 `.qm`，再通过 `modelviewer_embed_translations()` 函数以 `:/translations/ModelViewer_xx.qm` 别名方式 `qt_add_resources` 嵌入可执行文件；若无 Linguist 则回退到源码目录已提交的 `.qm`。
- `.ts` 被显式加入 stamp 依赖，避免手工修改 `.ts` 不触发重新生成。
- Windows 下通过 `configure_file(resources/app.rc.in)` 生成 `app.rc`，嵌入图标与版本信息，并关闭链接器自动清单以避免重复 MANIFEST。

### 3.5 运行时部署（Windows）
- `modelviewer_deploy_runtime(<target>)` 在 POST_BUILD 阶段复制 OSG DLL、`osgPlugins-*` 目录、Assimp DLL、GDAL 及其传递依赖 DLL 列表（`gdal.dll`、`proj_9.dll`、`geos*.dll`、`sqlite3.dll`、`libpng16.dll`、`jpeg62.dll`、`openjp2.dll`、`netcdf.dll`、`hdf5*`、`libcurl.dll`、`libexpat.dll`、`libxml2.dll`、`libssl-3-x64.dll`、`libcrypto-3-x64.dll`、`zlib1.dll`、`zstd.dll`、`liblzma.dll`、`libwebp.dll`、`libsharpyuv.dll`、`freexl-1.dll`、`json-c.dll`、`iconv-2.dll`、`charset-1.dll`、`Lerc.dll`、`aec.dll`、`szip.dll`、`deflate.dll`、`bz2.dll`、`brotli*.dll`、`spatialite.dll`、`minizip.dll`、`pcre2-8.dll`、`qhull_r.dll`、`gif.dll`、`tinyxml2.dll`、`libpq.dll`）以及 `gdal-data` / `proj-data` 目录。
- 若存在 `windeployqt`，则追加 `--no-translations --no-system-d3d-compiler --no-opengl-sw` 调用。
- `package_runtime` 自定义目标调用 `cmake/PackageRuntime.cmake`，从 `SOURCE_DIR`（exe 所在目录）筛选出发布所需的最小集合到 `DEST_DIR`（默认 `bin/win64_release`），排除 `tst_*` 与 `vc_redist*` 可执行文件、调试版 DLL（显式列举 `*d.dll` 列表）、`.pdb/.lib/.exp/.ilk` 符号文件，并校验必需文件（`PicModelViewerTool.exe`、`platforms/qwindows.dll`、`Qt6Core.dll`、`Qt6Widgets.dll`、`osg.dll`、`osgDB.dll`、`gdal.dll`、`proj_9.dll`、`qhull_r.dll`、`tinyxml2.dll`、`gif.dll`、`gdal-data/gdalvrt.xsd`、`proj-data/proj.db`，以及可选的 `vcruntime140.dll` 与 `osgPlugins-*/osgdb_*.dll`），缺失则 `FATAL_ERROR`。

### 3.6 安装规则
- `include(GNUInstallDirs)` 后安装 `PicModelViewerTool` 到 `CMAKE_INSTALL_BINDIR`；Windows 下额外 `install(DIRECTORY "${MODELVIEWER_PACKAGE_DIR}/")`，带 `OPTIONAL` 允许尚未生成便携包。

### 3.7 测试体系
- 顶层 `option(MODELVIEWER_BUILD_TESTS ON)` 控制是否 `enable_testing()` 并 `add_subdirectory(tests)`。
- 每个用例是独立的 `qt_add_executable(tst_xxx ...)` + `add_test(NAME xxx COMMAND tst_xxx)`，共享 `FeatureTestBase.h` / `FeatureTestSupport.h` 夹具。
- 无需 GPU 的用例设置 `ENVIRONMENT="QT_QPA_PLATFORM=offscreen"` 并前置 `Path` 指向 `QTDIR/bin`、`OSG_BIN_DIR`、`ASSIMP_BIN_DIR`、`GDAL_BIN_DIR`，同时设置 `GDAL_DATA` / `PROJ_LIB` / `PROJ_DATA`。
- 需要真实窗口/GL 上下文的用例（Loader/Render/Viewers/NodeEditor/MainWindow）不设置 offscreen，并在 CI 中通过 `ctest -E "^(Loader|Render|Viewers|NodeEditor|MainWindow)$"` 排除。
- `ModelConverter` 超时设为 300s，功能用例 900s。

## 4. 约定与约束

- **C++ 标准**：强制 C++17（`CMAKE_CXX_STANDARD 17` + `REQUIRED` + `OFF` extensions），见 `CMakeLists.txt:12-14`。
- **编译器警告**：MSVC 默认 `/W4`，GCC/Clang 默认 `-Wall -Wextra`；`MODELVIEWER_WARNINGS_AS_ERRORS` 开关决定是否 `-Werror`/`/WX`，见 `CMakeLists.txt:38-48`。
- **第三方依赖必须显式指定**：OSG 缺省报错提示 `-DOSG_ROOT=...` 或 `OSG_ROOT` 环境变量；Assimp/GDAL 缺省从 `3rdparty/` 查找，找不到即 `FATAL_ERROR`，见 `CMakeLists.txt:87-91,115-117,131-134`。
- **版本号来源**：`project(PicModelViewerTool VERSION 1.7.2)`，并通过 `MODELVIEWER_VERSION` 编译定义注入应用，见 `CMakeLists.txt:3-7,424-426`。
- **输出目录**：可执行产物统一输出到 `${CMAKE_BINARY_DIR}/bin`，名称固定为 `PicModelViewerTool`，见 `CMakeLists.txt:428-431`。
- **Qt 资源与翻译**：`.ts` 变更需重新 release 才能生效，已通过 `add_custom_command(OUTPUT ... APPEND DEPENDS "${_ts}")` 补齐依赖，见 `CMakeLists.txt:352-364`。
- **Windows 清单**：DPI 感知清单必须随 exe 嵌入，否则高缩放比例窗口会被放大到屏幕外；同时关闭链接器自动清单避免 CVTRES 报重复 MANIFEST，见 `CMakeLists.txt:379-387,433-437`。
- **便携包不可少文件**：`cmake/PackageRuntime.cmake` 末尾对必需文件列表做存在性检查，任一缺失即 `FATAL_ERROR`，见 `cmake/PackageRuntime.cmake:117-154`。
- **CI 行为**：`hygiene` job 只检查本次改动涉及的 C++ 文件（`git diff --name-only BASE...HEAD`），`build-test` job 使用 vcpkg 安装 openscenegraph:x64-windows、assimp:x64-windows、gdal:x64-windows，Qt 6.8.3 win64_msvc2022_64，并以 `-DMODELVIEWER_BUILD_TESTS=ON` 配置后 `cmake --build build --config Release --parallel`，最后 `ctest -E "^(Loader|Render|Viewers|NodeEditor|MainWindow)$"`，见 `.github/workflows/ci.yml:17-72,77-135`。
- **Preset 约定**：VS2022 preset 默认 `binaryDir` 为 `build/vs2022`，tests preset 为 `build/vs2022-tests`，Ninja preset 为 `build/ninja-release`，见 `CMakePresets.json:8-46`。
