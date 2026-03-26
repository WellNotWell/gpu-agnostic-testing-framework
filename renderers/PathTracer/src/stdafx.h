#pragma once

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

inline D3D12_HEAP_PROPERTIES HeapProps(D3D12_HEAP_TYPE type)
{
    D3D12_HEAP_PROPERTIES p = {};
    p.Type = type;
    return p;
}

inline D3D12_RESOURCE_DESC BufferDesc(UINT64 sizeBytes)
{
    D3D12_RESOURCE_DESC d = {};
    d.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width            = sizeBytes;
    d.Height           = 1;
    d.DepthOrArraySize = 1;
    d.MipLevels        = 1;
    d.Format           = DXGI_FORMAT_UNKNOWN;
    d.SampleDesc       = { 1, 0 };
    d.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return d;
}

inline D3D12_RESOURCE_BARRIER TransitionBarrier(
    ID3D12Resource*       res,
    D3D12_RESOURCE_STATES before,
    D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER b = {};
    b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource   = res;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter  = after;
    return b;
}
