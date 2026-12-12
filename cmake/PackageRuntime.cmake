# ===========================================================================
# 便携包组装脚本
#
# 主程序构建后的 POST_BUILD 已把 OSG / Assimp / GDAL / Qt 运行库复制到
# $<TARGET_FILE_DIR>（即 bin/Release），那里同时也是开发和跑测试的目录，
# 会混入测试产物与调试版 DLL。本脚本从中挑出发布所需的最小集合，汇总到
# bin/win64_release，使该目录可以整体拷贝到其它机器直接运行。
#
# 调用方式（由 package_runtime 目标触发）：
#   cmake -DSOURCE_DIR=<exe 所在目录> -DDEST_DIR=<目标目录>
#         [-DVC_RUNTIME_LIBS=<a|b|c>] -P cmake/PackageRuntime.cmake
# ===========================================================================

if(NOT SOURCE_DIR OR NOT DEST_DIR)
    message(FATAL_ERROR "必须同时指定 SOURCE_DIR 与 DEST_DIR")
endif()
if(NOT EXISTS "${SOURCE_DIR}")
    message(FATAL_ERROR "源目录不存在：${SOURCE_DIR}")
endif()

message(STATUS "从 ${SOURCE_DIR} 组装便携包到 ${DEST_DIR}")

file(REMOVE_RECURSE "${DEST_DIR}")
file(MAKE_DIRECTORY "${DEST_DIR}")

# ---- 1) 主程序（测试可执行文件与 VC 安装包不进发布包）----
# windeployqt 偶尔会把 vc_redist.x64.exe 一并拷来，这里已经直接分发运行库 DLL，
# 不需要再带一份 25MB 的安装包。
file(GLOB _exe_files "${SOURCE_DIR}/*.exe")
foreach(_exe ${_exe_files})
    get_filename_component(_exe_name "${_exe}" NAME)
    if(_exe_name MATCHES "^tst_" OR _exe_name MATCHES "^vc_redist")
        continue()
    endif()
    file(COPY "${_exe}" DESTINATION "${DEST_DIR}")
endforeach()

# ---- 2) 第三方 / Qt 运行库（排除调试版）----
# 调试版 DLL 与发布版同名不同后缀，仅本机调试需要；注意不能用
# "d.dll" 通配排除，zstd.dll 等正式库也会被误伤，因此显式列举。
set(_debug_dlls
    osgd.dll osgDBd.dll osgFXd.dll osgGAd.dll osgManipulatord.dll
    osgParticled.dll osgPresentationd.dll osgQOpenGLd.dll osgShadowd.dll
    osgSimd.dll osgTerraind.dll osgTextd.dll osgUId.dll osgUtild.dll
    osgViewerd.dll osgVolumed.dll osgWidgetd.dll osgAnimationd.dll
    OpenThreadsd.dll assimp-vc143-mtd.dll libcurl-d.dll libpng16d.dll
    tiffd.dll zlibd.dll
)

file(GLOB _dll_files "${SOURCE_DIR}/*.dll")
foreach(_dll ${_dll_files})
    get_filename_component(_dll_name "${_dll}" NAME)
    if(_dll_name IN_LIST _debug_dlls)
        continue()
    endif()
    file(COPY "${_dll}" DESTINATION "${DEST_DIR}")
endforeach()

# ---- 3) Qt 插件目录 ----
# windeployqt 只部署程序实际用到的插件：platforms/styles 为窗口显示必需，
# imageformats/iconengines 对应图片格式与图标加载，tls 供网络库使用。
foreach(_qt_plugin_dir
        platforms styles imageformats iconengines generic tls networkinformation)
    if(IS_DIRECTORY "${SOURCE_DIR}/${_qt_plugin_dir}")
        file(COPY "${SOURCE_DIR}/${_qt_plugin_dir}" DESTINATION "${DEST_DIR}")
    endif()
endforeach()

