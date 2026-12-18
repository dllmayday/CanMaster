# ─────────────────────────────────────────────────────────────────────────────
#  dbcppp —— 预编译第三方 DBC 解析库
#
#  产物位置：third_party/dbcppp/mingw64
#    include/dbcppp/*.h       公共头（#include <dbcppp/Network.h> 等）
#    lib/libdbcppp.dll.a      MinGW 导入库
#    bin/libdbcppp.dll        运行时 DLL
#
#  运行时依赖链（必须一起部署，缺一个就启动失败）：
#    libdbcppp.dll → libxmlmm.dll → libxml2.dll → libiconv-2.dll / libz-1.dll
#    （libdbcppp 即使不走 KCD 分支也会静态引用 libxmlmm，因此 XML 那条链躲不掉）
#
#  版本与工具链：g++ 13.1.0 (x86_64-posix-seh, Qt 6.8.3 自带 MinGW)、C++17。
#  ⚠ 二进制是按 DLL 形态编的，消费方**不得**定义 DBCPPP_EXPORT（那会变成 dllexport），
#    保持默认即 dllimport；这与之前"编源码进来做静态库"的做法正好相反。
# ─────────────────────────────────────────────────────────────────────────────

set(AS_DBCPPP_ROOT "${CMAKE_CURRENT_LIST_DIR}/../dbcppp/mingw64")
get_filename_component(AS_DBCPPP_ROOT "${AS_DBCPPP_ROOT}" ABSOLUTE)

set(AS_DBCPPP_INC "${AS_DBCPPP_ROOT}/include")
set(AS_DBCPPP_LIB "${AS_DBCPPP_ROOT}/lib")
set(AS_DBCPPP_BIN "${AS_DBCPPP_ROOT}/bin")

if(NOT EXISTS "${AS_DBCPPP_INC}/dbcppp/Network.h" OR NOT EXISTS "${AS_DBCPPP_LIB}/libdbcppp.dll.a")
    message(FATAL_ERROR
        "缺少预编译 dbcppp：${AS_DBCPPP_ROOT}\n"
        "期望布局：include/dbcppp/*.h、lib/libdbcppp.dll.a、bin/libdbcppp.dll\n"
        "请从构建机拷贝 third_party/dbcppp/mingw64 整个目录（含 libxml2 / iconv / zlib 依赖）。")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "third_party/dbcppp/mingw64 是 64 位产物，当前目标平台为 ${CMAKE_SIZEOF_VOID_P} 字节指针。")
endif()

# ── 导入目标 ──────────────────────────────────────────────────────────────
# GLOBAL：test/ 下的工程（如 DbcViewer）也要能链接
if(NOT TARGET as_dbcppp)
    add_library(as_dbcppp SHARED IMPORTED GLOBAL)
    set_target_properties(as_dbcppp PROPERTIES
        IMPORTED_LOCATION "${AS_DBCPPP_BIN}/libdbcppp.dll"
        IMPORTED_IMPLIB   "${AS_DBCPPP_LIB}/libdbcppp.dll.a"
        INTERFACE_INCLUDE_DIRECTORIES "${AS_DBCPPP_INC}"
    )
endif()

# ── 运行库清单（挂在目标属性上，跨目录可见）────────────────────────────────
set(AS_DBCPPP_RUNTIME_DLLS
    "${AS_DBCPPP_BIN}/libdbcppp.dll"
    "${AS_DBCPPP_LIB}/libxmlmm.dll"
    "${CMAKE_CURRENT_LIST_DIR}/../libxml2/mingw64/bin/libxml2.dll"
    "${CMAKE_CURRENT_LIST_DIR}/../iconv/mingw64/bin/libiconv-2.dll"
    "${CMAKE_CURRENT_LIST_DIR}/../iconv/mingw64/bin/libcharset-1.dll"
    "${CMAKE_CURRENT_LIST_DIR}/../zlib/mingw64/bin/libz-1.dll"
)
# 用 set_property 而非 set_target_properties：后者每个属性只接受一个参数
set_property(TARGET as_dbcppp PROPERTY AS_RUNTIME_DLLS ${AS_DBCPPP_RUNTIME_DLLS})

# 把依赖 DLL 拷到可执行文件目录（多配置生成器按 $<TARGET_FILE_DIR> 自动分目录）
function(as_dbcppp_deploy_runtime target)
    get_target_property(_dbcppp_dlls as_dbcppp AS_RUNTIME_DLLS)
    if(NOT _dbcppp_dlls)
        message(WARNING "as_dbcppp 未提供 AS_RUNTIME_DLLS，跳过 ${target} 的 DBC 运行库部署")
        return()
    endif()
    foreach(_dll IN LISTS _dbcppp_dlls)
        if(NOT EXISTS "${_dll}")
            message(WARNING "DBC 运行库缺失：${_dll}。源码包未包含该依赖；请从同一 MinGW64 发行版补齐后再运行 DBC 功能。")
            continue()
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_dll}" "$<TARGET_FILE_DIR:${target}>"
            COMMENT "部署 dbcppp 运行库 -> $<TARGET_FILE_DIR:${target}>"
            VERBATIM)
    endforeach()
endfunction()
