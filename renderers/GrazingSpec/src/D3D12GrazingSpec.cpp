#include "D3D12GrazingSpec.h"

extern "C" int stbi_write_png(const char* filename, int x, int y, int comp,
                               const void* data, int stride_bytes);

// ---------------------------------------------------------------------------
// HLSL — Specular / Grazing-angle stress renderer (compute shader, cs_5_0)
//
// FP divergence sources (all intentional, no protective clamping added):
//
//  1. GGX NDF spike:  D = a² / (π·den²)  where  den = NdotH²·(a²-1)+1
//     With a=0.005…0.02 and NdotH near 1, den ≈ 0 → D → +∞.
//     Any ULP error in NdotH propagates as ΔD = 2·a²·NdotH·(a²-1)·|ΔNdotH| / (π·den³).
//     At near-grazing half-vector angle this is O(10⁵)·|ΔNdotH|.
//
//  2. Half-vector normalisation at grazing:
//     H = normalize(L+V).  When L·y + V·y ≈ 0 (both rays graze the surface)
//     the unnormalised vector has a tiny y component.  rsqrt() of a small
//     value amplifies 1-ULP differences between vendor implementations.
//
//  3. Smith G at grazing:
//     G₁(x) = NdotX / (NdotX·(1-k)+k),  k = (α+1)²/8 ≈ 0.13 for α=0.01
//     NdotV ≈ 0.002 → G₁ ≈ NdotV/k.  Vendor difference of 1 ULP in NdotV
//     (≈6×10⁻⁸) produces ΔG₁ ≈ 4.6×10⁻⁷, then ×D produces visible error.
//
//  4. Schlick Fresnel at grazing:
//     F = F0 + (1-F0)·pow(1-VdotH, 5).  Half-vector VdotH ≈ 0.001-0.01 at
//     grazing; pow(~1-ε, 5) ≈ 1-5ε.  Vendor pow() error in the base amplifies
//     through 5× derivative.
//
//  5. Reflected ray compounding:
//     R = rd - 2·dot(rd,N)·N.  At grazing dot(rd,N) ≈ 0.002; 1 ULP error
//     in dot() shifts R, changing hit point, NdotL, NdotV in bounce 2 — the
//     errors from points 1-4 propagate multiplicatively.
//
// Scene layout (viewed from y=0.05, nearly horizontal):
//   Floor    : polished titanium-white steel,  α = 0.008,  metallic = 0.98
//   Sphere 0 : chrome (pure Fresnel mirror),   α = 0.005,  metallic = 1.0
//   Sphere 1 : gold,                            α = 0.012,  metallic = 1.0
//   Sphere 2 : copper,                          α = 0.018,  metallic = 1.0
//   Sphere 3 : platinum,                        α = 0.009,  metallic = 1.0
//   Sphere 4 : tiny mirror ball (floor-level),  α = 0.004,  metallic = 0.95
//   Sphere 5 : tiny mirror ball (floor-level),  α = 0.004,  metallic = 0.95
// ---------------------------------------------------------------------------
#include "CompiledShader.h"

// ---------------------------------------------------------------------------
//  D3D12GrazingSpec — C++ host
// ---------------------------------------------------------------------------

D3D12GrazingSpec::D3D12GrazingSpec(UINT width, UINT height,
                                    int adapterIndex,
                                    std::wstring outputPath)
    : D3D12AppBase(width, height, adapterIndex, std::move(outputPath))
{}

void D3D12GrazingSpec::CreatePipelines()
{
    D3D12_DESCRIPTOR_RANGE uavRange = {};
    uavRange.RangeType          = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    uavRange.NumDescriptors     = 1;
    uavRange.BaseShaderRegister = 0;

    D3D12_ROOT_PARAMETER params[2] = {};
    params[0].ParameterType            = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.Num32BitValues = 2;
    params[0].Constants.ShaderRegister = 0;
    params[0].ShaderVisibility         = D3D12_SHADER_VISIBILITY_ALL;

    params[1].ParameterType                       = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges   = &uavRange;
    params[1].ShaderVisibility                    = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC rsd = {};
    rsd.NumParameters = 2;
    rsd.pParameters   = params;
    rsd.Flags         = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ComPtr<ID3DBlob> rsBlob, rsErr;
    ThrowIfFailed(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1,
                                               &rsBlob, &rsErr),
                  "D3D12SerializeRootSignature");
    ThrowIfFailed(m_device->CreateRootSignature(0,
                                                 rsBlob->GetBufferPointer(),
                                                 rsBlob->GetBufferSize(),
                                                 IID_PPV_ARGS(&m_rootSignature)),
                  "CreateRootSignature");

    D3D12_COMPUTE_PIPELINE_STATE_DESC psd = {};
    psd.pRootSignature = m_rootSignature.Get();
    psd.CS = { g_ComputeShader, sizeof(g_ComputeShader) };
    ThrowIfFailed(m_device->CreateComputePipelineState(&psd, IID_PPV_ARGS(&m_pso)),
                  "CreateComputePipelineState");
}

