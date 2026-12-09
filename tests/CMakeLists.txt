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

# 端到端管线：真实模型/矢量/栅格文件 → 加载器 / 转换器
qt_add_executable(tst_pipeline tst_pipeline.cpp)
target_link_libraries(tst_pipeline PRIVATE modelviewer_core Qt6::Test)
# 用例内直接用 GDAL C++ API 造一张 GeoTIFF 作为栅格输入
target_include_directories(tst_pipeline PRIVATE ${GDAL_INCLUDE_DIR})
add_test(NAME Pipeline COMMAND tst_pipeline)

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

set_tests_properties(FormatRegistry PathUtils SettingsService Pipeline PROPERTIES
    ENVIRONMENT "${_mv_test_env}"
    ENVIRONMENT_MODIFICATION "${_mv_path_mods}"
)
