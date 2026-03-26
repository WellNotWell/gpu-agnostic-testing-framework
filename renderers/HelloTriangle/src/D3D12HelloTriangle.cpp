#include "D3D12HelloTriangle.h"

// stbi_write_png is implemented in stb_impl.cpp.
// Forward-declare here to avoid pulling stb headers into the D3D12 translation unit.
extern "C" int stbi_write_png(char const* filename, int x, int y, int comp,
                               const void* data, int stride_bytes);

// ---------------------------------------------------------------------------
// HLSL shader source (compiled at runtime with D3DCompile)
// ---------------------------------------------------------------------------
static const char* kShaderSource = R"HLSL(
struct PSInput {
    float4 position : SV_POSITION;
    float4 color    : COLOR;
};

PSInput VSMain(float4 position : POSITION, float4 color : COLOR)
{
    PSInput r;
    r.position = position;
    r.color    = color;
    return r;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    return input.color;
}
)HLSL";

// ---------------------------------------------------------------------------
// Vertex layout
// ---------------------------------------------------------------------------
struct Vertex
{
    float pos[3];
    float col[4];
};

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------
D3D12HelloTriangle::D3D12HelloTriangle(UINT         width,
                                       UINT         height,
                                       int          adapterIndex,
                                       std::wstring outputPath)
    : m_width(width)
    , m_height(height)
    , m_aspectRatio(static_cast<float>(width) / static_cast<float>(height))
    , m_adapterIndex(adapterIndex)
    , m_outputPath(std::move(outputPath))
    , m_captureRequested(!m_outputPath.empty())
{
    m_viewport    = { 0.f, 0.f, (float)m_width, (float)m_height, 0.f, 1.f };
    m_scissorRect = { 0, 0, (LONG)m_width, (LONG)m_height };
}

// ---------------------------------------------------------------------------
// LoadPipeline — device, swap chain, RTVs, readback buffer
// ---------------------------------------------------------------------------
void D3D12HelloTriangle::LoadPipeline(HWND hWnd)
{
    // ---- DXGI factory ----
    ComPtr<IDXGIFactory4> factory;
    ThrowIfFailed(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");

    // ---- Enumerate hardware adapters and select by index ----
    ComPtr<IDXGIAdapter1> selectedAdapter;
    {
        ComPtr<IDXGIAdapter1> adapter;
        int gpuIndex = 0;

        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
        {
            DXGI_ADAPTER_DESC1 desc;
            adapter->GetDesc1(&desc);
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
                continue;  // skip the WARP software renderer

            if (gpuIndex == m_adapterIndex)
            {
                selectedAdapter = adapter;
                wprintf(L"[HelloTriangle] GPU %d selected: %s  (VRAM: %zu MB)\n",
                    gpuIndex,
                    desc.Description,
                    desc.DedicatedVideoMemory / (1024 * 1024));
            }
            ++gpuIndex;
        }

        if (!selectedAdapter)
            throw std::runtime_error(
                "Adapter index out of range. "
                "Run with --list-adapters to see available GPUs.");
    }

    // ---- D3D12 device ----
    ThrowIfFailed(
        D3D12CreateDevice(selectedAdapter.Get(),
                          D3D_FEATURE_LEVEL_11_0,
                          IID_PPV_ARGS(&m_device)),
        "D3D12CreateDevice");

    // ---- Command queue ----
    {
        // Zero-init: Type  = D3D12_COMMAND_QUEUE_TYPE_DIRECT (0)
        //            Flags = D3D12_COMMAND_QUEUE_FLAG_NONE   (0)
        D3D12_COMMAND_QUEUE_DESC qd = {};
        ThrowIfFailed(m_device->CreateCommandQueue(&qd, IID_PPV_ARGS(&m_commandQueue)),
                      "CreateCommandQueue");
    }

    // ---- Swap chain ----
    {
        DXGI_SWAP_CHAIN_DESC1 sd = {};
        sd.BufferCount  = FrameCount;
        sd.Width        = m_width;
        sd.Height       = m_height;
        sd.Format       = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferUsage  = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.SwapEffect   = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        sd.SampleDesc   = { 1, 0 };

        ComPtr<IDXGISwapChain1> sc1;
        ThrowIfFailed(
            factory->CreateSwapChainForHwnd(m_commandQueue.Get(), hWnd,
                                            &sd, nullptr, nullptr, &sc1),
            "CreateSwapChainForHwnd");

        factory->MakeWindowAssociation(hWnd, DXGI_MWA_NO_ALT_ENTER);
        ThrowIfFailed(sc1.As(&m_swapChain));
        m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
    }

    // ---- RTV descriptor heap ----
    {
        D3D12_DESCRIPTOR_HEAP_DESC hd = {};
        hd.NumDescriptors = FrameCount;
        hd.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        ThrowIfFailed(m_device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&m_rtvHeap)),
                      "CreateDescriptorHeap (RTV)");
        m_rtvDescriptorSize =
            m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }

    // ---- RTVs ----
    for (UINT i = 0; i < FrameCount; ++i)
    {
        ThrowIfFailed(m_swapChain->GetBuffer(i, IID_PPV_ARGS(&m_renderTargets[i])));
        auto handle = DescHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart(),
                                 i, m_rtvDescriptorSize);
        m_device->CreateRenderTargetView(m_renderTargets[i].Get(), nullptr, handle);
    }

    // ---- Command allocator ----
    ThrowIfFailed(
        m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                         IID_PPV_ARGS(&m_commandAllocator)),
        "CreateCommandAllocator");

    // ---- Readback buffer (used when --output is given) ----
    // D3D12 requires texture row pitch to be aligned to 256 bytes.
    m_readbackRowPitch = (m_width * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1)
                         & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);

    UINT64 readbackSize = static_cast<UINT64>(m_readbackRowPitch) * m_height;
    auto heapProps = HeapProps(D3D12_HEAP_TYPE_READBACK);
    auto bufDesc   = BufferDesc(readbackSize);
    ThrowIfFailed(
        m_device->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE,
                                          &bufDesc, D3D12_RESOURCE_STATE_COPY_DEST,
                                          nullptr, IID_PPV_ARGS(&m_readbackBuffer)),
        "CreateCommittedResource (readback)");
}

