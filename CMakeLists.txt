cmake_minimum_required(VERSION 3.21)

# 工具链必须在第一次 project() 之前设置，否则 CMake 会忽略它（依赖就找不到）。
if(DEFINED ENV{VCPKG_ROOT} AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
    # 用经典模式：依赖来自 vcpkg/installed/<triplet>。
    # 千万不要手动设 VCPKG_INSTALLED_DIR 指向 vcpkg 自己的 installed 目录——
    # manifest 模式下 toolchain 会把它当成自己的产物目录并重置，把已装好的包清空。
    set(VCPKG_MANIFEST_MODE OFF CACHE BOOL "" FORCE)

    # 本项目用静态 CRT，依赖必须来自静态 triplet。要在 project() 之前定，
    # 否则 toolchain 会改成默认的 x64-windows（动态），链接对不上。
    if(NOT DEFINED VCPKG_TARGET_TRIPLET)
        set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "")
    endif()
endif()

project(LongLegSeatedFix VERSION 1.2.5 LANGUAGES CXX)

option(BUILD_PLUGIN_TESTS "Build host-side tuning and state-logic tests (no SKSE runtime needed)" ON)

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


# 这两项必须在我们 add_subdirectory 之前设好，否则 CommonLibSSE-NG 已经按默认值配置完了。
# 测试要 Catch2、VR 要 openvr 头文件，本机都没有，且本项目都用不上。
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)

add_subdirectory(extern/CommonLibSSE-NG CommonLibSSE)

add_library(${PROJECT_NAME} SHARED
    src/PluginEntry.cpp
    src/Main.cpp
    src/RaceMenuBridge.cpp
    src/UI.cpp
    "${GENERATED_DIR}/Version.rc"
)

target_include_directories(${PROJECT_NAME} PRIVATE src "${GENERATED_DIR}")
target_link_libraries(${PROJECT_NAME} PRIVATE CommonLibSSE::CommonLibSSE)

# 输出名就是 project 名，无需再设 OUTPUT_NAME

if(MSVC)
    # CMAKE_CXX_STANDARD 23 已负责 /std 选项，此处不再重复指定
    target_compile_options(${PROJECT_NAME} PRIVATE
        /W4 /permissive- /utf-8 /Zc:preprocessor
        "/FI${CMAKE_CURRENT_SOURCE_DIR}/src/BuildCompat.h"
    )
endif()

if(BUILD_PLUGIN_TESTS)
    enable_testing()
    add_executable(LongLegSeatedFixTests tests/TuningTests.cpp)
    target_include_directories(LongLegSeatedFixTests PRIVATE src)
    target_compile_features(LongLegSeatedFixTests PRIVATE cxx_std_23)
    if(MSVC)
        target_compile_options(LongLegSeatedFixTests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME tuning COMMAND LongLegSeatedFixTests)
endif()