void D3D12GrazingSpec::CreateSceneResources()
{
    D3D12_RESOURCE_DESC texDesc = {};
    texDesc.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texDesc.Width            = m_width;
    texDesc.Height           = m_height;
    texDesc.DepthOrArraySize = 1;
    texDesc.MipLevels        = 1;
    texDesc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    texDesc.SampleDesc       = { 1, 0 };
    texDesc.Flags            = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

    D3D12_HEAP_PROPERTIES hp = {};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    ThrowIfFailed(m_device->CreateCommittedResource(
        &hp, D3D12_HEAP_FLAG_NONE, &texDesc,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
        nullptr, IID_PPV_ARGS(&m_outputTexture)),
        "CreateOutputTexture");

    D3D12_DESCRIPTOR_HEAP_DESC dhd = {};
    dhd.NumDescriptors = 1;
    dhd.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    dhd.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ThrowIfFailed(m_device->CreateDescriptorHeap(&dhd, IID_PPV_ARGS(&m_descHeap)),
                  "CreateDescriptorHeap");

    D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc = {};
    uavDesc.Format        = DXGI_FORMAT_R8G8B8A8_UNORM;
    uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    m_device->CreateUnorderedAccessView(m_outputTexture.Get(), nullptr, &uavDesc,
                                         m_descHeap->GetCPUDescriptorHandleForHeapStart());

    UINT rowPitch = (m_width * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1)
                    & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    m_readbackRowPitch = rowPitch;

    D3D12_RESOURCE_DESC rbDesc = {};
    rbDesc.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
    rbDesc.Width            = rowPitch * m_height;
    rbDesc.Height           = 1;
    rbDesc.DepthOrArraySize = 1;
    rbDesc.MipLevels        = 1;
    rbDesc.Format           = DXGI_FORMAT_UNKNOWN;
    rbDesc.SampleDesc       = { 1, 0 };
    rbDesc.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    D3D12_HEAP_PROPERTIES rbHp = {};
    rbHp.Type = D3D12_HEAP_TYPE_READBACK;
    ThrowIfFailed(m_device->CreateCommittedResource(
        &rbHp, D3D12_HEAP_FLAG_NONE, &rbDesc,
        D3D12_RESOURCE_STATE_COPY_DEST,
        nullptr, IID_PPV_ARGS(&m_readbackBuffer)),
        "CreateReadbackBuffer");
}

void D3D12GrazingSpec::Dispatch()
{
    struct CbData { UINT width; UINT height; };
    CbData cb { m_width, m_height };

    ThrowIfFailed(m_commandAllocator->Reset(), "CommandAllocator::Reset");
    ThrowIfFailed(m_commandList->Reset(m_commandAllocator.Get(), nullptr),
                  "CommandList::Reset");

    m_commandList->SetComputeRootSignature(m_rootSignature.Get());
    m_commandList->SetPipelineState(m_pso.Get());
    m_commandList->SetDescriptorHeaps(1, m_descHeap.GetAddressOf());
    m_commandList->SetComputeRoot32BitConstants(0, 2, &cb, 0);
    m_commandList->SetComputeRootDescriptorTable(
        1, m_descHeap->GetGPUDescriptorHandleForHeapStart());

    UINT gx = (m_width  + 7) / 8;
    UINT gy = (m_height + 7) / 8;
    m_commandList->Dispatch(gx, gy, 1);

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource   = m_outputTexture.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    barrier.Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_SOURCE;
    barrier.Transition.Subresource = 0;
    m_commandList->ResourceBarrier(1, &barrier);

    D3D12_TEXTURE_COPY_LOCATION srcLoc = {};
    srcLoc.pResource        = m_outputTexture.Get();
    srcLoc.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    srcLoc.SubresourceIndex = 0;

    D3D12_TEXTURE_COPY_LOCATION dstLoc = {};
    dstLoc.pResource                            = m_readbackBuffer.Get();
    dstLoc.Type                                 = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dstLoc.PlacedFootprint.Offset               = 0;
    dstLoc.PlacedFootprint.Footprint.Format     = DXGI_FORMAT_R8G8B8A8_UNORM;
    dstLoc.PlacedFootprint.Footprint.Width      = m_width;
    dstLoc.PlacedFootprint.Footprint.Height     = m_height;
    dstLoc.PlacedFootprint.Footprint.Depth      = 1;
    dstLoc.PlacedFootprint.Footprint.RowPitch   = (UINT)m_readbackRowPitch;

    m_commandList->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);
    ThrowIfFailed(m_commandList->Close(), "Close command list");

    ID3D12CommandList* lists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(1, lists);
}

void D3D12GrazingSpec::SaveOutput()
{
    UINT8* mapped = nullptr;
    D3D12_RANGE readRange = { 0, m_readbackRowPitch * m_height };
    ThrowIfFailed(m_readbackBuffer->Map(0, &readRange,
                                         reinterpret_cast<void**>(&mapped)),
                  "Map readback buffer");

    std::vector<UINT8> pixels(m_width * m_height * 4);
    for (UINT row = 0; row < m_height; ++row)
        memcpy(pixels.data() + row * m_width * 4,
               mapped + row * m_readbackRowPitch,
               m_width * 4);

    D3D12_RANGE writeRange = {};
    m_readbackBuffer->Unmap(0, &writeRange);

    std::string path = WToString(m_outputPath);
    if (!stbi_write_png(path.c_str(), (int)m_width, (int)m_height,
                         4, pixels.data(), (int)(m_width * 4)))
        throw std::runtime_error("stbi_write_png failed: " + path);

    printf("[GrazingSpec] Adapter %d — Saved: %s  (%u x %u)\n",
           m_adapterIndex, path.c_str(), m_width, m_height);
}
