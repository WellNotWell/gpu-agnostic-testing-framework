#pragma once
#include "stdafx.h"

// ---------------------------------------------------------------------------
// D3D12PathTracer
//
// Headless (no window) compute-shader Cornell Box path tracer.
// Renders to an R8G8B8A8 texture via UAV, then saves as PNG.
//
// Sources of vendor-specific floating-point divergence:
//   - sin() in hash21()  → Monte Carlo sample directions differ per GPU
//   - sqrt() in sphere intersection → near-discriminant hits differ
//   - pow() in Fresnel and gamma correction → colour accumulation differs
//   - normalize() (rsqrt) across multiple bounces → compounding FP errors
//
// Expected FLIP error between NVIDIA RTX and Intel UHD: ~5-15 %
// ---------------------------------------------------------------------------
class D3D12PathTracer
{
public:
    D3D12PathTracer(UINT width, UINT height, int adapterIndex, std::wstring outputPath);
    void Run();   // configure, dispatch, readback, save PNG, print stats

private:
    UINT         m_width;
    UINT         m_height;
    int          m_adapterIndex;
    std::wstring m_outputPath;

    ComPtr<ID3D12Device>              m_device;
    ComPtr<ID3D12CommandQueue>        m_commandQueue;
    ComPtr<ID3D12CommandAllocator>    m_commandAllocator;
    ComPtr<ID3D12GraphicsCommandList> m_commandList;
    ComPtr<ID3D12Fence>               m_fence;
    HANDLE                            m_fenceEvent = nullptr;
    UINT64                            m_fenceValue = 0;

    ComPtr<ID3D12RootSignature>       m_rootSignature;
    ComPtr<ID3D12PipelineState>       m_pso;
    ComPtr<ID3D12DescriptorHeap>      m_descHeap;   // CBV_SRV_UAV heap
    ComPtr<ID3D12Resource>            m_outputTexture;
    ComPtr<ID3D12Resource>            m_readbackBuffer;
    UINT64                            m_readbackRowPitch = 0;

    void CreateDevice();
    void CreateComputePipeline();
    void CreateResources();
    void Dispatch();
    void WaitForGPU();
    void SavePNG();

    static std::string WToUtf8(const std::wstring& w);
};
