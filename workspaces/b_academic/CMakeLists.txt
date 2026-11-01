cmake_minimum_required(VERSION 3.13)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(sgm_academic_workspace LANGUAGES CXX)
    enable_testing()
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/SGMWorkspace.cmake")

# B adds only production src/*.cpp here, without dependencies on A/C libraries.
set(SGM_B_SOURCES)
sgm_add_workspace(sgm_academic "sgm/academic/module.hpp" ${SGM_B_SOURCES})
# Add B's behavior test targets below, using only local test/support files.
