cmake_minimum_required(VERSION 3.16)
project(flip_image LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# stb — header-only image I/O (stb_image, stb_image_write)
# ---------------------------------------------------------------------------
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

# ---------------------------------------------------------------------------
# tinyexr — local header in third_party/
# ---------------------------------------------------------------------------
add_library(tinyexr_headers INTERFACE)
target_include_directories(tinyexr_headers INTERFACE
        "${CMAKE_SOURCE_DIR}/third_party/tinyexr")

# ---------------------------------------------------------------------------
# flip_image — shared image I/O used by flip_tool and flip_tool_2
# PUBLIC linking propagates stb and tinyexr include paths to all consumers.
# ---------------------------------------------------------------------------
add_library(flip_image STATIC image.cpp)
target_include_directories(flip_image PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(flip_image PUBLIC stb tinyexr_headers)

if (MSVC)
    target_compile_options(flip_image PRIVATE /W4 /WX-)
else ()
    target_compile_options(flip_image PRIVATE -Wall -Wextra -Wpedantic)
endif ()
