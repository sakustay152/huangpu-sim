# ============================================================
# 校园浮生录 — CMake 构建脚本（组长 A）
# 课程要求：C++17，不使用游戏引擎，规则层使用标准库和随附的 nlohmann/json。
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

# 所有命令行程序只写自己的入口，游戏规则都由同一份库提供。
function(add_huangpu_program target entry)
    add_executable(${target} ${entry})
    target_link_libraries(${target} PRIVATE huangpu_core)
    add_dependencies(${target} huangpu_runtime_data)
endfunction()

# 所有程序共用一份运行数据。单独编译任一测试时也能找到配置。
add_custom_target(huangpu_runtime_data
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:huangpu_core>/data"
    VERBATIM)

add_huangpu_program(huangpu_simulate      main/main_simulate.cpp)
add_huangpu_program(huangpu_tests         tests/test_main.cpp)
add_huangpu_program(huangpu_economy_tests tests/economy_tests.cpp)
add_huangpu_program(huangpu_social_tests  tests/social_tests.cpp)
add_huangpu_program(huangpu_learn         tests/learn_by_role.cpp)

enable_testing()
add_test(NAME core COMMAND huangpu_tests)
add_test(NAME economy COMMAND huangpu_economy_tests)
add_test(NAME social COMMAND huangpu_social_tests)
add_test(NAME lessons COMMAND huangpu_learn all)
set_tests_properties(core economy social lessons PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

if (WIN32)
    add_executable(huangpu_gui WIN32 main/main_gui.cpp main/GuiAudio.cpp)
    target_link_libraries(huangpu_gui PRIVATE huangpu_core user32 gdi32 gdiplus winmm)
    set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT huangpu_gui)
    add_dependencies(huangpu_gui huangpu_runtime_data)
endif()
