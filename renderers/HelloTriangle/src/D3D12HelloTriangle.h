#pragma once
#include "stdafx.h"

// ---------------------------------------------------------------------------
// D3D12HelloTriangle
//
// Renders a single RGB triangle using Direct3D 12.
// Extended from Microsoft's HelloTriangle sample with:
//   - GPU adapter selection by index
//   - PNG screenshot capture via --output flag
//   - Console reporting of selected GPU name and VRAM
// ---------------------------------------------------------------------------
class D3D12HelloTriangle
{
public:
    D3D12HelloTriangle(UINT         width,
                       UINT         height,
                       int          adapterIndex,
                       std::wstring outputPath);

    void OnInit(HWND hWnd);
    void OnRender();
    void OnDestroy();

    // Returns true after the screenshot has been saved (signals main loop to quit)
    bool IsCaptureDone() const { return m_captureDone; }

private:
    static constexpr UINT FrameCount = 2;

    // --- Display ---
    UINT  m_width;
    UINT  m_height;
    float m_aspectRatio;

    D3D12_VIEWPORT m_viewport;
    D3D12_RECT     m_scissorRect;

    // --- Config ---
    int          m_adapterIndex;
    std::wstring m_outputPath;        // empty = interactive, no save
    bool         m_captureRequested;  // true when --output was given
    bool         m_captureDone = false;

    // --- Core D3D12 objects ---
    ComPtr<IDXGISwapChain3>            m_swapChain;
    ComPtr<ID3D12Device>               m_device;
    ComPtr<ID3D12Resource>             m_renderTargets[FrameCount];
    ComPtr<ID3D12CommandAllocator>     m_commandAllocator;
    ComPtr<ID3D12CommandQueue>         m_commandQueue;
    ComPtr<ID3D12RootSignature>        m_rootSignature;
    ComPtr<ID3D12DescriptorHeap>       m_rtvHeap;
    ComPtr<ID3D12PipelineState>        m_pipelineState;
    ComPtr<ID3D12GraphicsCommandList>  m_commandList;
    UINT m_rtvDescriptorSize = 0;

    // --- Scene resources ---
    ComPtr<ID3D12Resource>   m_vertexBuffer;
    D3D12_VERTEX_BUFFER_VIEW m_vertexBufferView = {};

    // --- Readback buffer (for screenshot) ---
    ComPtr<ID3D12Resource> m_readbackBuffer;
    UINT m_readbackRowPitch = 0;   // row pitch aligned to 256 bytes

    // --- Synchronisation ---
    UINT              m_frameIndex  = 0;
    HANDLE            m_fenceEvent  = nullptr;
    ComPtr<ID3D12Fence> m_fence;
    UINT64            m_fenceValue  = 0;

    // --- Internals ---
    void LoadPipeline(HWND hWnd);
    void LoadAssets();
    void PopulateCommandList(bool captureThisFrame);
    void WaitForGPU();
    void SaveCapture();

    static std::string WToUtf8(const std::wstring& w);
};
