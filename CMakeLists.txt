cmake_minimum_required(VERSION 3.13)
project(student_grade_management LANGUAGES CXX)

# This target validates the shared contract only. Add an application target
# when the team has supplied concrete service implementations.
add_library(sgm_contracts INTERFACE)
target_include_directories(sgm_contracts INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(sgm_contracts INTERFACE cxx_std_11)

add_executable(contract_smoke tests/contract_smoke.cpp)
target_link_libraries(contract_smoke PRIVATE sgm_contracts)
if(MSVC)
    target_compile_options(contract_smoke PRIVATE /W4 /utf-8)
else()
    target_compile_options(contract_smoke PRIVATE -Wall -Wextra -pedantic)
endif()
enable_testing()
add_test(NAME contract_smoke COMMAND contract_smoke)
