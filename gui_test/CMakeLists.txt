cmake_minimum_required(VERSION 3.21)
project(HuangpuSfml LANGUAGES CXX)

# 保留旧入口。规则库、运行数据和依赖由根工程统一管理。
set(HUANGPU_BUILD_SFML_GUI ON CACHE BOOL "Build the optional SFML 3.1 interface" FORCE)
add_subdirectory(".." "${CMAKE_CURRENT_BINARY_DIR}/huangpu")
