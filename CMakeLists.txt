cmake_minimum_required(VERSION 3.16)
project(Thesis LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

cmake_policy(SET CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if (NOT WIN32)
    message(FATAL_ERROR "This project requires Windows (Direct3D 12)")
endif ()

add_subdirectory(renderers)

add_subdirectory(flip_image)
add_subdirectory(flip_tool)

add_subdirectory(flip_tool_2)
