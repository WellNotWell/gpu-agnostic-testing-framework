cmake_minimum_required(VERSION 3.16)
project(Thesis LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "This project requires Windows (Direct3D 12)")
endif()

add_subdirectory(renderers/HelloTriangle)
add_subdirectory(renderers/PathTracer)
add_subdirectory(renderers/GrazingSpec)
add_subdirectory(renderers/Supernova)

add_subdirectory(flip_tool)
