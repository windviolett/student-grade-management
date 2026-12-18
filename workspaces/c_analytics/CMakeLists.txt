cmake_minimum_required(VERSION 3.13)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(sgm_analytics_workspace LANGUAGES CXX)
    enable_testing()
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/SGMWorkspace.cmake")

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# 页面查询和文件导出共用计算函数，确保同一份成绩使用相同的统计规则。
set(SGM_C_SOURCES
    src/c_analytics_service.cpp
    src/c_compute.cpp
    src/c_menu.cpp
    src/c_report.cpp
    src/c_report_service.cpp
    src/c_service_context.cpp
    src/c_svg_chart.cpp
    src/c_text_util.cpp)
sgm_add_workspace(sgm_analytics "sgm/analysis/module.hpp" ${SGM_C_SOURCES})
if(WIN32)
    target_compile_definitions(sgm_analytics PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

add_executable(sgm_analytics_tests
    tests/c_main.cpp
    tests/c_test_analytics.cpp
    tests/c_test_chart.cpp
    tests/c_test_compute.cpp
    tests/c_test_report.cpp)
target_link_libraries(sgm_analytics_tests PRIVATE sgm_analytics)
sgm_set_warnings(sgm_analytics_tests)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/runtime")
add_test(NAME sgm_analytics_behavior COMMAND sgm_analytics_tests)
