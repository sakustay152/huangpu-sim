# ============================================================
# 最简 SFML 图形界面 —— 独立 CMake 工程
# 用法（在“x64 Native Tools Command Prompt”或已 call vcvars64 的终端）：
#   cmake -S . -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
#   cmake --build build
#   build\huangpu_gui_min.exe
# 说明：本工程只新增一个 main.cpp，游戏逻辑仍然编译自 ../src。
# ============================================================
cmake_minimum_required(VERSION 3.20)
project(huangpu_gui_min LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 游戏根目录 = 本文件上一级（protect_s/）；SFML 就在它里面
set(GAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "游戏根目录 protect_s/")
set(SFML_ROOT "${GAME_DIR}/SFML-3.1.0" CACHE PATH "SFML 3.1 根目录")
set(SFML_DIR "${SFML_ROOT}/lib/cmake/SFML")

find_package(SFML 3 COMPONENTS Graphics REQUIRED)

if (MSVC)
    add_compile_options(/utf-8 /W3)
endif()

# 游戏规则层（src/，自动排除 main/）编成静态库
include_directories(${GAME_DIR}/include ${GAME_DIR}/third_party)
file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS ${GAME_DIR}/src/*.cpp)
add_library(huangpu_core STATIC ${CORE_SOURCES})
target_include_directories(huangpu_core PUBLIC ${GAME_DIR}/include ${GAME_DIR}/third_party)

# 只多出来的那一个界面文件
add_executable(huangpu_gui_min main.cpp)
target_link_libraries(huangpu_gui_min PRIVATE huangpu_core SFML::Graphics)

# 把 data/、assets/ 和 SFML DLL 拷到 exe 旁边，构建完直接能跑
add_custom_command(TARGET huangpu_gui_min POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${GAME_DIR}/data $<TARGET_FILE_DIR:huangpu_gui_min>/data
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_FILE_DIR:huangpu_gui_min>/assets
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${SFML_ROOT}/bin" $<TARGET_FILE_DIR:huangpu_gui_min>)