// ---------------------------------------------------------------------------
// LoadAssets — root signature, PSO, command list, vertex buffer, fence
// ---------------------------------------------------------------------------
void D3D12HelloTriangle::LoadAssets()
{
    // ---- Root signature (empty — no shader parameters) ----
    {
        D3D12_ROOT_SIGNATURE_DESC rsd = {};
        rsd.NumParameters     = 0;
        rsd.pParameters       = nullptr;
        rsd.NumStaticSamplers = 0;
        rsd.pStaticSamplers   = nullptr;
        rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

        ComPtr<ID3DBlob> serialised, err;
        ThrowIfFailed(
            D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1,
                                        &serialised, &err),
            "D3D12SerializeRootSignature");

        ThrowIfFailed(
            m_device->CreateRootSignature(0,
                                          serialised->GetBufferPointer(),
                                          serialised->GetBufferSize(),
                                          IID_PPV_ARGS(&m_rootSignature)),
            "CreateRootSignature");
    }

    // ---- Compile HLSL shaders at runtime ----
    ComPtr<ID3DBlob> vs, ps, err;
    const UINT flags = 0;

    ThrowIfFailed(
        D3DCompile(kShaderSource, strlen(kShaderSource),
                   "shader", nullptr, nullptr,
                   "VSMain", "vs_5_0", flags, 0, &vs, &err),
        "D3DCompile VSMain");

    ThrowIfFailed(
        D3DCompile(kShaderSource, strlen(kShaderSource),
                   "shader", nullptr, nullptr,
                   "PSMain", "ps_5_0", flags, 0, &ps, &err),
        "D3DCompile PSMain");

    // ---- Pipeline state object ----
    {
        D3D12_INPUT_ELEMENT_DESC layout[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0,
              D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12,
              D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pso = {};
        pso.InputLayout           = { layout, _countof(layout) };
        pso.pRootSignature        = m_rootSignature.Get();
        pso.VS                    = { vs->GetBufferPointer(), vs->GetBufferSize() };
        pso.PS                    = { ps->GetBufferPointer(), ps->GetBufferSize() };
        pso.RasterizerState       = DefaultRasterizerDesc();
        pso.BlendState            = DefaultBlendDesc();
        pso.DepthStencilState.DepthEnable   = FALSE;
        pso.DepthStencilState.StencilEnable = FALSE;
        pso.SampleMask            = UINT_MAX;
        pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pso.NumRenderTargets      = 1;
        pso.RTVFormats[0]         = DXGI_FORMAT_R8G8B8A8_UNORM;
        pso.SampleDesc            = { 1, 0 };

        ThrowIfFailed(
            m_device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&m_pipelineState)),
            "CreateGraphicsPipelineState");
    }

    // ---- Command list ----
    ThrowIfFailed(
        m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                    m_commandAllocator.Get(),
                                    m_pipelineState.Get(),
                                    IID_PPV_ARGS(&m_commandList)),
        "CreateCommandList");
    ThrowIfFailed(m_commandList->Close());

    // ---- Vertex buffer: RGB triangle ----
    // The triangle is centred and sized relative to the aspect ratio,
    // matching the original Microsoft HelloTriangle sample.
    const Vertex verts[] = {
        { {  0.0f,   0.25f * m_aspectRatio, 0.0f }, { 1.f, 0.f, 0.f, 1.f } },  // top   — red
        { {  0.25f, -0.25f * m_aspectRatio, 0.0f }, { 0.f, 1.f, 0.f, 1.f } },  // right — green
        { { -0.25f, -0.25f * m_aspectRatio, 0.0f }, { 0.f, 0.f, 1.f, 1.f } },  // left  — blue
    };
    const UINT vbSize = sizeof(verts);

    {
        auto hp = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
        auto bd = BufferDesc(vbSize);
        ThrowIfFailed(
            m_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE,
                                              &bd, D3D12_RESOURCE_STATE_GENERIC_READ,
                                              nullptr, IID_PPV_ARGS(&m_vertexBuffer)),
            "CreateCommittedResource (vertex buffer)");
    }
    {
        void* p = nullptr;
        D3D12_RANGE r = { 0, 0 };
        ThrowIfFailed(m_vertexBuffer->Map(0, &r, &p));
        memcpy(p, verts, vbSize);
        m_vertexBuffer->Unmap(0, nullptr);
    }

    m_vertexBufferView.BufferLocation = m_vertexBuffer->GetGPUVirtualAddress();
    m_vertexBufferView.StrideInBytes  = sizeof(Vertex);
    m_vertexBufferView.SizeInBytes    = vbSize;

    // ---- Fence (for CPU–GPU synchronisation) ----
    ThrowIfFailed(
        m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)),
        "CreateFence");
    m_fenceValue = 1;

    m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (!m_fenceEvent)
        ThrowIfFailed(HRESULT_FROM_WIN32(GetLastError()), "CreateEvent");
}

