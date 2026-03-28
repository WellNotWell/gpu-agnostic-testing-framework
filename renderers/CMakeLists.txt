cmake_minimum_required(VERSION 3.16)
project(Renderers LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT WIN32)
    message(FATAL_ERROR "These renderers require Windows (Direct3D 12)")
endif ()

# ── Fetch stb ONCE (shared by all renderers) ──────────────────────────────────
include(FetchContent)

FetchContent_Declare(
        stb
        GIT_REPOSITORY https://github.com/nothings/stb.git
        GIT_TAG master
        GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(stb)

# ── Static library: stb_lib ───────────────────────────────────────────────────
add_library(stb_lib STATIC shared/third_party/stb_impl.cpp)
target_include_directories(stb_lib PUBLIC "${stb_SOURCE_DIR}")

# ── Static library: tinyexr_lib ───────────────────────────────────────────────
add_library(tinyexr_lib STATIC shared/third_party/tinyexr_impl.cpp)
target_include_directories(tinyexr_lib PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/tinyexr")

# ── Renderers ─────────────────────────────────────────────────────────────────
add_subdirectory(GrassField)
add_subdirectory(GrazingSpec)
add_subdirectory(HelloTriangle)
add_subdirectory(PathTracer)
add_subdirectory(Supernova)
