cmake_minimum_required(VERSION 3.20)
project(huangpu_gui LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ------------------------------------------------------------------
# 依赖位置（可用命令行覆盖：-DSFML_ROOT=... -DGAME_DIR=...）
#   GAME_DIR 默认是本文件所在目录的上一级 = protect_s/
# ------------------------------------------------------------------
set(GAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "游戏根目录 protect_s/")
set(SFML_ROOT "D:/cpp_project/SFML-3.1.0" CACHE PATH "SFML 3.1 根目录")

set(SFML_DIR "${SFML_ROOT}/lib/cmake/SFML")
find_package(SFML 3 COMPONENTS Graphics REQUIRED)

if (MSVC)
    add_compile_options(/utf-8 /W3)
endif()

# 游戏逻辑层（src/，排除 main/）编译成静态库
include_directories(${GAME_DIR}/include ${GAME_DIR}/third_party)
file(GLOB_RECURSE CORE_SOURCES ${GAME_DIR}/src/*.cpp)
add_library(huangpu_core STATIC ${CORE_SOURCES})
target_include_directories(huangpu_core PUBLIC ${GAME_DIR}/include ${GAME_DIR}/third_party)

# GUI 可执行文件
add_executable(huangpu_gui main_gui.cpp)
target_link_libraries(huangpu_gui PRIVATE huangpu_core SFML::Graphics)

# 把 data/ 和 SFML 的 DLL 拷到 exe 旁边：构建完就能直接运行
add_custom_command(TARGET huangpu_gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${GAME_DIR}/data $<TARGET_FILE_DIR:huangpu_gui>/data
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${SFML_ROOT}/bin" $<TARGET_FILE_DIR:huangpu_gui>)
