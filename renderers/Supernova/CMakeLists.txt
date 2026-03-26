cmake_minimum_required(VERSION 3.16)
project(Supernova LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "Supernova requires Windows (Direct3D 12)")
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

include(FetchContent)

FetchContent_Declare(
    stb_sn
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(stb_sn)

add_library(stb_sn_iface INTERFACE)
target_include_directories(stb_sn_iface INTERFACE "${stb_sn_SOURCE_DIR}")

# ---- tinyexr (single-header EXR writer) --------------------------------------
# tinyexr.h is stored in the repository under third_party/tinyexr/.
add_library(tinyexr_sn_iface INTERFACE)
target_include_directories(tinyexr_sn_iface INTERFACE
    "${CMAKE_SOURCE_DIR}/third_party/tinyexr")

add_executable(Supernova
    src/Main.cpp
    src/D3D12Supernova.cpp
    src/stb_impl.cpp
    src/tinyexr_impl.cpp
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/D3D12AppBase.cpp"
)

target_include_directories(Supernova PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared"
)

target_link_libraries(Supernova PRIVATE
    stb_sn_iface
    tinyexr_sn_iface
    d3d12
    dxgi
    d3dcompiler
)

target_compile_options(Supernova PRIVATE /O2 /W3)

install(TARGETS Supernova
    RUNTIME DESTINATION "${CMAKE_SOURCE_DIR}/../build/bin/Release"
)

message(STATUS "")
message(STATUS "  Supernova (HDR Clipping Exploit — stress renderer for FLIP Weakness #3)")
message(STATUS "  Output dir: ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
message(STATUS "")
