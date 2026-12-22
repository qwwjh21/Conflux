cmake_minimum_required(VERSION 3.24)

project(Conflux VERSION 0.1.0 LANGUAGES CXX)

option(CFX_BUILD_TESTS "Build unit tests" ON)
option(CFX_BUILD_EXAMPLES "Build example programs" ON)
option(CFX_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 统一告警选项，按 PRIVATE 方式链接到各个自有 target。
add_library(cfx_warnings INTERFACE)
add_library(cfx::warnings ALIAS cfx_warnings)
if(MSVC)
    target_compile_options(cfx_warnings INTERFACE
        /W4
        /utf-8
        /permissive-
        /Zc:__cplusplus
        $<$<BOOL:${CFX_WARNINGS_AS_ERRORS}>:/WX>
    )
else()
    target_compile_options(cfx_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        $<$<BOOL:${CFX_WARNINGS_AS_ERRORS}>:-Werror>
    )
endif()

add_subdirectory(src)

if(CFX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(CFX_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
