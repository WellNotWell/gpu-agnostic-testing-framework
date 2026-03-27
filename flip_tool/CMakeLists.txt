cmake_minimum_required(VERSION 3.16)
project(flip_tool VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

include(FetchContent)

FetchContent_Declare(
        stb
        GIT_REPOSITORY https://github.com/nothings/stb.git
        GIT_TAG master
        GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(stb)

add_library(stb INTERFACE)
target_include_directories(stb INTERFACE "${stb_SOURCE_DIR}")

FetchContent_Declare(
        nvflip
        GIT_REPOSITORY https://github.com/NVlabs/flip.git
        GIT_TAG main
        GIT_SHALLOW TRUE
)

if (POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
endif ()
FetchContent_GetProperties(nvflip)
if (NOT nvflip_POPULATED)
    FetchContent_Populate(nvflip)
endif ()

add_library(nvflip_headers INTERFACE)
target_include_directories(nvflip_headers INTERFACE "${nvflip_SOURCE_DIR}/src/cpp")

add_library(tinyexr_flip_headers INTERFACE)
target_include_directories(tinyexr_flip_headers INTERFACE
        "${CMAKE_SOURCE_DIR}/third_party/tinyexr")

configure_file(
        "${nvflip_SOURCE_DIR}/src/cpp/FLIP.h"
        "${CMAKE_CURRENT_BINARY_DIR}/nvidia_FLIP_impl.h"
        COPYONLY
)

add_executable(flip_tool
        src/main.cpp
        src/image.cpp
        src/flip.cpp
        )

target_include_directories(flip_tool
        PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_BINARY_DIR}"
        )

target_link_libraries(flip_tool PRIVATE stb nvflip_headers tinyexr_flip_headers)

if (MSVC)
    target_compile_options(flip_tool PRIVATE /W4 /WX-)
else ()
    target_compile_options(flip_tool PRIVATE -Wall -Wextra -Wpedantic)
endif ()

if (CMAKE_BUILD_TYPE STREQUAL "Release" OR NOT CMAKE_BUILD_TYPE)
    if (MSVC)
        target_compile_options(flip_tool PRIVATE /O2 /arch:AVX2)
    else ()
        target_compile_options(flip_tool PRIVATE -O3 -march=native)
    endif ()
endif ()

install(TARGETS flip_tool DESTINATION bin)

message(STATUS "")
message(STATUS "  flip_tool ${PROJECT_VERSION}")
message(STATUS "  Build type : ${CMAKE_BUILD_TYPE}")
message(STATUS "  Output dir : ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
message(STATUS "")
