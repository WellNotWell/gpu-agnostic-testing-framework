#include "D3D12AppBase.h"
#include <filesystem>

// ---------------------------------------------------------------------------
D3D12AppBase::D3D12AppBase(UINT width, UINT height,
                            int adapterIndex,
                            std::wstring outputPath)
    : m_width(width)
    , m_height(height)
    , m_adapterIndex(adapterIndex)
    , m_outputPath(std::move(outputPath))
{}

// ---------------------------------------------------------------------------
D3D12AppBase::~D3D12AppBase()
{
    if (m_fenceEvent)
    {
        WaitForGPU();
        CloseHandle(m_fenceEvent);
    }
}

// ---------------------------------------------------------------------------
void D3D12AppBase::Run()
{
    CreateDevice();
    CreatePipelines();
    CreateSceneResources();
    Dispatch();
    WaitForGPU();
    SaveOutput();
}

// ---------------------------------------------------------------------------
// CreateDevice — enumerate hardware adapters, select by m_adapterIndex,
// create the D3D12 device, command queue, command allocator, command list
// (immediately closed), fence, and fence event.
// ---------------------------------------------------------------------------
void D3D12AppBase::CreateDevice()
{
    ComPtr<IDXGIFactory4> factory;
    ThrowIfFailed(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");

    // Walk all hardware adapters and pick the one at m_adapterIndex (index
    // counts only hardware adapters; WARP software adapter is skipped).
    ComPtr<IDXGIAdapter1> adapter;
    int hwIdx = 0;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
    {
        DXGI_ADAPTER_DESC1 desc;
        adapter->GetDesc1(&desc);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) { adapter.Reset(); continue; }
        if (hwIdx == m_adapterIndex)
        {
            wprintf(L"GPU %d selected: %s  (VRAM: %zu MB)\n",
                    hwIdx, desc.Description,
                    desc.DedicatedVideoMemory / (1024 * 1024));
            break;
        }
        ++hwIdx;
        adapter.Reset();
    }
    if (!adapter)
        throw std::runtime_error(
            "Adapter index out of range. Run with --list-adapters.");

    ThrowIfFailed(
        D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0,
                          IID_PPV_ARGS(&m_device)),
        "D3D12CreateDevice");

    D3D12_COMMAND_QUEUE_DESC qd = {};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ThrowIfFailed(m_device->CreateCommandQueue(&qd, IID_PPV_ARGS(&m_commandQueue)),
                  "CreateCommandQueue");

    ThrowIfFailed(
        m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                         IID_PPV_ARGS(&m_commandAllocator)),
        "CreateCommandAllocator");

    ThrowIfFailed(
        m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                    m_commandAllocator.Get(), nullptr,
                                    IID_PPV_ARGS(&m_commandList)),
        "CreateCommandList");
    ThrowIfFailed(m_commandList->Close(), "Close command list");

    ThrowIfFailed(
        m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)),
        "CreateFence");
    m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (!m_fenceEvent)
        ThrowIfFailed(HRESULT_FROM_WIN32(GetLastError()), "CreateEvent");
}

// ---------------------------------------------------------------------------
// WaitForGPU — signal the next fence value and block the CPU until reached.
// ---------------------------------------------------------------------------
void D3D12AppBase::WaitForGPU()
{
    ++m_fenceValue;
    ThrowIfFailed(m_commandQueue->Signal(m_fence.Get(), m_fenceValue), "Signal");
    if (m_fence->GetCompletedValue() < m_fenceValue)
    {
        ThrowIfFailed(
            m_fence->SetEventOnCompletion(m_fenceValue, m_fenceEvent),
            "SetEventOnCompletion");
        WaitForSingleObject(m_fenceEvent, INFINITE);
    }
}

// ---------------------------------------------------------------------------
// WToString — convert a wide string to a std::string.
// ---------------------------------------------------------------------------
/*static*/ std::string D3D12AppBase::WToString(const std::wstring& w)
{
    if (w.empty()) return {};
    return std::filesystem::path(w).string();
}