# ---- 4) OSG 插件（osgDB 按 exe 同级目录查找 osgPlugins-<版本>）----
# 源目录里的 osgPlugins 还带着调试版插件与 .pdb 符号文件（体积比插件本身
# 大一个量级），发布包只需要 Release 插件。判断某插件是否为调试版：同名
# 去掉末尾的 d 后仍存在，例如 osgdb_osg.dll 与 osgdb_osgd.dll。
file(GLOB _osg_plugin_dirs LIST_DIRECTORIES true "${SOURCE_DIR}/osgPlugins-*")
foreach(_osg_plugin_dir ${_osg_plugin_dirs})
    get_filename_component(_plugin_dir_name "${_osg_plugin_dir}" NAME)
    set(_plugin_dest "${DEST_DIR}/${_plugin_dir_name}")
    file(MAKE_DIRECTORY "${_plugin_dest}")

    file(GLOB _plugin_files "${_osg_plugin_dir}/*")
    foreach(_plugin ${_plugin_files})
        get_filename_component(_plugin_name "${_plugin}" NAME)
        if(_plugin_name MATCHES "\\.pdb$" OR _plugin_name MATCHES "\\.lib$"
           OR _plugin_name MATCHES "\\.exp$" OR _plugin_name MATCHES "\\.ilk$")
            continue()
        endif()
        if(_plugin_name MATCHES "d\\.dll$")
            string(REGEX REPLACE "d\\.dll$" ".dll" _release_name "${_plugin_name}")
            if(EXISTS "${_osg_plugin_dir}/${_release_name}")
                continue()
            endif()
        endif()
        file(COPY "${_plugin}" DESTINATION "${_plugin_dest}")
    endforeach()
endforeach()

# ---- 5) GDAL / PROJ 数据（main.cpp 按 exe 同级目录设置 GDAL_DATA/PROJ_LIB）----
foreach(_data_dir gdal-data proj-data)
    if(IS_DIRECTORY "${SOURCE_DIR}/${_data_dir}")
        file(COPY "${SOURCE_DIR}/${_data_dir}" DESTINATION "${DEST_DIR}")
    endif()
endforeach()

# ---- 6) MSVC 运行时（目标机器没装 VC++ 运行库时的必备项）----
if(VC_RUNTIME_LIBS)
    string(REPLACE "|" ";" _vc_libs "${VC_RUNTIME_LIBS}")
    foreach(_vc_lib ${_vc_libs})
        if(EXISTS "${_vc_lib}")
            file(COPY "${_vc_lib}" DESTINATION "${DEST_DIR}")
        else()
            message(WARNING "未找到 VC 运行库：${_vc_lib}")
        endif()
    endforeach()
else()
    message(WARNING "未提供 VC_RUNTIME_LIBS，目标机器需要自行安装 VC++ 可再发行组件")
endif()

# ---- 7) 完整性自检：少任何一项都意味着拷到别的机器上无法启动 ----
set(_required_files
    "${DEST_DIR}/PicModelViewerTool.exe"
    "${DEST_DIR}/platforms/qwindows.dll"
    "${DEST_DIR}/Qt6Core.dll"
    "${DEST_DIR}/Qt6Widgets.dll"
    "${DEST_DIR}/osg.dll"
    "${DEST_DIR}/osgDB.dll"
    "${DEST_DIR}/gdal.dll"
    "${DEST_DIR}/proj_9.dll"
    "${DEST_DIR}/qhull_r.dll"
    "${DEST_DIR}/tinyxml2.dll"
    "${DEST_DIR}/gif.dll"
    "${DEST_DIR}/gdal-data/gdalvrt.xsd"
    "${DEST_DIR}/proj-data/proj.db"
)

# VC 运行库只在能从编译器安装目录推导出来时强制要求（非 MSVC 构建另说）
if(VC_RUNTIME_LIBS)
    list(APPEND _required_files "${DEST_DIR}/vcruntime140.dll")
endif()

set(_missing "")
foreach(_required ${_required_files})
    if(NOT EXISTS "${_required}")
        list(APPEND _missing "${_required}")
    endif()
endforeach()

file(GLOB _osg_plugins "${DEST_DIR}/osgPlugins-*/osgdb_*.dll")
if(NOT _osg_plugins)
    list(APPEND _missing "osgPlugins-*/osgdb_*.dll")
endif()

if(_missing)
    string(REPLACE ";" "\n  " _missing_text "${_missing}")
    message(FATAL_ERROR "便携包缺少必需文件：\n  ${_missing_text}")
endif()

# ---- 8) 汇总信息 ----
file(GLOB_RECURSE _packed_files "${DEST_DIR}/*")
list(SORT _packed_files)
set(_total_bytes 0)
foreach(_packed ${_packed_files})
    file(SIZE "${_packed}" _size)
    math(EXPR _total_bytes "${_total_bytes} + ${_size}")
endforeach()
math(EXPR _total_mb "${_total_bytes} / 1048576")

list(LENGTH _packed_files _file_count)
message(STATUS "便携包就绪：${_file_count} 个文件，约 ${_total_mb} MB -> ${DEST_DIR}")
