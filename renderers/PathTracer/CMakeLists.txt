cmake_minimum_required(VERSION 3.16)
project(PathTracer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT WIN32)
    message(FATAL_ERROR "PathTracer requires Windows (Direct3D 12)")
endif ()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ---- Offline HLSL compilation ------------------------------------------------
find_program(FXC_EXECUTABLE fxc DOC "DirectX shader compiler")
if (NOT FXC_EXECUTABLE)
    message(FATAL_ERROR "fxc.exe not found — install the Windows SDK and add its bin folder to PATH")
endif ()

add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/CompiledShader.h"
        COMMAND ${FXC_EXECUTABLE}
        /nologo /E CSMain /T cs_5_0
        /Fh "${CMAKE_CURRENT_BINARY_DIR}/CompiledShader.h"
        /Vn g_ComputeShader
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl"
        COMMENT "Compiling PathTracer compute shader (cs_5_0)"
)

add_custom_target(PathTracerShaders ALL
        DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/CompiledShader.h"
        )

# ---- PathTracer executable ---------------------------------------------------
add_executable(PathTracer
        src/Main.cpp
        src/D3D12PathTracer.cpp
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared/D3D12AppBase.cpp"
        "${CMAKE_CURRENT_BINARY_DIR}/CompiledShader.h"
        )

add_dependencies(PathTracer PathTracerShaders)

target_include_directories(PathTracer PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared"
        "${CMAKE_CURRENT_BINARY_DIR}"
        )

target_link_libraries(PathTracer PRIVATE
        stb_lib
        d3d12
        dxgi
        )

target_compile_definitions(PathTracer PRIVATE UNICODE _UNICODE)

if (MSVC)
    target_compile_options(PathTracer PRIVATE /W3 /WX-)
    target_compile_options(PathTracer PRIVATE $<$<CONFIG:Release>:/O2>)
endif ()

message(STATUS "")
message(STATUS "  PathTracer (Cornell Box compute-shader path tracer)")
message(STATUS "  Output dir: ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
message(STATUS "")
