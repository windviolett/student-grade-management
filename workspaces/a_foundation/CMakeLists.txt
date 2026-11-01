cmake_minimum_required(VERSION 3.13)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(sgm_foundation_workspace LANGUAGES CXX)
    enable_testing()
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/SGMWorkspace.cmake")

# A adds only production src/*.cpp here. Keep app/ and tests/ out of the library.
set(SGM_A_SOURCES)
sgm_add_workspace(sgm_foundation "sgm/foundation/module.hpp" ${SGM_A_SOURCES})
# Add A's behavior test targets below, using only local test/support files.
