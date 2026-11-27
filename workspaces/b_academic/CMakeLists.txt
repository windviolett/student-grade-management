cmake_minimum_required(VERSION 3.13)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(sgm_academic_workspace LANGUAGES CXX)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/runtime")
    enable_testing()
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/SGMWorkspace.cmake")

# B adds only production src/*.cpp here, without dependencies on A/C libraries.
set(SGM_B_SOURCES
    src/academic_service.cpp
    src/academic_validation.cpp
)

sgm_add_workspace(sgm_academic "sgm/academic/module.hpp" ${SGM_B_SOURCES})

# B 模块自己的业务测试
add_executable(sgm_academic_validation_tests
    tests/academic_validation_tests.cpp
)

target_link_libraries(sgm_academic_validation_tests
    PRIVATE sgm_academic
)

target_include_directories(sgm_academic_validation_tests
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

sgm_set_warnings(sgm_academic_validation_tests)

add_test(
    NAME sgm_academic_validation
    COMMAND sgm_academic_validation_tests
)
# B 模块学生管理服务测试
add_executable(sgm_academic_service_tests
    tests/academic_service_tests.cpp
)

target_link_libraries(sgm_academic_service_tests
    PRIVATE sgm_academic
)

sgm_set_warnings(sgm_academic_service_tests)

add_test(
    NAME sgm_academic_service
    COMMAND sgm_academic_service_tests
)
# 成绩导入测试需要从项目根目录读取官方样例和 runtime 文件
set_tests_properties(
    sgm_academic_service
    PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../.."
)