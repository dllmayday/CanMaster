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
# 以 git submodule 引入（third_party/Qt-Advanced-Docking-System，见 .gitmodules）。
# 首次克隆后需执行：git submodule update --init --recursive
# 只编静态库、跳过示例；显式给 ADS_VERSION，避免浅克隆没有 git tag 时版本探测失败
set(ADS_VERSION 4.4.1 CACHE STRING "" FORCE)
set(BUILD_STATIC ON CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/Qt-Advanced-Docking-System EXCLUDE_FROM_ALL)

# ── CanMaster：按模块组织（app / model / views / widgets）──
add_executable(CanMaster
    CanMaster/main.cpp
    CanMaster/app/Co.h
    CanMaster/app/BusSession.h
    CanMaster/app/BusSession.cpp
    CanMaster/app/MainWindow.h
    CanMaster/app/MainWindow.cpp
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
set_target_properties(CanMaster PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_link_libraries(CanMaster PRIVATE VirtualCan As::dbc Qt6::Core Qt6::Widgets qtadvanceddocking-qt6)
if(COMMAND as_dbc_deploy_runtime)
 as_dbc_deploy_runtime(CanMaster)
endif()
add_custom_command(TARGET CanMaster POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:VirtualCan>" "$<TARGET_FILE_DIR:CanMaster>" VERBATIM)
add_custom_command(TARGET VirtualECU POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:VirtualCan>" "$<TARGET_FILE_DIR:VirtualECU>" VERBATIM)
