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

set_tests_properties(FormatRegistry PathUtils SettingsService PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
