# ===========================================================================
# QTest 单元测试（-DMODELVIEWER_BUILD_TESTS=ON 时启用）
# ===========================================================================
set(CMAKE_AUTOMOC ON)

qt_add_executable(tst_formatregistry tst_formatregistry.cpp)
target_link_libraries(tst_formatregistry PRIVATE modelviewer_core Qt6::Test)
add_test(NAME FormatRegistry COMMAND tst_formatregistry)

qt_add_executable(tst_pathutils tst_pathutils.cpp)
target_link_libraries(tst_pathutils PRIVATE modelviewer_core Qt6::Test)
add_test(NAME PathUtils COMMAND tst_pathutils)

qt_add_executable(tst_settingsservice tst_settingsservice.cpp)
target_link_libraries(tst_settingsservice PRIVATE modelviewer_core Qt6::Test)
add_test(NAME SettingsService COMMAND tst_settingsservice)

# 日志落盘器注入：不碰真实日志文件即可验证 Sink 行为
qt_add_executable(tst_logger tst_logger.cpp)
target_link_libraries(tst_logger PRIVATE modelviewer_core Qt6::Test)
add_test(NAME Logger COMMAND tst_logger)

# 端到端管线：真实模型/矢量/栅格文件 → 加载器 / 转换器
qt_add_executable(tst_pipeline tst_pipeline.cpp)
target_link_libraries(tst_pipeline PRIVATE modelviewer_core Qt6::Test)
# 用例内直接用 GDAL C++ API 造一张 GeoTIFF 作为栅格输入
target_include_directories(tst_pipeline PRIVATE ${GDAL_INCLUDE_DIR})
add_test(NAME Pipeline COMMAND tst_pipeline)

# 场景导出：格式列表来自运行时 OSG 插件与 Assimp 导出器，每种格式都要真能写盘
qt_add_executable(tst_modelconverter tst_modelconverter.cpp)
target_link_libraries(tst_modelconverter PRIVATE modelviewer_core Qt6::Test)
add_test(NAME ModelConverter COMMAND tst_modelconverter)
set_tests_properties(ModelConverter PROPERTIES TIMEOUT 300)

# 功能级自动化测试：需要真实 OpenGL 上下文（QOpenGLWidget），因此不能
# 使用 offscreen 平台。用例按模块拆成独立可执行文件，共享 FeatureTestBase
# 夹具与 FeatureTestSupport 工具头，各自注册为独立的 ctest 用例。
set(_mv_feature_tests
    tst_loader:Loader
    tst_render:Render
    tst_viewers:Viewers
    tst_nodeeditor:NodeEditor
    tst_mainwindow:MainWindow
)

set(_mv_feature_test_names)
foreach(_pair IN LISTS _mv_feature_tests)
    string(REPLACE ":" ";" _parts "${_pair}")
    list(GET _parts 0 _target)
    list(GET _parts 1 _name)

    qt_add_executable(${_target} ${_target}.cpp
        FeatureTestBase.h
        FeatureTestSupport.h
        ${CMAKE_SOURCE_DIR}/resources/resources.qrc)
    # 翻译资源取自构建产物 .qm（与主程序一致），不再依赖源码目录
    modelviewer_embed_translations(${_target})
    target_link_libraries(${_target} PRIVATE modelviewer_ui Qt6::Test)
    # 用例内直接用 GDAL C++ API 造一张 GeoTIFF（栅格异步加载）
    target_include_directories(${_target} PRIVATE ${GDAL_INCLUDE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME ${_name} COMMAND ${_target})
    set_tests_properties(${_name} PROPERTIES TIMEOUT 900)
    list(APPEND _mv_feature_test_names ${_name})
endforeach()

# 该用例直接引用 OSG/GDAL 运行库，运行时需能找到 DLL 与 osgDB 插件：
# 把依赖目录前置到 Path（Windows 变量名大小写敏感，必须是 Path 而非 PATH）
set(_mv_path_mods
    "Path=path_list_prepend:${QTDIR}/bin"
    "Path=path_list_prepend:${OSG_BIN_DIR}"
    "Path=path_list_prepend:${ASSIMP_BIN_DIR}"
    "Path=path_list_prepend:${GDAL_BIN_DIR}"
    "OSG_LIBRARY_PATH=set:${OSG_BIN_DIR}"
)

# 一个字符串里用分号分隔多个环境变量（每个属性只能接收一个参数）
set(_mv_test_env
    "QT_QPA_PLATFORM=offscreen"
    "GDAL_DATA=${GDAL_ROOT}/share/gdal"
    "PROJ_LIB=${GDAL_ROOT}/share/proj"
    "PROJ_DATA=${GDAL_ROOT}/share/proj"
)

# 需要真实窗口/GL 上下文的用例不能设置 offscreen 平台
set(_mv_test_env_gui
    "GDAL_DATA=${GDAL_ROOT}/share/gdal"
    "PROJ_LIB=${GDAL_ROOT}/share/proj"
    "PROJ_DATA=${GDAL_ROOT}/share/proj"
)

set_tests_properties(FormatRegistry PathUtils SettingsService Logger Pipeline ModelConverter PROPERTIES
    ENVIRONMENT "${_mv_test_env}"
    ENVIRONMENT_MODIFICATION "${_mv_path_mods}"
)

set_tests_properties(${_mv_feature_test_names} PROPERTIES
    ENVIRONMENT "${_mv_test_env_gui}"
    ENVIRONMENT_MODIFICATION "${_mv_path_mods}"
)

# 网格焊接/简化：纯几何操作，直接覆盖 modelviewer_render 中的 MeshSimplify
qt_add_executable(tst_meshops tst_meshops.cpp)
target_link_libraries(tst_meshops PRIVATE modelviewer_render Qt6::Test)
add_test(NAME MeshOps COMMAND tst_meshops)
set_tests_properties(MeshOps PROPERTIES
    ENVIRONMENT "${_mv_test_env}"
    ENVIRONMENT_MODIFICATION "${_mv_path_mods}"
)
