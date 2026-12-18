# ─────────────────────────────────────────────────────────────────────────────
#  As_dbc —— DBC 解析与报文解码（动态库）
#
#  为什么单独成库：
#    1. 解析器依赖第三方 dbcppp（预编译 DLL + libxml2 依赖链）与 C++17 第三方头，
#       放进 As_core 会让所有链接 As_core 的工程都背上这份依赖与编译期开销；
#    2. 做成 DLL 后，主程序 / 各测试工程 / 后续实时报文关联显示共享同一份解析器实例，
#       程序集里只存在一份 dbcppp 与一套 QString/QVector 转换代码；
#    3. As_core 保持"纯 Qt、无第三方重型依赖"的定位。
#
#  对外契约：include/dbc/{DbcTypes.h,DbcDatabase.h}，所有解析结果都是 Qt 值类型，
#  dbcppp 的头文件只在 src/DbcDatabase.cpp 内出现，不外传。
# ─────────────────────────────────────────────────────────────────────────────

# 第三方预编译 dbcppp（导入目标 as_dbcppp + 运行库部署函数）
include(${CMAKE_CURRENT_LIST_DIR}/dbcppp.cmake)

add_library(As_dbc SHARED
    src/DbcDatabase.cpp
    include/dbc/DbcDatabase.h
    include/dbc/DbcTypes.h
)

# 纯 C++/Qt 值类型，没有 QObject，不需要 moc
set_target_properties(As_dbc PROPERTIES AUTOMOC OFF)

# 只暴露 include/ 目录
target_include_directories(As_dbc PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

# 内部实现用到的头文件放 src/
target_include_directories(As_dbc PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# 动态库导出宏开关（见 include/dbc/DbcDatabase.h 的 AS_DBC_EXPORT）
target_compile_definitions(As_dbc PRIVATE AS_DBC_LIBRARY)

# dbcppp 只在本库的实现里使用：PRIVATE 引入，
# 不会把 <dbcppp/...> 头路径与导入库传播给链接 As::dbc 的工程
target_link_libraries(As_dbc
    PUBLIC  Qt6::Core
    PRIVATE as_dbcppp
)

add_library(As::dbc ALIAS As_dbc)

# ── 运行库部署 ───────────────────────────────────────────────────────────────
# 使用方只需调用 as_dbc_deploy_runtime(<exe target>)，即可得到：
#   <exe 目录>/libAs_dbc.dll + libdbcppp + libxmlmm + libxml2 + libiconv-2 + libcharset-1 + libz-1
function(as_dbc_deploy_runtime target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:As_dbc>" "$<TARGET_FILE_DIR:${target}>"
        COMMENT "部署 As_dbc -> $<TARGET_FILE_DIR:${target}>"
        VERBATIM)
    as_dbcppp_deploy_runtime(${target})
endfunction()
