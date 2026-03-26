#pragma once
#include "D3D12AppBase.h"

// ---------------------------------------------------------------------------
// D3D12HelloTriangle
//
// Renders a single RGB triangle using Direct3D 12.
// Extended from Microsoft's HelloTriangle sample with:
//   - GPU adapter selection by index
//   - PNG screenshot capture via --output flag
//   - Console reporting of selected GPU name and VRAM
// ---------------------------------------------------------------------------
class D3D12HelloTriangle : public D3D12HeadlessBase
{
public:
    D3D12HelloTriangle(UINT         width,
                       UINT         height,
                       int          adapterIndex,
                       std::wstring outputPath);

    // Windowed entry points (used by Main.cpp message loop).
    // OnInit stores the HWND and calls the base infrastructure + pipeline setup.
    void OnInit(HWND hWnd);
    void OnRender();
    void OnDestroy();

    // Returns true after the screenshot has been saved (signals main loop to quit).
    bool IsCaptureDone() const { return m_captureDone; }

private:
    static constexpr UINT FrameCount = 2;

    // ── Display ───────────────────────────────────────────────────────────────
    float          m_aspectRatio;
    D3D12_VIEWPORT m_viewport;
    D3D12_RECT     m_scissorRect;

    // ── Window ────────────────────────────────────────────────────────────────
    HWND m_hWnd = nullptr;

    // ── Config ────────────────────────────────────────────────────────────────
    bool m_captureRequested;   // true when --output was given
    bool m_captureDone = false;

    // ── Swap chain ────────────────────────────────────────────────────────────
    ComPtr<IDXGISwapChain3>      m_swapChain;
    ComPtr<ID3D12Resource>       m_renderTargets[FrameCount];
    ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    UINT                         m_rtvDescriptorSize = 0;
    UINT                         m_frameIndex        = 0;

    // ── Pipeline ──────────────────────────────────────────────────────────────
    ComPtr<ID3D12RootSignature>      m_rootSignature;
    ComPtr<ID3D12PipelineState>      m_pipelineState;

    // ── Scene resources ───────────────────────────────────────────────────────
    ComPtr<ID3D12Resource>   m_vertexBuffer;
    D3D12_VERTEX_BUFFER_VIEW m_vertexBufferView = {};

    // ── Pure virtual implementations ──────────────────────────────────────────
    // CreatePipelines:      swap chain, RTVs, root signature, shaders, PSO.
    // CreateSceneResources: readback buffer + vertex buffer.
    // Dispatch:             populate command list, execute, present.
    // SaveOutput:           map readback buffer and write PNG.
    void CreatePipelines()      override;
    void CreateSceneResources() override;
    void Dispatch()             override;
    void SaveOutput()           override;

    // Extends base WaitForGPU() to also update m_frameIndex from the swap chain.
    void WaitForGPU() override;

    void PopulateCommandList(bool doCapture);
};
