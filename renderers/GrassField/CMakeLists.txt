cmake_minimum_required(VERSION 3.16)
project(GrassField LANGUAGES CXX)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_program(FXC_EXECUTABLE fxc)

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/CompiledCS.h" COMMAND ${FXC_EXECUTABLE} /nologo /E CSMain /T cs_5_0 /Fh "${CMAKE_CURRENT_BINARY_DIR}/CompiledCS.h" /Vn g_CS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl" DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h" COMMAND ${FXC_EXECUTABLE} /nologo /E VSMain /T vs_5_0 /Fh "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h" /Vn g_VS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl" DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h" COMMAND ${FXC_EXECUTABLE} /nologo /E PSMain /T ps_5_0 /Fh "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h" /Vn g_PS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl" DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl")

add_custom_target(GrassFieldShaders ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/CompiledCS.h" "${CMAKE_CURRENT_BINARY_DIR}/CompiledVS.h" "${CMAKE_CURRENT_BINARY_DIR}/CompiledPS.h")

add_executable(GrassField src/Main.cpp src/D3D12GrassField.cpp "${CMAKE_CURRENT_SOURCE_DIR}/../shared/D3D12AppBase.cpp")
add_dependencies(GrassField GrassFieldShaders)
target_include_directories(GrassField PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/../shared" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(GrassField PRIVATE stb_lib d3d12 dxgi)