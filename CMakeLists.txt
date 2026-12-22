cmake_minimum_required(VERSION 3.21)
project(VirtualCanBus VERSION 1.0.0 LANGUAGES CXX)
if(NOT WIN32)
 message(FATAL_ERROR "VirtualCanBus currently supports Windows only")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
 message(FATAL_ERROR "Use 64-bit MinGW toolchain")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)
add_library(VirtualCan SHARED VirtualCan/src/VirtualCan.cpp VirtualCan/include/VirtualCan.h)
target_compile_definitions(VirtualCan PRIVATE VIRTUALCAN_BUILD WIN32_LEAN_AND_MEAN)
target_include_directories(VirtualCan PUBLIC VirtualCan/include)
set_target_properties(VirtualCan PROPERTIES OUTPUT_NAME VirtualCan)
add_executable(VirtualECU VirtualECU/main.cpp)
target_link_libraries(VirtualECU PRIVATE VirtualCan)
add_subdirectory(third_party/As_dbc)

# ── Qt-Advanced-Docking-System：可停靠 / 可浮动的主界面 ──
# 优先复用已编译好的安装目录 third_party/qads（CMake install 前缀布局）：
#   qads/include/qtadvanceddocking-qt6/*.h      头文件
#   qads/lib/libqtadvanceddocking-qt6.dll.a     MinGW 导入库（静态版为 .a）
#   qads/lib/cmake/qtadvanceddocking-qt6/*.cmake 导出的 CMake 包（ads::qtadvanceddocking-qt6）
#   qads/bin/libqtadvanceddocking-qt6.dll       运行期 DLL（构建后自动拷到 exe 旁）
# 可整体用 -DQADS_ROOT=<另一个前缀> 指到别处；找不到才编译子模块静态库。
set(QADS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qads"
    CACHE PATH "预编译 Qt-Advanced-Docking-System 安装前缀")

set(_qads_prefixes "")
foreach(_cand "${QADS_ROOT}" "$ENV{QADS_ROOT}")
    if(_cand AND IS_DIRECTORY "${_cand}")
        list(APPEND _qads_prefixes "${_cand}")
    endif()
endforeach()
list(APPEND _qads_prefixes
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qads-prebuilt"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qtadvanceddocking-prebuilt")

set(QADS_TARGET "")
set(QADS_RUNTIME_DLLS "")

# 1) 首选安装目录里导出的 CMake 包（能得到正确的 include/lib/DLL 信息）
foreach(_prefix ${_qads_prefixes})
    find_package(qtadvanceddocking-qt6 CONFIG QUIET
        PATHS "${_prefix}/lib/cmake/qtadvanceddocking-qt6" NO_DEFAULT_PATH)
    if(TARGET ads::qtadvanceddocking-qt6)
        set(QADS_TARGET ads::qtadvanceddocking-qt6)
        message(STATUS "使用预编译 Qt-Advanced-Docking-System: ${_prefix}")
        get_target_property(_qads_loc ads::qtadvanceddocking-qt6 IMPORTED_LOCATION_RELEASE)
        if(NOT _qads_loc)
            get_target_property(_qads_loc ads::qtadvanceddocking-qt6 IMPORTED_LOCATION)
        endif()
        if(_qads_loc MATCHES "\\.dll$")
            list(APPEND QADS_RUNTIME_DLLS "${_qads_loc}")
        elseif(EXISTS "${_prefix}/bin")
            file(GLOB _qads_dlls "${_prefix}/bin/*qtadvanceddocking*.dll")
            list(APPEND QADS_RUNTIME_DLLS ${_qads_dlls})
        endif()
        break()
    endif()
endforeach()

# 2) 退回按目录结构手工查找（同 qads 布局，允许没有 CMake 包文件）
if(NOT QADS_TARGET)
    find_path(QADS_INCLUDE_DIR NAMES DockManager.h
        PATH_SUFFIXES include/qtadvanceddocking-qt6 include src
        PATHS ${_qads_prefixes} NO_DEFAULT_PATH)
    find_library(QADS_LIBRARY NAMES qtadvanceddocking-qt6_static qtadvanceddocking-qt6 qtadvanceddocking
        PATH_SUFFIXES lib lib/x64 x64/lib
        PATHS ${_qads_prefixes} NO_DEFAULT_PATH)
    if(QADS_INCLUDE_DIR AND QADS_LIBRARY)
        message(STATUS "使用预编译 Qt-Advanced-Docking-System: ${QADS_LIBRARY}")
        add_library(qads_prebuilt UNKNOWN IMPORTED)
        set_target_properties(qads_prebuilt PROPERTIES
            IMPORTED_LOCATION "${QADS_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${QADS_INCLUDE_DIR}")
        if(QADS_LIBRARY MATCHES "_static")
            set_property(TARGET qads_prebuilt APPEND PROPERTY INTERFACE_COMPILE_DEFINITIONS ADS_STATIC)
        endif()
        target_link_libraries(qads_prebuilt INTERFACE Qt6::Widgets)
        set(QADS_TARGET qads_prebuilt)
        if(NOT QADS_LIBRARY MATCHES "_static")
            foreach(_prefix ${_qads_prefixes})
                file(GLOB _qads_dlls "${_prefix}/bin/*qtadvanceddocking*.dll")
                list(APPEND QADS_RUNTIME_DLLS ${_qads_dlls})
            endforeach()
        endif()
    endif()
