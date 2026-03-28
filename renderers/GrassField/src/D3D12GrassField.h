#pragma once
#include "D3D12AppBase.h"

class D3D12GrassField : public D3D12AppBase {
public:
    D3D12GrassField(UINT width, UINT height, int adapterIndex, std::wstring outputPath);

private:
    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12PipelineState> m_computePSO;
    ComPtr<ID3D12PipelineState> m_graphicsPSO;

    ComPtr<ID3D12DescriptorHeap> m_descHeap;
    ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    ComPtr<ID3D12DescriptorHeap> m_dsvHeap;

    ComPtr<ID3D12Resource> m_renderTarget;
    ComPtr<ID3D12Resource> m_depthStencil;
    ComPtr<ID3D12Resource> m_grassBuffer;

    UINT m_rtvDescriptorSize = 0;
    UINT m_grassCount = 500000;

    void CreatePipelines() override;
    void CreateSceneResources() override;
    void Dispatch() override;
    void SaveOutput() override;
};