#pragma once
#include "D3D12AppBase.h"

// Headless compute-shader renderer demonstrating HDR Clipping Exploit (FLIP weakness #3).
// Floor emits [200..10000] nits via vendor-specific FP hash; both clip to white on SDR.
// Output: R32G32B32A32_FLOAT, no tone-mapping, saved as OpenEXR.
class D3D12Supernova : public D3D12HeadlessBase
{
public:
    D3D12Supernova(UINT width, UINT height, int adapterIndex,
                   std::wstring outputPath);

private:
    ComPtr<ID3D12RootSignature>       m_rootSignature;
    ComPtr<ID3D12PipelineState>       m_pso;
    ComPtr<ID3D12DescriptorHeap>      m_descHeap;
    ComPtr<ID3D12Resource>            m_outputTexture;

    void CreatePipelines()      override;  // compile shader, root sig, PSO
    void CreateSceneResources() override;  // HDR output texture + readback buffer
    void Dispatch()             override;  // record and submit compute work
    void SaveOutput()           override;  // map readback buffer + write EXR
};
