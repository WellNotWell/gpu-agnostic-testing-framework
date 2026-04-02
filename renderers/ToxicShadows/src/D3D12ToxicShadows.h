#pragma once
#include "D3D12AppBase.h"

class D3D12ToxicShadows : public D3D12AppBase {
public:
    D3D12ToxicShadows(UINT width, UINT height, int adapterIndex, std::wstring outputPath);

private:
    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12PipelineState> m_pso;
    ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    ComPtr<ID3D12Resource> m_renderTarget;

    void CreatePipelines() override;
    void CreateSceneResources() override;
    void Dispatch() override;
    void SaveOutput() override;
};
