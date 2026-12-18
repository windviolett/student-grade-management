cmake_minimum_required(VERSION 3.13)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(sgm_foundation_workspace LANGUAGES CXX)
    enable_testing()
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/SGMWorkspace.cmake")
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 基础库只包含正式实现，菜单和测试分别构建成独立程序。
set(SGM_A_SOURCES
    src/access_control.cpp
    src/account_collection.cpp
    src/account_identity_service.cpp
    src/file_io.cpp
    src/file_store.cpp
    src/foundation_module.cpp
    src/maintenance_services.cpp
    src/model_rules.cpp
    src/password_hasher.cpp
    src/session_registry.cpp
    src/state_codec.cpp)
sgm_add_workspace(sgm_foundation "sgm/foundation/module.hpp" ${SGM_A_SOURCES})
target_include_directories(sgm_foundation PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(WIN32)
    target_compile_definitions(sgm_foundation PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(sgm_foundation PRIVATE bcrypt)
else()
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
    target_link_libraries(sgm_foundation PRIVATE OpenSSL::Crypto)
endif()

add_executable(a_foundation_cli app/main.cpp)
target_compile_definitions(a_foundation_cli PRIVATE SGM_FOUNDATION_ONLY)
target_link_libraries(a_foundation_cli PRIVATE sgm_foundation)
sgm_set_warnings(a_foundation_cli)
if(MINGW)
    target_link_options(a_foundation_cli PRIVATE -static -static-libgcc -static-libstdc++)
endif()

add_executable(a_identity_tests tests/account_identity_tests.cpp)
target_link_libraries(a_identity_tests PRIVATE sgm_foundation)
target_include_directories(a_identity_tests PRIVATE src tests)
sgm_set_warnings(a_identity_tests)
add_test(NAME a_identity_tests COMMAND a_identity_tests)

# 模拟外部模块，只通过公开头文件和公开目标验证账号接口。
add_executable(a_account_public_api_tests tests/account_public_api_tests.cpp)
target_link_libraries(a_account_public_api_tests PRIVATE sgm_foundation)
sgm_set_warnings(a_account_public_api_tests)
add_test(NAME a_account_public_api_tests COMMAND a_account_public_api_tests)

add_executable(a_foundation_runtime_tests tests/foundation_runtime_tests.cpp)
target_link_libraries(a_foundation_runtime_tests PRIVATE sgm_foundation)
sgm_set_warnings(a_foundation_runtime_tests)
add_test(NAME a_foundation_runtime_tests COMMAND a_foundation_runtime_tests)

# 演示所用的模拟数据只链接到示例程序。
add_executable(a_account_demo tests/demo/account_demo.cpp)
target_link_libraries(a_account_demo PRIVATE sgm_foundation)
target_include_directories(a_account_demo PRIVATE src tests)
sgm_set_warnings(a_account_demo)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(a_account_demo PRIVATE -finput-charset=UTF-8 -fexec-charset=UTF-8)
endif()
if(MINGW)
    target_link_options(a_account_demo PRIVATE -static -static-libgcc -static-libstdc++)
endif()
add_test(NAME a_account_demo_auto COMMAND a_account_demo --auto)
