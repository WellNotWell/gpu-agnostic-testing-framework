cmake_minimum_required(VERSION 3.16)
project(GrazingSpec LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT WIN32)
    message(FATAL_ERROR "GrazingSpec requires Windows (Direct3D 12)")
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
        COMMENT "Compiling GrazingSpec compute shader (cs_5_0)"
)

add_custom_target(GrazingSpecShaders ALL
        DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/CompiledShader.h"
        )

add_executable(GrazingSpec
        src/Main.cpp
        src/D3D12GrazingSpec.cpp
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared/D3D12AppBase.cpp"
        "${CMAKE_CURRENT_BINARY_DIR}/CompiledShader.h"
        )

add_dependencies(GrazingSpec GrazingSpecShaders)

target_include_directories(GrazingSpec PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/../shared"
        "${CMAKE_CURRENT_BINARY_DIR}"
        )

target_link_libraries(GrazingSpec PRIVATE
        stb_lib
        d3d12
        dxgi
        )

target_compile_options(GrazingSpec PRIVATE /W3 $<$<CONFIG:Release>:/O2>)

install(TARGETS GrazingSpec
        RUNTIME DESTINATION "${CMAKE_SOURCE_DIR}/../build/bin/Release"
        )

message(STATUS "")
message(STATUS "  GrazingSpec (Cook-Torrance grazing-angle specular renderer)")
message(STATUS "  Output dir: ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
message(STATUS "")
