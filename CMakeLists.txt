# ============================================================
# 《黄埔江上又一人》· 校园浮生录 — CMake 构建脚本（组长 A）
# 课程要求：C++17，不使用游戏引擎，仅 C++ 标准库 + 内置 nlohmann/json。
# 本机若无 CMake，用 build.bat（MSVC 直接编译）即可。
# ============================================================
cmake_minimum_required(VERSION 3.15)
project(HuangpuSim LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/third_party)

# 收集源码
file(GLOB_RECURSE LIB_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)

# 公共库（游戏规则层：core/economy/player/events/story/time/ui/save/simulate）
add_library(huangpu_core STATIC ${LIB_SOURCES})
if (MSVC)
    add_compile_options(/utf-8)
    target_compile_options(huangpu_core PRIVATE /utf-8 /W3 /permissive-)
else()
    target_compile_options(huangpu_core PRIVATE -Wall -Wextra)
endif()

# 目标 1：交互版垂直切片（控制台 demo）
add_executable(huangpu_sim ${CMAKE_CURRENT_SOURCE_DIR}/main/main_console.cpp)
target_link_libraries(huangpu_sim PRIVATE huangpu_core)

# 目标 2：headless 模拟器（报告"结果分析"的数据来源）
add_executable(huangpu_simulate ${CMAKE_CURRENT_SOURCE_DIR}/main/main_simulate.cpp)
target_link_libraries(huangpu_simulate PRIVATE huangpu_core)

# 目标 3：规则测试
add_executable(huangpu_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_main.cpp)
target_link_libraries(huangpu_tests PRIVATE huangpu_core)

add_executable(huangpu_economy_tests tests/economy_tests.cpp)
target_link_libraries(huangpu_economy_tests PRIVATE huangpu_core)

enable_testing()
add_test(NAME core COMMAND huangpu_tests)
add_test(NAME economy COMMAND huangpu_economy_tests)
set_tests_properties(core economy PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

# 控制台和 Win32 共用输出目录，数据只由一个目标复制。
add_custom_target(huangpu_runtime_data
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:huangpu_core>/data"
    VERBATIM)
add_dependencies(huangpu_sim huangpu_runtime_data)
add_dependencies(huangpu_simulate huangpu_runtime_data)

if (WIN32)
    add_executable(huangpu_gui WIN32 main/main_gui.cpp)
    target_link_libraries(huangpu_gui PRIVATE huangpu_core user32 gdi32 gdiplus winmm)
    set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT huangpu_gui)
    add_dependencies(huangpu_gui huangpu_runtime_data)
endif()

# 组员 E 的 SFML 界面复用规则库，在独立目录生成。
option(HUANGPU_BUILD_SFML_GUI "Build the optional SFML 3.1 interface" OFF)
if (HUANGPU_BUILD_SFML_GUI)
    if (NOT WIN32)
        message(FATAL_ERROR "The SFML interface currently requires Windows fonts.")
    endif()
    find_package(SFML 3.1 CONFIG REQUIRED COMPONENTS Graphics)
    add_executable(huangpu_gui_sfml gui_test/main.cpp)
    target_link_libraries(huangpu_gui_sfml PRIVATE huangpu_core SFML::Graphics)
    set_target_properties(huangpu_gui_sfml PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/sfml"
        VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:huangpu_gui_sfml>")
    add_custom_command(TARGET huangpu_gui_sfml POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:huangpu_gui_sfml>/data"
        VERBATIM)
    if (NOT SFML_STATIC_LIBRARIES AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
        add_custom_command(TARGET huangpu_gui_sfml POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_RUNTIME_DLLS:huangpu_gui_sfml> "$<TARGET_FILE_DIR:huangpu_gui_sfml>"
            COMMAND_EXPAND_LISTS VERBATIM)
    elseif (NOT SFML_STATIC_LIBRARIES)
        message(FATAL_ERROR "Use CMake 3.21+ to package the SFML runtime DLLs.")
    endif()
endif()
