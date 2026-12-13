cmake_minimum_required(VERSION 3.21)

project(PicModelViewerTool
    VERSION 1.7.2
    DESCRIPTION "Universal viewer for 3D models, images, rasters and vectors"
    LANGUAGES CXX
)

# ===========================================================================
# 全局编译设置
# ===========================================================================
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

option(MODELVIEWER_BUILD_TESTS "Build unit tests (requires Qt6 Test)" ON)
option(MODELVIEWER_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# MSVC 下源码含中文注释，必须按 UTF-8 解析
if(MSVC)
    # /W1（cl.exe 默认）几乎不报任何问题，提到 /W4 才能暴露 C4267（size_t→int）、
    # C4244 这类在 64 位下真实存在的隐患。第三方头（OSG/Assimp/GDAL/Qt）也在这个
    # 范围内，因此 /WX 仍保持可选，不开默认。
    # /wd4100：大量 Qt/OSG 虚函数重写并不使用全部形参，属噪声。
    # /wd4099：第三方头里 class/struct 同名混用（OSG 自身），无法修。
    # /wd4458：Qt 的 QWidget 有私有成员 data，界面代码里的局部变量 data 会遮蔽它，
    #           实际不会访问基类成员，改名收益低。C4456（遮蔽上一个局部变量）保留。
    add_compile_options(/utf-8 /permissive- /W4 /wd4100 /wd4099 /wd4458)
    if(MODELVIEWER_WARNINGS_AS_ERRORS)
        add_compile_options(/WX)
    endif()
    add_compile_definitions(_USE_MATH_DEFINES WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
else()
    add_compile_options(-Wall -Wextra)
    if(MODELVIEWER_WARNINGS_AS_ERRORS)
        add_compile_options(-Werror)
    endif()
endif()

# ===========================================================================
# 依赖：所有第三方路径都可通过 -D 参数或环境变量覆盖
# ===========================================================================
# ---- Qt6 ----
set(QTDIR "" CACHE PATH "Qt6 安装根目录（包含 lib/cmake/Qt6）")
if(NOT QTDIR AND DEFINED ENV{QTDIR})
    set(QTDIR "$ENV{QTDIR}")
endif()
if(QTDIR)
    list(PREPEND CMAKE_PREFIX_PATH "${QTDIR}")
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Xml Svg)
find_package(Qt6 QUIET COMPONENTS LinguistTools Test)

# ---- OpenSceneGraph ----
set(OSG_ROOT "" CACHE PATH "OpenSceneGraph 安装根目录（包含 include/ lib/ bin/）")
if(NOT OSG_ROOT AND DEFINED ENV{OSG_ROOT})
    set(OSG_ROOT "$ENV{OSG_ROOT}")
endif()

find_path(OSG_INCLUDE_DIR NAMES osg/Node
    HINTS "${OSG_ROOT}/include" "${OSG_ROOT}/include/osg"
    PATH_SUFFIXES osg include)
find_library(OSG_LIBRARY_RELEASE           NAMES osg        HINTS "${OSG_ROOT}/lib")
find_library(OSG_LIBRARY_DEBUG             NAMES osgd       HINTS "${OSG_ROOT}/lib")
find_library(OSGDB_LIBRARY_RELEASE         NAMES osgDB      HINTS "${OSG_ROOT}/lib")
find_library(OSGDB_LIBRARY_DEBUG           NAMES osgDBd     HINTS "${OSG_ROOT}/lib")
find_library(OSGGA_LIBRARY_RELEASE         NAMES osgGA      HINTS "${OSG_ROOT}/lib")
find_library(OSGGA_LIBRARY_DEBUG           NAMES osgGAd     HINTS "${OSG_ROOT}/lib")
find_library(OSGUTIL_LIBRARY_RELEASE       NAMES osgUtil    HINTS "${OSG_ROOT}/lib")
find_library(OSGUTIL_LIBRARY_DEBUG         NAMES osgUtild   HINTS "${OSG_ROOT}/lib")
find_library(OSGVIEWER_LIBRARY_RELEASE     NAMES osgViewer  HINTS "${OSG_ROOT}/lib")
find_library(OSGVIEWER_LIBRARY_DEBUG       NAMES osgViewerd HINTS "${OSG_ROOT}/lib")
find_library(OPENTHREADS_LIBRARY_RELEASE   NAMES OpenThreads  HINTS "${OSG_ROOT}/lib")
find_library(OPENTHREADS_LIBRARY_DEBUG     NAMES OpenThreadsd HINTS "${OSG_ROOT}/lib")

if(NOT OSG_INCLUDE_DIR OR NOT OSG_LIBRARY_RELEASE)
    message(FATAL_ERROR
        "未找到 OpenSceneGraph。请使用 -DOSG_ROOT=<安装目录> 或设置环境变量 OSG_ROOT。\n"
        "例如： cmake -S . -B build -DOSG_ROOT=D:/OSG")
endif()
if(NOT OSG_ROOT)
    get_filename_component(OSG_ROOT "${OSG_INCLUDE_DIR}/.." ABSOLUTE)
endif()
set(OSG_LIB_DIR "${OSG_ROOT}/lib")
set(OSG_BIN_DIR "${OSG_ROOT}/bin")

# 多配置生成器下自动在 Debug/Release 之间切换
set(OSG_LIBRARY       "$<IF:$<CONFIG:Debug>,${OSG_LIBRARY_DEBUG},${OSG_LIBRARY_RELEASE}>")
set(OSGDB_LIBRARY     "$<IF:$<CONFIG:Debug>,${OSGDB_LIBRARY_DEBUG},${OSGDB_LIBRARY_RELEASE}>")
set(OSGGA_LIBRARY     "$<IF:$<CONFIG:Debug>,${OSGGA_LIBRARY_DEBUG},${OSGGA_LIBRARY_RELEASE}>")
set(OSGUTIL_LIBRARY   "$<IF:$<CONFIG:Debug>,${OSGUTIL_LIBRARY_DEBUG},${OSGUTIL_LIBRARY_RELEASE}>")
set(OSGVIEWER_LIBRARY "$<IF:$<CONFIG:Debug>,${OSGVIEWER_LIBRARY_DEBUG},${OSGVIEWER_LIBRARY_RELEASE}>")
set(OPENTHREADS_LIBRARY "$<IF:$<CONFIG:Debug>,${OPENTHREADS_LIBRARY_DEBUG},${OPENTHREADS_LIBRARY_RELEASE}>")

# ---- Assimp（默认使用 3rdparty/ 内的预编译包）----
set(ASSIMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/assimp" CACHE PATH "Assimp 根目录（包含 include/ lib/ bin/）")
set(ASSIMP_INCLUDE_DIR "${ASSIMP_ROOT}/include")
set(ASSIMP_LIB_DIR "${ASSIMP_ROOT}/lib")
set(ASSIMP_BIN_DIR "${ASSIMP_ROOT}/bin")

find_library(ASSIMP_LIBRARY_RELEASE NAMES assimp-vc143-mt assimp HINTS "${ASSIMP_LIB_DIR}" NO_DEFAULT_PATH)
find_library(ASSIMP_LIBRARY_DEBUG   NAMES assimp-vc143-mtd      HINTS "${ASSIMP_LIB_DIR}" NO_DEFAULT_PATH)

if(NOT ASSIMP_LIBRARY_RELEASE)
    message(FATAL_ERROR "未找到 Assimp 运行库，请检查 ${ASSIMP_LIB_DIR} 或通过 -DASSIMP_ROOT=... 指定。")
endif()
if(NOT ASSIMP_LIBRARY_DEBUG)
    set(ASSIMP_LIBRARY_DEBUG "${ASSIMP_LIBRARY_RELEASE}")
endif()
set(ASSIMP_LIBRARY "$<IF:$<CONFIG:Debug>,${ASSIMP_LIBRARY_DEBUG},${ASSIMP_LIBRARY_RELEASE}>")

# ---- GDAL（默认使用 3rdparty/ 内的预编译包）----
set(GDAL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/gdal" CACHE PATH "GDAL 根目录（包含 include/ lib/ bin/ share/）")
set(GDAL_INCLUDE_DIR "${GDAL_ROOT}/include")
set(GDAL_LIB_DIR "${GDAL_ROOT}/lib")
set(GDAL_BIN_DIR "${GDAL_ROOT}/bin")
set(GDAL_DATA_DIR "${GDAL_ROOT}/share/gdal")
set(PROJ_DATA_DIR "${GDAL_ROOT}/share/proj")

find_library(GDAL_LIBRARY NAMES gdal gdal_i HINTS "${GDAL_LIB_DIR}" NO_DEFAULT_PATH)
if(NOT GDAL_LIBRARY)
    message(FATAL_ERROR "未找到 GDAL 运行库，请检查 ${GDAL_LIB_DIR} 或通过 -DGDAL_ROOT=... 指定。")
endif()

# ===========================================================================
# 源文件分组：core 静态库（无 UI 依赖）+ 可执行程序（UI 层）
# ===========================================================================
set(CORE_SOURCES
    src/commands/EditCommand.cpp
    src/core/FormatRegistry.cpp
    src/core/GdalInit.cpp
    src/core/I18nManager.cpp
    src/core/Logger.cpp
    src/core/PathUtils.cpp
    src/core/SettingsService.cpp
    src/loader/AssimpToOSGConverter.cpp
    src/loader/AsyncGdalLoader.cpp
    src/loader/AsyncModelLoader.cpp
    src/loader/GdalRasterLoader.cpp
    src/loader/GdalVectorLoader.cpp
    src/loader/ModelLoader.cpp
    src/converter/ConvertWorker.cpp
    src/converter/ImageConverter.cpp
    src/converter/ModelConverter.cpp
    src/converter/RasterConverter.cpp
    src/converter/VectorConverter.cpp
)

set(CORE_HEADERS
    src/core/FormatRegistry.h
    src/core/GdalInit.h
    src/core/GdalVectorData.h
    src/core/I18nManager.h
    src/core/Logger.h
    src/core/PathUtils.h
    src/core/SettingsService.h
    src/loader/AssimpToOSGConverter.h
    src/loader/AsyncGdalLoader.h
    src/loader/AsyncModelLoader.h
    src/loader/GdalRasterLoader.h
    src/loader/GdalVectorLoader.h
    src/loader/ModelLoader.h
    src/converter/ConvertWorker.h
    src/converter/ImageConverter.h
    src/converter/ModelConverter.h
    src/converter/RasterConverter.h
    src/converter/VectorConverter.h
    src/commands/EditCommand.h
)

# 渲染层：OSG 视口与前后处理，仅依赖 Qt + OSG，不依赖 core/loader
set(RENDER_SOURCES
    src/render/HighlightBuilder.cpp
    src/render/MeshSimplify.cpp
    src/render/OSGWidget.cpp
    src/render/PickService.cpp
    src/render/PostProcessManager.cpp
    src/render/PreProcessManager.cpp
)

set(RENDER_HEADERS
    src/render/HighlightBuilder.h
    src/render/MeasureMath.h
    src/render/MeshSimplify.h
    src/render/OSGWidget.h
    src/render/PickService.h
    src/render/PostProcessManager.h
    src/render/PreProcessManager.h
)

set(UI_SOURCES
    src/ui/BatchConvertDialog.cpp
    src/ui/ImageViewerWidget.cpp
    src/ui/LoadCoordinator.cpp
    src/ui/MainWindow.cpp
    src/ui/MainWindowFileOps.cpp
    src/ui/MainWindowMenu.cpp
    src/ui/MainWindowNav.cpp
    src/ui/MainWindowRetranslate.cpp
    src/ui/ModelInfoDock.cpp
    src/ui/NodeEditorDock.cpp
    src/ui/editor/MaterialPage.cpp
    src/ui/editor/MeshPage.cpp
    src/ui/editor/SceneOptionsPage.cpp
    src/ui/editor/TexturePage.cpp
    src/ui/editor/TransformPage.cpp
    src/ui/PostProcessDock.cpp
    src/ui/MaterialPreviewWidget.cpp
    src/ui/PreProcessDock.cpp
    src/ui/PreferencesDialog.cpp
    src/ui/RecentFiles.cpp
    src/ui/RenderOptionsBinder.cpp
    src/ui/RenderImageDialog.cpp
    src/ui/SceneTreeDock.cpp
    src/ui/SectionDock.cpp
    src/ui/ThemeController.cpp
    src/ui/ThemeIcons.cpp
    src/ui/VectorViewerWidget.cpp
    src/ui/WelcomeWidget.cpp
)

set(UI_HEADERS
    src/ui/BatchConvertDialog.h
    src/ui/ImageViewerWidget.h
    src/ui/LoadCoordinator.h
    src/ui/MainWindow.h
    src/ui/ModelInfoDock.h
    src/ui/NodeEditorDock.h
    src/ui/editor/MaterialPage.h
    src/ui/editor/MeshPage.h
    src/ui/editor/NodeEditorContext.h
    src/ui/editor/SceneOptionsPage.h
    src/ui/editor/TexturePage.h
    src/ui/editor/TransformPage.h
    src/ui/PostProcessDock.h
    src/ui/MaterialPreviewWidget.h
    src/ui/PreProcessDock.h
    src/ui/PreferencesDialog.h
    src/ui/RecentFiles.h
    src/ui/RenderOptionsBinder.h
    src/ui/RenderImageDialog.h
    src/ui/SceneTreeDock.h
    src/ui/SectionDock.h
    src/ui/ThemeController.h
    src/ui/ThemeIcons.h
    src/ui/VectorViewerWidget.h
    src/ui/WelcomeWidget.h
)

# ===========================================================================
# 静态核心库
# ===========================================================================
add_library(modelviewer_core STATIC ${CORE_SOURCES} ${CORE_HEADERS})

target_include_directories(modelviewer_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    PRIVATE
        ${OSG_INCLUDE_DIR}
        ${ASSIMP_INCLUDE_DIR}
        ${GDAL_INCLUDE_DIR}
)

target_link_libraries(modelviewer_core
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::OpenGL
        Qt6::OpenGLWidgets
    PRIVATE
        Qt6::Xml
        ${OSG_LIBRARY}
        ${OSGDB_LIBRARY}
        ${OSGGA_LIBRARY}
        ${OSGUTIL_LIBRARY}
        ${OSGVIEWER_LIBRARY}
        ${OPENTHREADS_LIBRARY}
        ${ASSIMP_LIBRARY}
        ${GDAL_LIBRARY}
)

# 第三方头文件目录需要传递给使用方（EditCommand.h 等公共头文件间接引用 OSG）
target_include_directories(modelviewer_core
    PUBLIC
        ${OSG_INCLUDE_DIR}
)

# ===========================================================================
# 渲染静态库：与数据加载/业务逻辑解耦，便于单测与后续复用
# ===========================================================================
add_library(modelviewer_render STATIC ${RENDER_SOURCES} ${RENDER_HEADERS})

target_include_directories(modelviewer_render
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${OSG_INCLUDE_DIR}
)

target_link_libraries(modelviewer_render
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::OpenGL
        Qt6::OpenGLWidgets
    PRIVATE
        ${OSG_LIBRARY}
        ${OSGDB_LIBRARY}
        ${OSGGA_LIBRARY}
        ${OSGUTIL_LIBRARY}
        ${OSGVIEWER_LIBRARY}
        ${OPENTHREADS_LIBRARY}
)

# ===========================================================================
# UI 静态库：主程序与自动化测试（tst_features）共用同一套界面代码
# ===========================================================================
add_library(modelviewer_ui STATIC ${UI_SOURCES} ${UI_HEADERS})

target_link_libraries(modelviewer_ui
    PUBLIC
        modelviewer_core
        modelviewer_render
    PRIVATE
        Qt6::Svg
        Qt6::Xml
)

# ===========================================================================
# 翻译
# ===========================================================================
set(TS_FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/translations/ModelViewer_zh_CN.ts
    ${CMAKE_CURRENT_SOURCE_DIR}/translations/ModelViewer_en.ts
)

set(QM_FILES "")
if(Qt6LinguistTools_FOUND)
    qt_create_translation(QM_FILES ${CMAKE_CURRENT_SOURCE_DIR}/src ${TS_FILES})
    message(STATUS "翻译文件将重新生成：${QM_FILES}")

    # qt_create_translation 生成的 .qm 只依赖 lupdate 的 stamp 文件，而 stamp 仅
    # 在源码变化时更新：手工修改 .ts（补翻译）不会触发 lrelease，嵌进程序的仍是
    # 旧 .qm，界面上的新字符串始终显示英文。把 .ts 本身补进 .qm 的依赖后，
    # 「改 .ts → 重新 release → 重新 rcc」才会真正生效。
    foreach(_ts IN LISTS TS_FILES)
        get_filename_component(_ts_name "${_ts}" NAME)
        string(REGEX REPLACE "\\.[^.]*$" "" _ts_stem "${_ts_name}")
        set(_qm "${CMAKE_CURRENT_BINARY_DIR}/${_ts_stem}.qm")
        if(_qm IN_LIST QM_FILES)
            add_custom_command(OUTPUT "${_qm}" APPEND DEPENDS "${_ts}")
        endif()
    endforeach()
endif()

# ===========================================================================
# 可执行程序
# ===========================================================================
set(APP_SOURCES
    src/main.cpp
    resources/resources.qrc
)

# Windows 图标 / 版本资源
if(WIN32)
    string(REPLACE "." "," APP_VERSION_COMMA "${PROJECT_VERSION}")
    set(APP_VERSION "${PROJECT_VERSION}")
    set(APP_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/app.ico")
    # DPI 感知清单必须随 exe 一起嵌入，否则 Windows 会按 DPI 不敏感方式
    # 位图缩放窗口，高缩放比例下窗口被放大到屏幕外
    set(APP_MANIFEST_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.manifest")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/app.rc"
        @ONLY
    )
    list(APPEND APP_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
endif()

qt_add_executable(PicModelViewerTool ${APP_SOURCES})

# 翻译资源：直接把 qt_create_translation 生成到构建目录的 .qm 编进目标，
# 运行时仍按 :/translations/ModelViewer_xx.qm 取用。这样既不需要手动
# lrelease，也不会在构建过程中回写受版本管理的 translations/ 目录。
# 若环境里没有 Qt Linguist（qt_create_translation 不可用），退回到源码
# 目录里已提交的 .qm，保证界面翻译不至于完全失效。
function(modelviewer_embed_translations _target)
    set(_qm_files ${QM_FILES})
    if(NOT _qm_files)
        file(GLOB _qm_files "${CMAKE_SOURCE_DIR}/translations/*.qm")
    endif()
    if(NOT _qm_files)
        message(WARNING "没有可嵌入的 .qm 翻译文件：${_target} 的多语言功能将不可用")
        return()
    endif()

    # .qm 生成在构建目录，不在目标源目录下，必须显式给资源别名，
    # 才能以 :/translations/ModelViewer_xx.qm 访问
    foreach(_qm ${_qm_files})
        get_filename_component(_qm_name "${_qm}" NAME)
        set_source_files_properties("${_qm}" PROPERTIES QT_RESOURCE_ALIAS "${_qm_name}")
    endforeach()

    qt_add_resources(${_target} "translations"
        PREFIX "/translations"
        FILES ${_qm_files}
    )
endfunction()

modelviewer_embed_translations(PicModelViewerTool)

target_link_libraries(PicModelViewerTool PRIVATE modelviewer_ui)

target_compile_definitions(PicModelViewerTool PRIVATE
    MODELVIEWER_VERSION="${PROJECT_VERSION}"
)

set_target_properties(PicModelViewerTool PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    OUTPUT_NAME "PicModelViewerTool"
)

if(MSVC)
    # 清单已由 app.rc 以资源方式嵌入（用于 DPI 感知），关闭链接器自动生成的
    # 清单，否则 CVTRES 会报告资源重复（MANIFEST/1）
    target_link_options(PicModelViewerTool PRIVATE /MANIFEST:NO)
endif()

# ===========================================================================
# 运行时部署（Windows）：DLL、OSG 插件、GDAL/PROJ 数据
# 可执行程序与需要真实第三方库的测试目标共用同一套部署逻辑。
# ===========================================================================
function(modelviewer_deploy_runtime _target)
    if(NOT WIN32)
        return()
    endif()

    file(GLOB OSG_PLUGIN_DIRS LIST_DIRECTORIES true "${OSG_BIN_DIR}/osgPlugins-*")

    set(GDAL_RUNTIME_DLLS
        gdal.dll
        proj_9.dll geos.dll geos_c.dll geotiff.dll tiff.dll
        sqlite3.dll libpng16.dll jpeg62.dll openjp2.dll
        netcdf.dll hdf5.dll hdf5_cpp.dll hdf5_hl.dll hdf5_hl_cpp.dll
        libcurl.dll libexpat.dll libxml2.dll
        libssl-3-x64.dll libcrypto-3-x64.dll
        zlib1.dll zstd.dll liblzma.dll libwebp.dll libsharpyuv.dll
        freexl-1.dll json-c.dll iconv-2.dll charset-1.dll
        Lerc.dll aec.dll szip.dll deflate.dll bz2.dll
        brotlicommon.dll brotlicdec.dll brotlienc.dll brotlidec.dll
        spatialite.dll minizip.dll pcre2-8.dll
        # gdal.dll 的delay-load 依赖：qhull（凸包）、gif、tinyxml2（netCDF
        # 内部 XML）、libpq（PostgreSQL 驱动）。缺任何一个都会在对应驱动被
        # 真正调用时弹“找不到 xxx.dll”对话框。
        qhull_r.dll gif.dll tinyxml2.dll libpq.dll
    )

    add_custom_command(TARGET ${_target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${_target}>"
        COMMENT "Preparing output directory"
    )

    # OSG / Assimp 运行库
    file(GLOB OSG_DLLS "${OSG_BIN_DIR}/*.dll")
    foreach(_dll ${OSG_DLLS})
        add_custom_command(TARGET ${_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_dll}" "$<TARGET_FILE_DIR:${_target}>/"
            COMMENT "Copying ${_dll}"
        )
    endforeach()

    foreach(_dll ${OSG_PLUGIN_DIRS})
        get_filename_component(_pluginName "${_dll}" NAME)
        add_custom_command(TARGET ${_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${_dll}" "$<TARGET_FILE_DIR:${_target}>/${_pluginName}/"
            COMMENT "Copying OSG plugins (${_pluginName})"
        )
    endforeach()

    foreach(_assimpDll assimp-vc143-mt.dll assimp-vc143-mtd.dll)
        if(EXISTS "${ASSIMP_BIN_DIR}/${_assimpDll}")
            add_custom_command(TARGET ${_target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${ASSIMP_BIN_DIR}/${_assimpDll}" "$<TARGET_FILE_DIR:${_target}>/"
                COMMENT "Copying ${_assimpDll}"
            )
        endif()
    endforeach()

    # GDAL 及传递依赖（仅拷贝真实存在的文件）
    foreach(_dll ${GDAL_RUNTIME_DLLS})
        if(EXISTS "${GDAL_BIN_DIR}/${_dll}")
            add_custom_command(TARGET ${_target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${GDAL_BIN_DIR}/${_dll}" "$<TARGET_FILE_DIR:${_target}>/"
                COMMENT "Copying ${_dll}"
            )
        endif()
    endforeach()

    # GDAL / PROJ 数据目录
    if(EXISTS "${GDAL_DATA_DIR}")
        add_custom_command(TARGET ${_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${GDAL_DATA_DIR}"
                "$<TARGET_FILE_DIR:${_target}>/gdal-data/"
            COMMENT "Copying GDAL data"
        )
    endif()
    if(EXISTS "${PROJ_DATA_DIR}")
        add_custom_command(TARGET ${_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJ_DATA_DIR}"
                "$<TARGET_FILE_DIR:${_target}>/proj-data/"
            COMMENT "Copying PROJ data"
        )
    endif()

    # Qt 运行库：windeployqt 可用时自动部署
    # 注：VC 运行库不在这里部署——windeployqt 只会拷 25MB 的 vc_redist 安装包，
    # 而 package_runtime 会从编译器安装目录直接拷运行库 DLL（见下方便携包）
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${QTDIR}/bin")
    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET ${_target} POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                --no-translations --no-system-d3d-compiler --no-opengl-sw
                "$<TARGET_FILE:${_target}>"
            COMMENT "Running windeployqt"
        )
    endif()
endfunction()

if(WIN32)
    modelviewer_deploy_runtime(PicModelViewerTool)
endif()

# ===========================================================================
# 便携发布包：把主程序与全部运行时依赖汇总到 bin/win64_release
# ===========================================================================
# 该目录可整体拷贝到未装 Qt / OSG / GDAL / VC++ 运行库的机器直接运行。
# 生成命令： cmake --build build --config Release --target package_runtime
set(MODELVIEWER_PACKAGE_DIR "${CMAKE_BINARY_DIR}/bin/win64_release" CACHE PATH
    "便携发布包输出目录")

if(WIN32)
    # 从编译器安装目录推导 MSVC 可再发行 DLL 列表（vcruntime140 / msvcp140 等）
    include(InstallRequiredSystemLibraries)
    set(_mv_vc_runtime "")
    if(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
        string(REPLACE ";" "|" _mv_vc_runtime "${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS}")
    endif()

    set(_mv_package_args
        "-DSOURCE_DIR=$<TARGET_FILE_DIR:PicModelViewerTool>"
        "-DDEST_DIR=${MODELVIEWER_PACKAGE_DIR}"
    )
    if(_mv_vc_runtime)
        list(APPEND _mv_package_args "-DVC_RUNTIME_LIBS=${_mv_vc_runtime}")
    endif()

    add_custom_target(package_runtime
        COMMAND ${CMAKE_COMMAND} ${_mv_package_args}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PackageRuntime.cmake"
        DEPENDS PicModelViewerTool
        COMMENT "组装便携发布包 -> bin/win64_release"
        VERBATIM
    )
endif()

# ===========================================================================
# 安装 / 打包
# ===========================================================================
include(GNUInstallDirs)

install(TARGETS PicModelViewerTool
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# 安装时整体拷贝便携包内容（由 package_runtime 目标生成，可能尚未生成）
if(WIN32)
    install(DIRECTORY "${MODELVIEWER_PACKAGE_DIR}/"
        DESTINATION ${CMAKE_INSTALL_BINDIR}
        USE_SOURCE_PERMISSIONS
        OPTIONAL
    )
endif()

# ===========================================================================
# 单元测试（可选）
# ===========================================================================
if(MODELVIEWER_BUILD_TESTS AND TARGET Qt6::Test)
    enable_testing()
    add_subdirectory(tests)
endif()
