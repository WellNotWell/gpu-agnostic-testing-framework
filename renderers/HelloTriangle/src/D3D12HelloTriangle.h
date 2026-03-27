#pragma once
#include "D3D12AppBase.h"

class D3D12HelloTriangle : public D3D12AppBase {
public:
    D3D12HelloTriangle(UINT width, UINT height, int adapterIndex, std::wstring outputPath);

    void OnInit(HWND hWnd);
    void OnRender();
    void OnDestroy();

    bool IsCaptureDone() const { return m_captureDone; }

private:
    static constexpr UINT FrameCount = 2;

    float m_aspectRatio;
    D3D12_VIEWPORT m_viewport;
    D3D12_RECT m_scissorRect;

    HWND m_hWnd = nullptr;

    bool m_captureRequested;
    bool m_captureDone = false;

    ComPtr<IDXGISwapChain3> m_swapChain;
    ComPtr<ID3D12Resource> m_renderTargets[FrameCount];
    ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    UINT m_rtvDescriptorSize = 0;
    UINT m_frameIndex = 0;

    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12PipelineState> m_pipelineState;

    ComPtr<ID3D12Resource> m_vertexBuffer;
    D3D12_VERTEX_BUFFER_VIEW m_vertexBufferView = {};

    void CreatePipelines() override;
    void CreateSceneResources() override;
    void Dispatch() override;
    void SaveOutput() override;

    void WaitForGPU() override;

    void PopulateCommandList(bool doCapture);
};
