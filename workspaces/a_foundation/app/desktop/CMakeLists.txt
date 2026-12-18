cmake_minimum_required(VERSION 3.18)
project(sgm_desktop LANGUAGES CXX)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Python3 REQUIRED COMPONENTS Interpreter Development.Module)
get_filename_component(SGM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../.." ABSOLUTE)
add_subdirectory("${SGM_ROOT}" core EXCLUDE_FROM_ALL)
# 桌面扩展把界面请求转给与终端共用的三个业务库。
Python3_add_library(_sgm_desktop MODULE bridge.cpp)
target_link_libraries(_sgm_desktop PRIVATE sgm_foundation sgm_academic sgm_analytics)
sgm_set_warnings(_sgm_desktop)
