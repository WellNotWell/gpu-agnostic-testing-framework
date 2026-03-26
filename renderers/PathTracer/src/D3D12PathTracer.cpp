#include "D3D12PathTracer.h"

extern "C" int stbi_write_png(const char* filename, int x, int y, int comp,
                               const void* data, int stride_bytes);

// ---------------------------------------------------------------------------
// HLSL — Cornell Box path tracer (compute shader, cs_5_0)
//
// Vendor-FP-differing operations (key for measurable FLIP error):
//   hash21()   uses sin()  — transcendental; ±1-2 ULP differs between vendors
//   intersect  uses sqrt() — discriminant near-zero cases resolve differently
//   F_Schlick  uses pow()  — Fresnel: 5-th power with clamped cosTheta
//   gamma      uses pow()  — 1/2.2 power applied to all channels per pixel
//   normalize  uses rsqrt() (implicit) — direction vectors after each bounce
//
// With 8 SPP and 2 bounces these accumulate into measurable per-pixel error.
// ---------------------------------------------------------------------------
#include "CompiledShader.h"

// ---------------------------------------------------------------------------
// D3D12PathTracer implementation
// ---------------------------------------------------------------------------

D3D12PathTracer::D3D12PathTracer(UINT width, UINT height,
                                 int adapterIndex, std::wstring outputPath)
    : D3D12AppBase(width, height, adapterIndex, std::move(outputPath))
{}

// ---------------------------------------------------------------------------
void D3D12PathTracer::CreatePipelines()
{
    // ── Root signature: root constants (b0) + descriptor table (UAV u0) ──
    {
        D3D12_DESCRIPTOR_RANGE uavRange = {};
        uavRange.RangeType          = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
        uavRange.NumDescriptors     = 1;
        uavRange.BaseShaderRegister = 0;
        uavRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER rootParams[2] = {};
        // Param 0: root constants (width, height) at b0
        rootParams[0].ParameterType            = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        rootParams[0].Constants.ShaderRegister = 0;
        rootParams[0].Constants.RegisterSpace  = 0;
        rootParams[0].Constants.Num32BitValues = 2;
        rootParams[0].ShaderVisibility         = D3D12_SHADER_VISIBILITY_ALL;
        // Param 1: descriptor table → UAV u0
        rootParams[1].ParameterType                       = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rootParams[1].DescriptorTable.NumDescriptorRanges = 1;
        rootParams[1].DescriptorTable.pDescriptorRanges   = &uavRange;
        rootParams[1].ShaderVisibility                    = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_ROOT_SIGNATURE_DESC rsd = {};
        rsd.NumParameters = 2;
        rsd.pParameters   = rootParams;
        rsd.Flags         = D3D12_ROOT_SIGNATURE_FLAG_NONE;

        ComPtr<ID3DBlob> sigBlob, errBlob;
        ThrowIfFailed(
            D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1,
                                        &sigBlob, &errBlob),
            "D3D12SerializeRootSignature");
        ThrowIfFailed(
            m_device->CreateRootSignature(0,
                sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
                IID_PPV_ARGS(&m_rootSignature)),
            "CreateRootSignature");
    }

    D3D12_COMPUTE_PIPELINE_STATE_DESC psoDesc = {};
    psoDesc.pRootSignature = m_rootSignature.Get();
    psoDesc.CS             = { g_ComputeShader, sizeof(g_ComputeShader) };
    ThrowIfFailed(
        m_device->CreateComputePipelineState(&psoDesc, IID_PPV_ARGS(&m_pso)),
        "CreateComputePipelineState");
}

