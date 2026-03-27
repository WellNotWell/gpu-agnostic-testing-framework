#pragma once
#include "D3D12Helpers.h"

class D3D12AppBase {
public:
    D3D12AppBase(UINT width, UINT height, int adapterIndex, std::wstring outputPath);
    virtual ~D3D12AppBase();

    virtual void Run();

protected:
    UINT m_width;
    UINT m_height;
    int m_adapterIndex;
    std::wstring m_outputPath;

    ComPtr<ID3D12Device> m_device;
    ComPtr<ID3D12CommandQueue> m_commandQueue;
    ComPtr<ID3D12CommandAllocator> m_commandAllocator;
    ComPtr<ID3D12GraphicsCommandList> m_commandList;

    ComPtr<ID3D12Fence> m_fence;
    HANDLE m_fenceEvent = nullptr;
    UINT64 m_fenceValue = 0;

    ComPtr<ID3D12Resource> m_readbackBuffer;
    UINT64 m_readbackRowPitch = 0;

    void CreateDevice();
    virtual void WaitForGPU();
    static std::string WToString(const std::wstring& w);

    virtual void CreatePipelines() = 0;
    virtual void CreateSceneResources() = 0;
    virtual void Dispatch() = 0;
    virtual void SaveOutput() = 0;
};
