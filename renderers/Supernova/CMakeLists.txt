cmake_minimum_required(VERSION 3.16)
project(Supernova LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "Supernova requires Windows (Direct3D 12)")
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

add_executable(Supernova
    src/Main.cpp
    src/D3D12Supernova.cpp
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/D3D12AppBase.cpp"
)

target_include_directories(Supernova PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared"
)

target_link_libraries(Supernova PRIVATE
    stb_lib
    tinyexr_lib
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
