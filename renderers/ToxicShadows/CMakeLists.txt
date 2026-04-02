cmake_minimum_required(VERSION 3.16)
project(ToxicShadows LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT WIN32)
    message(FATAL_ERROR "ToxicShadows requires Windows (Direct3D 12)")
endif ()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_program(FXC_EXECUTABLE fxc DOC "DirectX shader compiler")
if (NOT FXC_EXECUTABLE)
    message(FATAL_ERROR "fxc.exe not found — install the Windows SDK and add its bin folder to PATH")
endif ()

add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h"
        COMMAND ${FXC_EXECUTABLE}
        /nologo /E VSMain /T vs_5_0
        /Fh "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h"
        /Vn g_VertexShader
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl"
        COMMENT "Compiling ToxicShadows vertex shader (vs_5_0)"
)

add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h"
        COMMAND ${FXC_EXECUTABLE}
        /nologo /E PSMain /T ps_5_0
        /Fh "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h"
        /Vn g_PixelShader
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl"
        COMMENT "Compiling ToxicShadows pixel shader (ps_5_0)"
)

add_custom_target(ToxicShadowsShaders ALL
        DEPENDS
        "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h"
        "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h"
        )

add_executable(ToxicShadows
        src/Main.cpp
        src/D3D12ToxicShadows.cpp
        src/stb_impl.cpp
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared/D3D12AppBase.cpp"
        "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h"
        "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h"
        )

add_dependencies(ToxicShadows ToxicShadowsShaders)

target_include_directories(ToxicShadows PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared"
        "${CMAKE_CURRENT_BINARY_DIR}"
        )

target_link_libraries(ToxicShadows PRIVATE
        stb_lib
        d3d12
        dxgi
        )

target_compile_options(ToxicShadows PRIVATE /W3 $<$<CONFIG:Release>:/O2>)

install(TARGETS ToxicShadows
        RUNTIME DESTINATION "${CMAKE_SOURCE_DIR}/../build/bin/Release"
        )

message(STATUS "")
message(STATUS "  ToxicShadows (Hardware Divergence Test — stress renderer)")
message(STATUS "  Output dir: ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
message(STATUS "")
