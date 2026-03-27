cmake_minimum_required(VERSION 3.16)
project(flip_tool_2 VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ---------------------------------------------------------------------------
# stb — reuse the same INTERFACE target declared by flip_tool
# (flip_tool is added before flip_tool_2 in the root CMakeLists.txt)
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# tinyexr / stb — reused via flip_image (declared in flip_tool/CMakeLists.txt)
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# flip_tool_2 executable
# FLIP_2.h lives at:  flip_tool_2/src/FLIP_2.h  (placed there manually)
# No FetchContent, no internet download.
# ---------------------------------------------------------------------------
add_executable(flip_tool_2
        src/main.cpp
        src/flip2.cpp
        )

target_include_directories(flip_tool_2
        PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"   # flip2_api.h, flip2.h, image.h, FLIP_2.h
        )

target_link_libraries(flip_tool_2 PRIVATE flip_image)

if (MSVC)
    target_compile_options(flip_tool_2 PRIVATE /W4 /WX-)
else ()
    target_compile_options(flip_tool_2 PRIVATE -Wall -Wextra -Wpedantic)
endif ()

if (CMAKE_BUILD_TYPE STREQUAL "Release" OR NOT CMAKE_BUILD_TYPE)
    if (MSVC)
        target_compile_options(flip_tool_2 PRIVATE /O2 /arch:AVX2)
    else ()
        target_compile_options(flip_tool_2 PRIVATE -O3 -march=native)
    endif ()
endif ()

install(TARGETS flip_tool_2 DESTINATION bin)