// ---------------------------------------------------------------------------
// OnInit
// ---------------------------------------------------------------------------
void D3D12HelloTriangle::OnInit(HWND hWnd)
{
    LoadPipeline(hWnd);
    LoadAssets();
}

// ---------------------------------------------------------------------------
// OnRender — called every frame by the message loop
// ---------------------------------------------------------------------------
void D3D12HelloTriangle::OnRender()
{
    if (m_captureDone) return;

    // On the first frame (when --output was given), include readback commands.
    const bool doCapture = m_captureRequested;

    PopulateCommandList(doCapture);

    ID3D12CommandList* lists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(1, lists);

    ThrowIfFailed(m_swapChain->Present(1, 0), "Present");

    // Wait for this frame to finish — after this point the GPU is idle
    // and the readback buffer (if populated) is safe to Map.
    WaitForGPU();

    if (doCapture)
        SaveCapture();
}

// ---------------------------------------------------------------------------
// PopulateCommandList
// ---------------------------------------------------------------------------
void D3D12HelloTriangle::PopulateCommandList(bool doCapture)
{
    ThrowIfFailed(m_commandAllocator->Reset());
    ThrowIfFailed(m_commandList->Reset(m_commandAllocator.Get(), m_pipelineState.Get()));

    m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());
    m_commandList->RSSetViewports(1, &m_viewport);
    m_commandList->RSSetScissorRects(1, &m_scissorRect);

    // 1. Transition back buffer:  PRESENT → RENDER_TARGET
    {
        auto b = TransitionBarrier(m_renderTargets[m_frameIndex].Get(),
                                   D3D12_RESOURCE_STATE_PRESENT,
                                   D3D12_RESOURCE_STATE_RENDER_TARGET);
        m_commandList->ResourceBarrier(1, &b);
    }

    // 2. Clear + draw
    {
        auto rtv = DescHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart(),
                              m_frameIndex, m_rtvDescriptorSize);

        const float bgColor[] = { 0.0f, 0.2f, 0.4f, 1.0f };  // dark blue background
        m_commandList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        m_commandList->ClearRenderTargetView(rtv, bgColor, 0, nullptr);
        m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_commandList->IASetVertexBuffers(0, 1, &m_vertexBufferView);
        m_commandList->DrawInstanced(3, 1, 0, 0);
    }

    if (doCapture)
    {
        // 3a. Transition: RENDER_TARGET → COPY_SOURCE  (to allow GPU readback)
        {
            auto b = TransitionBarrier(m_renderTargets[m_frameIndex].Get(),
                                       D3D12_RESOURCE_STATE_RENDER_TARGET,
                                       D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_commandList->ResourceBarrier(1, &b);
        }

        // 3b. Copy back-buffer pixels → readback buffer
        //     Row pitch must match the aligned pitch used when creating the buffer.
        {
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp = {};
            fp.Offset              = 0;
            fp.Footprint.Format    = DXGI_FORMAT_R8G8B8A8_UNORM;
            fp.Footprint.Width     = m_width;
            fp.Footprint.Height    = m_height;
            fp.Footprint.Depth     = 1;
            fp.Footprint.RowPitch  = m_readbackRowPitch;

            D3D12_TEXTURE_COPY_LOCATION dst = {};
            dst.pResource        = m_readbackBuffer.Get();
            dst.Type             = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint   = fp;

            D3D12_TEXTURE_COPY_LOCATION src = {};
            src.pResource        = m_renderTargets[m_frameIndex].Get();
            src.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            src.SubresourceIndex = 0;

            m_commandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }

        // 3c. Transition: COPY_SOURCE → PRESENT  (required for swap-chain Present)
        {
            auto b = TransitionBarrier(m_renderTargets[m_frameIndex].Get(),
                                       D3D12_RESOURCE_STATE_COPY_SOURCE,
                                       D3D12_RESOURCE_STATE_PRESENT);
            m_commandList->ResourceBarrier(1, &b);
        }
    }
    else
    {
        // 3. Standard path: RENDER_TARGET → PRESENT
        auto b = TransitionBarrier(m_renderTargets[m_frameIndex].Get(),
                                   D3D12_RESOURCE_STATE_RENDER_TARGET,
                                   D3D12_RESOURCE_STATE_PRESENT);
        m_commandList->ResourceBarrier(1, &b);
    }

    ThrowIfFailed(m_commandList->Close());
}