endif()

# 3) 都不存在则编译子模块
if(NOT QADS_TARGET)
    message(STATUS "未找到预编译 Qt-Advanced-Docking-System，编译子模块静态库")
    set(ADS_VERSION 4.4.1 CACHE STRING "" FORCE)
    set(BUILD_STATIC ON CACHE BOOL "" FORCE)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/Qt-Advanced-Docking-System EXCLUDE_FROM_ALL)
    set(QADS_TARGET qtadvanceddocking-qt6)
endif()

# 预编译为动态库时，把 DLL 拷到可执行文件旁边，避免运行期缺库
function(qads_deploy_runtime target)
    if(QADS_RUNTIME_DLLS)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${QADS_RUNTIME_DLLS} "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
    endif()
endfunction()

# ── CanMaster：按模块组织（app / model / views / widgets）──
# ── CanMaster 程序图标 ──
# app.ico 既作为 Windows 资源嵌入 exe（资源管理器/任务栏图标），
# 也通过 qrc 嵌入供 QIcon 使用（窗口图标）；.rc 在构建目录生成，内容为绝对路径。
if(NOT CMAKE_RC_COMPILER OR NOT CMAKE_RC_COMPILER MATCHES "mingw1310_64")
    get_filename_component(_mingw_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    if(EXISTS "${_mingw_bin}/windres.exe")
        # 必须和 C++ 编译器同源：CMake 可能自动探测到别的 32 位 windres，链接 DLL/exe 会报 i386 不兼容
        set(CMAKE_RC_COMPILER "${_mingw_bin}/windres.exe" CACHE FILEPATH "Windows 资源编译器" FORCE)
    endif()
endif()
enable_language(RC)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/canmaster.rc"
     "IDI_ICON1 ICON \"${CMAKE_CURRENT_SOURCE_DIR}/CanMaster/resources/app.ico\"\n")

add_executable(CanMaster
    CanMaster/main.cpp
    CanMaster/resources/canmaster.qrc
    "${CMAKE_CURRENT_BINARY_DIR}/canmaster.rc"
    CanMaster/app/Co.h
    CanMaster/app/BusSession.h
    CanMaster/app/BusSession.cpp
    CanMaster/app/MainWindow.h
    CanMaster/app/MainWindow.cpp
    CanMaster/app/UiTheme.h
    CanMaster/app/UiTheme.cpp
    CanMaster/model/TraceFrame.h
    CanMaster/model/TraceModel.h
    CanMaster/model/TraceModel.cpp
    CanMaster/model/DbcTraceModel.h
    CanMaster/model/DbcTraceModel.cpp
    CanMaster/model/TraceFilterProxy.h
    CanMaster/model/TraceFilterProxy.cpp
    CanMaster/model/SignalPack.h
    CanMaster/model/SignalPack.cpp
    CanMaster/views/CanTraceView.h
    CanMaster/views/CanTraceView.cpp
    CanMaster/views/DbcDecodeView.h
    CanMaster/views/DbcDecodeView.cpp
    CanMaster/views/SendView.h
    CanMaster/views/SendView.cpp
    CanMaster/views/DbcSendView.h
    CanMaster/views/DbcSendView.cpp
    CanMaster/UdsResponder.cpp
    CanMaster/UdsResponder.h
    CanMaster/UdsConfigDialog.cpp
    CanMaster/UdsConfigDialog.h
)
target_include_directories(CanMaster PRIVATE VirtualCan/include ${CMAKE_CURRENT_SOURCE_DIR}/CanMaster)
# 视图刷新/发送循环用 C++20 协程实现（co_await 定时挂起，避免阻塞事件循环）
set_target_properties(CanMaster PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON AUTORCC ON)
target_link_libraries(CanMaster PRIVATE VirtualCan As::dbc Qt6::Core Qt6::Widgets ${QADS_TARGET})
if(COMMAND as_dbc_deploy_runtime)
 as_dbc_deploy_runtime(CanMaster)
endif()
qads_deploy_runtime(CanMaster)
add_custom_command(TARGET CanMaster POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:VirtualCan>" "$<TARGET_FILE_DIR:CanMaster>" VERBATIM)
add_custom_command(TARGET VirtualECU POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:VirtualCan>" "$<TARGET_FILE_DIR:VirtualECU>" VERBATIM)
