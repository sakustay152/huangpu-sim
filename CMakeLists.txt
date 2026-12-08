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
list(FILTER LIB_SOURCES EXCLUDE REGEX ".*/main/.*")

# 编译选项：所有目标统一（源码是无 BOM 的 UTF-8，MSVC 必须 /utf-8，否则中文字面量被当成 GBK）
if (MSVC)
    add_compile_options(/utf-8 /W3 /permissive-)
else()
    add_compile_options(-Wall -Wextra)
endif()

# 公共库（游戏规则层：core/economy/player/events/story/time/ui/save/simulate）
add_library(huangpu_core STATIC ${LIB_SOURCES})

# 目标 1：交互版垂直切片（控制台 demo）
add_executable(huangpu_sim ${CMAKE_CURRENT_SOURCE_DIR}/main/main_console.cpp)
target_link_libraries(huangpu_sim PRIVATE huangpu_core)

# 目标 2：headless 模拟器（报告"结果分析"的数据来源）
add_executable(huangpu_simulate ${CMAKE_CURRENT_SOURCE_DIR}/main/main_simulate.cpp)
target_link_libraries(huangpu_simulate PRIVATE huangpu_core)

# 目标 3：规则测试
add_executable(huangpu_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_main.cpp)
target_link_libraries(huangpu_tests PRIVATE huangpu_core)

# 把 data/ 拷到运行目录，保证任意目录构建后可直接运行
add_custom_command(TARGET huangpu_sim POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/data $<TARGET_FILE_DIR:huangpu_sim>/data)

# ============================================================
# 目标 4：SFML 图形界面（组员 E）—— 已整合进根工程
#   源码：gui_test/main.cpp
#   需要：项目内的 SFML-3.1.0（或 -DSFML_ROOT=<路径>）
#   用 Visual Studio 打开：
#     cmake -S . -B build-vs -G "Visual Studio 17 2022" -A x64
#     start build-vs\HuangpuSim.sln
# ============================================================
option(HUANGPU_BUILD_GUI "构建 SFML 图形界面（需要 SFML 3.1）" ON)
if (HUANGPU_BUILD_GUI)
    set(HUANGPU_SFML_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/SFML-3.1.0"
        CACHE PATH "SFML 3.1 根目录")
    if (NOT DEFINED SFML_DIR)
        set(SFML_DIR "${HUANGPU_SFML_ROOT}/lib/cmake/SFML")
    endif()
    find_package(SFML 3 COMPONENTS Graphics QUIET)
    if (SFML_FOUND)
        add_executable(huangpu_gui ${CMAKE_CURRENT_SOURCE_DIR}/gui_test/main.cpp)
        target_link_libraries(huangpu_gui PRIVATE huangpu_core SFML::Graphics)
        add_custom_command(TARGET huangpu_gui POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                    ${CMAKE_CURRENT_SOURCE_DIR}/data $<TARGET_FILE_DIR:huangpu_gui>/data
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                    ${CMAKE_CURRENT_SOURCE_DIR}/gui_test/assets $<TARGET_FILE_DIR:huangpu_gui>/assets
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${HUANGPU_SFML_ROOT}/bin" $<TARGET_FILE_DIR:huangpu_gui>)
        set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT huangpu_gui)
        message(STATUS "已启用 SFML 图形界面目标：huangpu_gui（默认启动项）")
    else()
        message(WARNING "未找到 SFML 3，跳过 huangpu_gui；可用 -DHUANGPU_SFML_ROOT=<SFML根目录> 指定")
        set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT huangpu_sim)
    endif()
else()
    set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT huangpu_sim)
endif()
