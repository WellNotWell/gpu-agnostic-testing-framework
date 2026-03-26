#pragma once
#include "stdafx.h"

// Headless compute-shader renderer demonstrating HDR Clipping Exploit (FLIP weakness #3).
// Floor emits [200..10000] nits via vendor-specific FP hash; both clip to white on SDR.
// Output: R32G32B32A32_FLOAT, no tone-mapping, saved as OpenEXR.
class D3D12Supernova
{
public:
    D3D12Supernova(UINT width, UINT height, int adapterIndex,
                   std::wstring outputPath);
    void Run();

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
    HANDLE                            m_fenceEvent  = nullptr;
    UINT64                            m_fenceValue  = 0;

    ComPtr<ID3D12RootSignature>       m_rootSignature;
    ComPtr<ID3D12PipelineState>       m_pso;
    ComPtr<ID3D12DescriptorHeap>      m_descHeap;
    ComPtr<ID3D12Resource>            m_outputTexture;
    ComPtr<ID3D12Resource>            m_readbackBuffer;
    UINT64                            m_readbackRowPitch = 0;

    void CreateDevice();
    void CreateComputePipeline();
    void CreateResources();
    void Dispatch();
    void WaitForGPU();
    void SaveEXR();

    static std::string WToUtf8(const std::wstring& w);
};
