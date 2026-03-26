cmake_minimum_required(VERSION 3.16)
project(GrazingSpec LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "GrazingSpec requires Windows (Direct3D 12)")
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

include(FetchContent)

FetchContent_Declare(
    stb_gs
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(stb_gs)

add_library(stb_gs_iface INTERFACE)
target_include_directories(stb_gs_iface INTERFACE "${stb_gs_SOURCE_DIR}")

add_executable(GrazingSpec
    src/Main.cpp
    src/D3D12GrazingSpec.cpp
    src/stb_impl.cpp
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/D3D12AppBase.cpp"
)

target_include_directories(GrazingSpec PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared"
)

target_link_libraries(GrazingSpec PRIVATE
    stb_gs_iface
    d3d12
    dxgi
    d3dcompiler
)

target_compile_options(GrazingSpec PRIVATE /O2 /W3)

install(TARGETS GrazingSpec
    RUNTIME DESTINATION "${CMAKE_SOURCE_DIR}/../build/bin/Release"
)

message(STATUS "")
message(STATUS "  GrazingSpec (Cook-Torrance grazing-angle specular renderer)")
message(STATUS "  Output dir: ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
message(STATUS "")
