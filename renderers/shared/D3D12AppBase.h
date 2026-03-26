#pragma once
// ---------------------------------------------------------------------------
// D3D12AppBase — common base class for all Direct3D 12 renderers.
//
// Provides:
//   - Common member variables (device, command queue, fence, readback buffer)
//   - CreateDevice()  — adapter enumeration + D3D12 object creation
//   - WaitForGPU()    — CPU–GPU fence synchronisation
//   - WToString()       — wide-string to UTF-8 helper
//   - Run()           — executes the headless pipeline in order
//
// Subclasses must implement four pure virtual methods:
//   CreatePipelines()       — root signature + PSO compilation
//   CreateSceneResources()  — UAV textures, vertex buffers, constant buffers, …
//   Dispatch()              — record and submit the GPU work
//   SaveOutput()            — map the readback buffer and write the image file
// ---------------------------------------------------------------------------
#include "D3D12Helpers.h"

class D3D12AppBase
{
public:
    D3D12AppBase(UINT width, UINT height, int adapterIndex,
                 std::wstring outputPath);
    virtual ~D3D12AppBase();

    // Runs the full headless pipeline:
    //   CreateDevice → CreatePipelines → CreateSceneResources
    //   → Dispatch → WaitForGPU → SaveOutput
    virtual void Run();

protected:
    // ── Dimensions & configuration ───────────────────────────────────────────
    UINT         m_width;
    UINT         m_height;
    int          m_adapterIndex;
    std::wstring m_outputPath;

    // ── Core Direct3D 12 objects ─────────────────────────────────────────────
    ComPtr<ID3D12Device>              m_device;
    ComPtr<ID3D12CommandQueue>        m_commandQueue;
    ComPtr<ID3D12CommandAllocator>    m_commandAllocator;
    ComPtr<ID3D12GraphicsCommandList> m_commandList;

    // ── CPU–GPU synchronisation ──────────────────────────────────────────────
    ComPtr<ID3D12Fence> m_fence;
    HANDLE              m_fenceEvent = nullptr;
    UINT64              m_fenceValue = 0;

    // ── Readback buffer (GPU texture → CPU-readable memory) ──────────────────
    ComPtr<ID3D12Resource> m_readbackBuffer;
    UINT64                 m_readbackRowPitch = 0;  // aligned to 256 bytes

    // ── Common infrastructure ────────────────────────────────────────────────
    // Enumerate adapters by m_adapterIndex, create device, command queue,
    // command allocator, command list (closed), fence + event.
    void CreateDevice();

    // Signal the fence and stall the CPU until the GPU reaches that value.
    // Override in windowed subclasses to also update the swap-chain frame index.
    virtual void WaitForGPU();

    // Wide-string → UTF-8 conversion (used by SaveOutput implementations).
    static std::string WToString(const std::wstring& w);

    // ── Renderer-specific steps (must be implemented by each subclass) ────────
    virtual void CreatePipelines()      = 0;  // compile shaders, build PSO
    virtual void CreateSceneResources() = 0;  // allocate GPU resources
    virtual void Dispatch()             = 0;  // record + submit GPU work
    virtual void SaveOutput()           = 0;  // readback + write image file
};
