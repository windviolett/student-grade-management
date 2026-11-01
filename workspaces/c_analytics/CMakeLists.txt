cmake_minimum_required(VERSION 3.13)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(sgm_analytics_workspace LANGUAGES CXX)
    enable_testing()
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/SGMWorkspace.cmake")

# C adds only production src/*.cpp here, without dependencies on A/B libraries.
set(SGM_C_SOURCES)
sgm_add_workspace(sgm_analytics "sgm/analysis/module.hpp" ${SGM_C_SOURCES})
# Add C's behavior test targets below, using only local test/support files.
