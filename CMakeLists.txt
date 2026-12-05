cmake_minimum_required(VERSION 3.21)

project(LongLegSeatedFix VERSION 1.1.0 LANGUAGES CXX)

# 版本号的唯一来源就是上面这行 project(... VERSION x.y.z)。
# 下面两个 configure_file 把它同时铺进 C++ 代码和 DLL 文件属性，
# 这样日志、菜单标题、右键属性、SKSE 看到的版本不可能互相不一致。
enable_language(RC)
set(GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(cmake/Version.h.in "${GENERATED_DIR}/Version.h" @ONLY)
configure_file(cmake/Version.rc.in "${GENERATED_DIR}/Version.rc" @ONLY)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

if(DEFINED ENV{VCPKG_ROOT} AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
endif()

add_subdirectory(extern/CommonLibSSE-NG CommonLibSSE)

add_library(${PROJECT_NAME} SHARED
    src/PluginEntry.cpp
    src/Main.cpp
    src/UI.cpp
    "${GENERATED_DIR}/Version.rc"
)

target_include_directories(${PROJECT_NAME} PRIVATE src "${GENERATED_DIR}")
target_link_libraries(${PROJECT_NAME} PRIVATE CommonLibSSE::CommonLibSSE)

set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "LongLegSeatedFix")

if(MSVC)
    # CMAKE_CXX_STANDARD 23 已负责 /std 选项，此处不再重复指定
    target_compile_options(${PROJECT_NAME} PRIVATE
        /W4 /permissive- /utf-8 /Zc:preprocessor
        "/FI${CMAKE_CURRENT_SOURCE_DIR}/src/BuildCompat.h"
    )
endif()
