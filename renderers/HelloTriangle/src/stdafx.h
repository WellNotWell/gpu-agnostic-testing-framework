#pragma once

// Minimal D3D12/Windows includes — everything the project needs in one place.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <stdexcept>

using Microsoft::WRL::ComPtr;

// ---------------------------------------------------------------------------
// ThrowIfFailed — turns a failed HRESULT into a std::runtime_error
// ---------------------------------------------------------------------------
inline void ThrowIfFailed(HRESULT hr, const char* context = nullptr)
{
    if (SUCCEEDED(hr)) return;
    char buf[256];
    if (context)
        snprintf(buf, sizeof(buf), "%s  (HRESULT 0x%08X)", context, (unsigned)hr);
    else
        snprintf(buf, sizeof(buf), "D3D12 call failed  (HRESULT 0x%08X)", (unsigned)hr);
    throw std::runtime_error(buf);
}

// ---------------------------------------------------------------------------
// Minimal CD3DX12-style helpers (replaces d3dx12.h dependency)
// ---------------------------------------------------------------------------

// Heap properties
inline D3D12_HEAP_PROPERTIES HeapProps(D3D12_HEAP_TYPE type)
{
    D3D12_HEAP_PROPERTIES p = {};
    p.Type                 = type;
    p.CPUPageProperty      = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
    p.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
    return p;
}

// Buffer resource description
inline D3D12_RESOURCE_DESC BufferDesc(UINT64 sizeBytes)
{
    D3D12_RESOURCE_DESC d = {};
    d.Dimension          = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Alignment          = 0;
    d.Width              = sizeBytes;
    d.Height             = 1;
    d.DepthOrArraySize   = 1;
    d.MipLevels          = 1;
    d.Format             = DXGI_FORMAT_UNKNOWN;
    d.SampleDesc         = { 1, 0 };
    d.Layout             = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    d.Flags              = D3D12_RESOURCE_FLAG_NONE;
    return d;
}

// Transition resource barrier
inline D3D12_RESOURCE_BARRIER TransitionBarrier(
    ID3D12Resource* res,
    D3D12_RESOURCE_STATES before,
    D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER b = {};
    b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Flags                  = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    b.Transition.pResource   = res;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter  = after;
    return b;
}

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
    d.RenderTarget[0].BlendEnable           = FALSE;
    d.RenderTarget[0].LogicOpEnable         = FALSE;
    d.RenderTarget[0].SrcBlend             = D3D12_BLEND_ONE;
    d.RenderTarget[0].DestBlend            = D3D12_BLEND_ZERO;
    d.RenderTarget[0].BlendOp              = D3D12_BLEND_OP_ADD;
    d.RenderTarget[0].SrcBlendAlpha        = D3D12_BLEND_ONE;
    d.RenderTarget[0].DestBlendAlpha       = D3D12_BLEND_ZERO;
    d.RenderTarget[0].BlendOpAlpha         = D3D12_BLEND_OP_ADD;
    d.RenderTarget[0].LogicOp              = D3D12_LOGIC_OP_NOOP;
    d.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    return d;
}
