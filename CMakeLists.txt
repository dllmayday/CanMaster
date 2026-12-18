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
add_executable(CanMaster
    CanMaster/main.cpp
    CanMaster/UdsResponder.cpp
    CanMaster/UdsResponder.h
    CanMaster/UdsConfigDialog.cpp
    CanMaster/UdsConfigDialog.h
)
target_include_directories(CanMaster PRIVATE VirtualCan/include)
target_link_libraries(CanMaster PRIVATE VirtualCan As::dbc Qt6::Core Qt6::Widgets)
if(COMMAND as_dbc_deploy_runtime)
 as_dbc_deploy_runtime(CanMaster)
endif()
add_custom_command(TARGET CanMaster POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:VirtualCan>" "$<TARGET_FILE_DIR:CanMaster>" VERBATIM)
add_custom_command(TARGET VirtualECU POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:VirtualCan>" "$<TARGET_FILE_DIR:VirtualECU>" VERBATIM)