// ---------------------------------------------------------------------------
// WaitForGPU — signal a fence value and stall the CPU until the GPU reaches it
// ---------------------------------------------------------------------------
void D3D12HelloTriangle::WaitForGPU()
{
    const UINT64 value = m_fenceValue++;
    ThrowIfFailed(m_commandQueue->Signal(m_fence.Get(), value));

    if (m_fence->GetCompletedValue() < value)
    {
        ThrowIfFailed(m_fence->SetEventOnCompletion(value, m_fenceEvent));
        WaitForSingleObject(m_fenceEvent, INFINITE);
    }

    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
}

// ---------------------------------------------------------------------------
// SaveCapture — map readback buffer and write PNG
// ---------------------------------------------------------------------------
void D3D12HelloTriangle::SaveCapture()
{
    // The GPU is idle (WaitForGPU was just called), so Map is safe.
    void* raw = nullptr;
    D3D12_RANGE readRange = { 0, static_cast<SIZE_T>(m_readbackRowPitch) * m_height };
    ThrowIfFailed(m_readbackBuffer->Map(0, &readRange, &raw), "Map readback buffer");

    // Remove the D3D12 row-alignment padding so pixels are tightly packed.
    std::vector<uint8_t> pixels(static_cast<size_t>(m_width) * m_height * 4);
    for (UINT y = 0; y < m_height; ++y)
    {
        const uint8_t* src = static_cast<const uint8_t*>(raw)
                             + static_cast<size_t>(y) * m_readbackRowPitch;
        uint8_t*       dst = pixels.data() + static_cast<size_t>(y) * m_width * 4;
        memcpy(dst, src, static_cast<size_t>(m_width) * 4);
    }

    D3D12_RANGE writeRange = { 0, 0 };
    m_readbackBuffer->Unmap(0, &writeRange);

    // Save as PNG using stb_image_write
    std::string path = WToUtf8(m_outputPath);
    int ok = stbi_write_png(path.c_str(),
                            static_cast<int>(m_width),
                            static_cast<int>(m_height),
                            4, pixels.data(),
                            static_cast<int>(m_width) * 4);
    if (!ok)
        throw std::runtime_error("stbi_write_png failed: " + path);

    wprintf(L"[HelloTriangle] Saved: %s  (%u x %u)\n",
            m_outputPath.c_str(), m_width, m_height);
    m_captureDone = true;
}

// ---------------------------------------------------------------------------
// OnDestroy
// ---------------------------------------------------------------------------
void D3D12HelloTriangle::OnDestroy()
{
    WaitForGPU();
    CloseHandle(m_fenceEvent);
}

// ---------------------------------------------------------------------------
// WToUtf8 helper
// ---------------------------------------------------------------------------
/*static*/ std::string D3D12HelloTriangle::WToUtf8(const std::wstring& w)
{
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}
