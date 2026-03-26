cmake_minimum_required(VERSION 3.16)
project(HelloTriangle LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "HelloTriangle requires Windows (Direct3D 12)")
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ---- Fetch stb (for PNG saving) ----------------------------------------------
include(FetchContent)

FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(stb)

add_library(stb_ht INTERFACE)
target_include_directories(stb_ht INTERFACE "${stb_SOURCE_DIR}")

# ---- HelloTriangle executable ------------------------------------------------
add_executable(HelloTriangle WIN32
    src/Main.cpp
    src/D3D12HelloTriangle.cpp
    src/stb_impl.cpp          # stb_image_write implementation isolated here
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/D3D12AppBase.cpp"
)

target_include_directories(HelloTriangle PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared"
)

target_link_libraries(HelloTriangle PRIVATE
    stb_ht
    d3d12
    dxgi
    d3dcompiler
)

target_compile_definitions(HelloTriangle PRIVATE UNICODE _UNICODE)

if(MSVC)
    target_compile_options(HelloTriangle PRIVATE /W3 /WX-)
    # Release: full optimisation
    target_compile_options(HelloTriangle PRIVATE $<$<CONFIG:Release>:/O2>)
endif()

message(STATUS "")
message(STATUS "  HelloTriangle (D3D12 renderer)")
message(STATUS "  Output dir: ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
message(STATUS "")
