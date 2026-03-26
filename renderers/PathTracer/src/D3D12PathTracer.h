#pragma once
#include "D3D12AppBase.h"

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
class D3D12PathTracer : public D3D12HeadlessBase
{
public:
    D3D12PathTracer(UINT width, UINT height, int adapterIndex,
                    std::wstring outputPath);

private:
    ComPtr<ID3D12RootSignature>       m_rootSignature;
    ComPtr<ID3D12PipelineState>       m_pso;
    ComPtr<ID3D12DescriptorHeap>      m_descHeap;   // CBV_SRV_UAV heap
    ComPtr<ID3D12Resource>            m_outputTexture;

    void CreatePipelines()      override;  // root sig + compile CS + PSO
    void CreateSceneResources() override;  // output texture + readback buffer
    void Dispatch()             override;  // record and submit compute work
    void SaveOutput()           override;  // map readback buffer + write PNG
};