// ---------------------------------------------------------------------------
void D3D12PathTracer::CreateSceneResources()
{
    // ── UAV descriptor heap (1 slot) ──
    {
        D3D12_DESCRIPTOR_HEAP_DESC dhd = {};
        dhd.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        dhd.NumDescriptors = 1;
        dhd.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        ThrowIfFailed(
            m_device->CreateDescriptorHeap(&dhd, IID_PPV_ARGS(&m_descHeap)),
            "CreateDescriptorHeap");
    }

    // ── Output texture (R8G8B8A8_UNORM, UAV) ──
    {
        D3D12_RESOURCE_DESC td = {};
        td.Dimension          = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width              = m_width;
        td.Height             = m_height;
        td.DepthOrArraySize   = 1;
        td.MipLevels          = 1;
        td.Format             = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc         = { 1, 0 };
        td.Layout             = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        td.Flags              = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

        auto hp = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
        ThrowIfFailed(
            m_device->CreateCommittedResource(
                &hp, D3D12_HEAP_FLAG_NONE,
                &td, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                nullptr, IID_PPV_ARGS(&m_outputTexture)),
            "CreateOutputTexture");

        D3D12_UNORDERED_ACCESS_VIEW_DESC uavd = {};
        uavd.ViewDimension        = D3D12_UAV_DIMENSION_TEXTURE2D;
        uavd.Format               = DXGI_FORMAT_R8G8B8A8_UNORM;
        uavd.Texture2D.MipSlice   = 0;
        m_device->CreateUnorderedAccessView(
            m_outputTexture.Get(), nullptr, &uavd,
            m_descHeap->GetCPUDescriptorHandleForHeapStart());
    }

    // ── Readback buffer ──
    {
        // Row pitch must be aligned to D3D12_TEXTURE_DATA_PITCH_ALIGNMENT (256)
        UINT rawPitch = m_width * 4;
        m_readbackRowPitch = (rawPitch + 255) & ~255u;
        UINT64 bufferSize = m_readbackRowPitch * m_height;

        auto hp = HeapProps(D3D12_HEAP_TYPE_READBACK);
        auto bd = BufferDesc(bufferSize);
        ThrowIfFailed(
            m_device->CreateCommittedResource(
                &hp, D3D12_HEAP_FLAG_NONE,
                &bd, D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr, IID_PPV_ARGS(&m_readbackBuffer)),
            "CreateReadbackBuffer");
    }
}

// ---------------------------------------------------------------------------
void D3D12PathTracer::Dispatch()
{
    ThrowIfFailed(m_commandAllocator->Reset(), "CommandAllocator::Reset");
    ThrowIfFailed(m_commandList->Reset(m_commandAllocator.Get(), nullptr),
                  "CommandList::Reset");

    m_commandList->SetComputeRootSignature(m_rootSignature.Get());
    m_commandList->SetDescriptorHeaps(1, m_descHeap.GetAddressOf());
    m_commandList->SetComputeRootDescriptorTable(
        1, m_descHeap->GetGPUDescriptorHandleForHeapStart());

    UINT constants[2] = { m_width, m_height };
    m_commandList->SetComputeRoot32BitConstants(0, 2, constants, 0);

    m_commandList->SetPipelineState(m_pso.Get());
    m_commandList->Dispatch((m_width + 7) / 8, (m_height + 7) / 8, 1);

    // Transition → COPY_SOURCE
    auto barrier = TransitionBarrier(m_outputTexture.Get(),
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COPY_SOURCE);
    m_commandList->ResourceBarrier(1, &barrier);

    // Copy texture → readback buffer
    D3D12_TEXTURE_COPY_LOCATION srcLoc = {};
    srcLoc.pResource        = m_outputTexture.Get();
    srcLoc.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    srcLoc.SubresourceIndex = 0;

    D3D12_TEXTURE_COPY_LOCATION dstLoc = {};
    dstLoc.pResource                          = m_readbackBuffer.Get();
    dstLoc.Type                               = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dstLoc.PlacedFootprint.Offset             = 0;
    dstLoc.PlacedFootprint.Footprint.Format   = DXGI_FORMAT_R8G8B8A8_UNORM;
    dstLoc.PlacedFootprint.Footprint.Width    = m_width;
    dstLoc.PlacedFootprint.Footprint.Height   = m_height;
    dstLoc.PlacedFootprint.Footprint.Depth    = 1;
    dstLoc.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(m_readbackRowPitch);

    m_commandList->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

    ThrowIfFailed(m_commandList->Close(), "Close command list");

    ID3D12CommandList* lists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(1, lists);
}

// ---------------------------------------------------------------------------
void D3D12PathTracer::SaveOutput()
{
    if (m_outputPath.empty()) return;

    const UINT W = m_width;
    const UINT H = m_height;

    // Map readback buffer (each row is m_readbackRowPitch bytes wide)
    void* mapped = nullptr;
    D3D12_RANGE readRange = { 0, m_readbackRowPitch * H };
    ThrowIfFailed(m_readbackBuffer->Map(0, &readRange, &mapped), "Map readback");

    // Pack to contiguous RGBA8 (remove row-pitch padding)
    std::vector<uint8_t> pixels(static_cast<size_t>(W) * H * 4);
    const uint8_t* src = static_cast<const uint8_t*>(mapped);
    for (UINT row = 0; row < H; ++row)
        std::memcpy(pixels.data() + row * W * 4,
                    src + row * m_readbackRowPitch, W * 4);

    D3D12_RANGE zeroRange = {};
    m_readbackBuffer->Unmap(0, &zeroRange);

    std::string path = WToString(m_outputPath);
    if (!stbi_write_png(path.c_str(), (int)W, (int)H, 4,
                        pixels.data(), (int)(W * 4)))
        throw std::runtime_error("stbi_write_png failed: " + path);

    wprintf(L"[PathTracer] Saved: %s  (%u x %u)\n",
            m_outputPath.c_str(), W, H);
}
