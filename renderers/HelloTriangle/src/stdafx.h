#pragma once
#include "../../shared/D3D12Helpers.h"

// ---------------------------------------------------------------------------
// HelloTriangle-specific helpers (not needed by headless compute renderers)
// ---------------------------------------------------------------------------

// CPU descriptor handle with offset
inline D3D12_CPU_DESCRIPTOR_HANDLE DescHandle(
    D3D12_CPU_DESCRIPTOR_HANDLE base, int index, UINT stride)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h = base;
    h.ptr += static_cast<SIZE_T>(index) * stride;
    return h;
}

// Default rasterizer state (solid, back-face cull, depth-clip on)
inline D3D12_RASTERIZER_DESC DefaultRasterizerDesc()
{
    D3D12_RASTERIZER_DESC d = {};
    d.FillMode              = D3D12_FILL_MODE_SOLID;
    d.CullMode              = D3D12_CULL_MODE_BACK;
    d.FrontCounterClockwise = FALSE;
    d.DepthBias             = D3D12_DEFAULT_DEPTH_BIAS;
    d.DepthBiasClamp        = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
    d.SlopeScaledDepthBias  = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
    d.DepthClipEnable       = TRUE;
    d.MultisampleEnable     = FALSE;
    d.AntialiasedLineEnable = FALSE;
    d.ForcedSampleCount     = 0;
    d.ConservativeRaster    = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
    return d;
}

// Default blend state (no blending, write all channels)
inline D3D12_BLEND_DESC DefaultBlendDesc()
{
    D3D12_BLEND_DESC d = {};
    d.AlphaToCoverageEnable  = FALSE;
    d.IndependentBlendEnable = FALSE;
    d.RenderTarget[0].BlendEnable            = FALSE;
    d.RenderTarget[0].LogicOpEnable          = FALSE;
    d.RenderTarget[0].SrcBlend              = D3D12_BLEND_ONE;
    d.RenderTarget[0].DestBlend             = D3D12_BLEND_ZERO;
    d.RenderTarget[0].BlendOp               = D3D12_BLEND_OP_ADD;
    d.RenderTarget[0].SrcBlendAlpha         = D3D12_BLEND_ONE;
    d.RenderTarget[0].DestBlendAlpha        = D3D12_BLEND_ZERO;
    d.RenderTarget[0].BlendOpAlpha          = D3D12_BLEND_OP_ADD;
    d.RenderTarget[0].LogicOp               = D3D12_LOGIC_OP_NOOP;
    d.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    return d;
}
