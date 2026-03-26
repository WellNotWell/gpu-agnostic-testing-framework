#pragma once
#include "stdafx.h"

// ---------------------------------------------------------------------------
// D3D12GrazingSpec
//
// Headless compute-shader renderer: specular surfaces observed at grazing
// angles — specifically designed to maximise floating-point divergence in
// Cook-Torrance BRDF evaluation between different GPU vendors.
//
// Why grazing angles stress FP math:
//
//   GGX NDF:  D = a² / (π · (NdotH²·(a²-1)+1)²)
//     With tiny α (roughness = 0.005-0.02) and NdotH ≈ 1 the denominator
//     approaches 0, so 1 ULP difference in NdotH → large ΔD.
//     NdotH = dot(N, normalize(L+V)).  At grazing, L+V is nearly parallel
//     to the surface — normalize() operates on a near-zero y-component,
//     making rsqrt() sensitive to vendor-specific ULP rounding.
//
//   Smith G:  Gx = NdotX / (NdotX·(1-k)+k),  k = (α+1)²/8
//     At grazing NdotV ≈ 0.001 → G ≈ NdotV / k.  A 1 ULP shift in NdotV
//     (≈ 6×10⁻⁸) divides through k ≈ 0.13, amplifying ~8×.  After
//     multiplying by D ≈ 200 000 the visible pixel difference is ~0.1.
//
//   Fresnel:  F = F0 + (1-F0) · pow(1-VdotH, 5)
//     At grazing VdotH ≈ 0 → pow() ≈ 1; gradient w.r.t. VdotH is steep,
//     so small VdotH errors from the half-vector renormalisation diverge.
//
//   Reflected ray; two bounces compound both problems above.
//
// Scene:
//   - Camera at y = 0.05 m, ~0.2° below horizontal (true grazing view).
//   - Mirror-steel floor (roughness = 0.008, metallic = 0.98).
//   - Four polished metallic spheres (chrome, gold, copper, platinum).
//   - Six small, very bright point lights placed just above the floor so
//     that highlights only appear at very narrow half-vector windows.
//   - One reflection bounce from all surfaces (metallic > 0.5).
// ---------------------------------------------------------------------------
class D3D12GrazingSpec
{
public:
    D3D12GrazingSpec(UINT width, UINT height, int adapterIndex,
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
    void SavePNG();

    static std::string WToUtf8(const std::wstring& w);
};
