cmake_minimum_required(VERSION 3.16)
project(HelloTriangle LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT WIN32)
    message(FATAL_ERROR "HelloTriangle requires Windows (Direct3D 12)")
endif ()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ---- Offline HLSL compilation ------------------------------------------------
find_program(FXC_EXECUTABLE fxc DOC "DirectX shader compiler")
if (NOT FXC_EXECUTABLE)
    message(FATAL_ERROR "fxc.exe not found — install the Windows SDK and add its bin folder to PATH")
endif ()

add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h"
        COMMAND ${FXC_EXECUTABLE}
        /nologo /E VSMain /T vs_5_0
        /Fh "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h"
        /Vn g_VS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl"
        COMMENT "Compiling HelloTriangle vertex shader (vs_5_0)"
)

add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h"
        COMMAND ${FXC_EXECUTABLE}
        /nologo /E PSMain /T ps_5_0
        /Fh "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h"
        /Vn g_PS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl"
        COMMENT "Compiling HelloTriangle pixel shader (ps_5_0)"
)

add_custom_target(HelloTriangleShaders ALL
        DEPENDS
        "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h"
        "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h"
        )

# ---- HelloTriangle executable ------------------------------------------------
add_executable(HelloTriangle WIN32
        src/Main.cpp
        src/D3D12HelloTriangle.cpp
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared/D3D12AppBase.cpp"
        "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h"
        "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h"
        )

add_dependencies(HelloTriangle HelloTriangleShaders)

target_include_directories(HelloTriangle PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared"
        "${CMAKE_CURRENT_BINARY_DIR}"
        )

target_link_libraries(HelloTriangle PRIVATE
        stb_lib
        d3d12
        dxgi
        )

target_compile_definitions(HelloTriangle PRIVATE UNICODE _UNICODE)

if (MSVC)
    target_compile_options(HelloTriangle PRIVATE /W3 /WX-)
    # Release: full optimisation
    target_compile_options(HelloTriangle PRIVATE $<$<CONFIG:Release>:/O2>)
endif ()

message(STATUS "")
message(STATUS "  HelloTriangle (D3D12 renderer)")
message(STATUS "  Output dir: ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
message(STATUS "")
