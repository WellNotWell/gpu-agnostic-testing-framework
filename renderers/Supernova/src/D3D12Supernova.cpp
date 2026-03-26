#include "D3D12Supernova.h"
#include "tinyexr.h"

// Compute shader: Supernova scene (HDR Clipping Exploit, cs_5_0).
// No tone-mapping, no gamma, no saturate() — raw HDR float output.
#include "CompiledShader.h"

// ---------------------------------------------------------------------------
//  D3D12Supernova
// ---------------------------------------------------------------------------

D3D12Supernova::D3D12Supernova(UINT width, UINT height,
                                int adapterIndex,
                                std::wstring outputPath)
    : D3D12AppBase(width, height, adapterIndex, std::move(outputPath))
{}

void D3D12Supernova::CreatePipelines()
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

void D3D12Supernova::CreateSceneResources()
{
    // R32G32B32A32_FLOAT: 16 bytes/pixel, values unbounded
    D3D12_RESOURCE_DESC texDesc = {};
    texDesc.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texDesc.Width            = m_width;
    texDesc.Height           = m_height;
    texDesc.DepthOrArraySize = 1;
    texDesc.MipLevels        = 1;
    texDesc.Format           = DXGI_FORMAT_R32G32B32A32_FLOAT;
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
    uavDesc.Format        = DXGI_FORMAT_R32G32B32A32_FLOAT;
    uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    m_device->CreateUnorderedAccessView(m_outputTexture.Get(), nullptr, &uavDesc,
                                         m_descHeap->GetCPUDescriptorHandleForHeapStart());

    // 16 bytes/pixel (4ch x float32), align to D3D12 row pitch
    UINT rowPitch = (m_width * 16u + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u)
                    & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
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

void D3D12Supernova::Dispatch()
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
    dstLoc.PlacedFootprint.Footprint.Format     = DXGI_FORMAT_R32G32B32A32_FLOAT;
    dstLoc.PlacedFootprint.Footprint.Width      = m_width;
    dstLoc.PlacedFootprint.Footprint.Height     = m_height;
    dstLoc.PlacedFootprint.Footprint.Depth      = 1;
    dstLoc.PlacedFootprint.Footprint.RowPitch   = (UINT)m_readbackRowPitch;

    m_commandList->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);
    ThrowIfFailed(m_commandList->Close(), "Close command list");

    ID3D12CommandList* lists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(1, lists);
}

void D3D12Supernova::SaveOutput()
{
    UINT8* mapped = nullptr;
    D3D12_RANGE readRange = { 0, m_readbackRowPitch * m_height };
    ThrowIfFailed(m_readbackBuffer->Map(0, &readRange,
                                         reinterpret_cast<void**>(&mapped)),
                  "Map readback buffer");

    // copy rows accounting for pitch padding
    std::vector<float> rgba(static_cast<size_t>(m_width) * m_height * 4);
    for (UINT row = 0; row < m_height; ++row)
        memcpy(rgba.data() + row * m_width * 4,
               mapped + row * m_readbackRowPitch,
               static_cast<size_t>(m_width) * 4 * sizeof(float));

    D3D12_RANGE writeRange = {};
    m_readbackBuffer->Unmap(0, &writeRange);

    const size_t nPix = static_cast<size_t>(m_width) * m_height;

    // deinterleave RGBA → separate R/G/B planes
    std::vector<float> chanR(nPix), chanG(nPix), chanB(nPix);
    for (size_t i = 0; i < nPix; ++i)
    {
        chanR[i] = rgba[i * 4 + 0];
        chanG[i] = rgba[i * 4 + 1];
        chanB[i] = rgba[i * 4 + 2];
    }

    // EXR channels in alphabetical order: B, G, R
    float* imagePtrs[3] = { chanB.data(), chanG.data(), chanR.data() };

    EXRImage exrImg;
    InitEXRImage(&exrImg);
    exrImg.num_channels = 3;
    exrImg.images       = reinterpret_cast<unsigned char**>(imagePtrs);
    exrImg.width        = (int)m_width;
    exrImg.height       = (int)m_height;

    EXRHeader exrHeader;
    InitEXRHeader(&exrHeader);
    exrHeader.num_channels = 3;
    exrHeader.channels = static_cast<EXRChannelInfo*>(
        malloc(sizeof(EXRChannelInfo) * 3));
    exrHeader.pixel_types = static_cast<int*>(malloc(sizeof(int) * 3));
    exrHeader.requested_pixel_types = static_cast<int*>(malloc(sizeof(int) * 3));

    const char* names[3] = { "B", "G", "R" };
    for (int c = 0; c < 3; ++c)
    {
        memset(exrHeader.channels[c].name, 0, 256);
        strncpy(exrHeader.channels[c].name, names[c], 255);
        exrHeader.pixel_types[c]           = TINYEXR_PIXELTYPE_FLOAT;
        exrHeader.requested_pixel_types[c] = TINYEXR_PIXELTYPE_FLOAT;
    }

    std::string path = WToString(m_outputPath);
    const char* exrErr = nullptr;
    int ret = SaveEXRImageToFile(&exrImg, &exrHeader, path.c_str(), &exrErr);

    free(exrHeader.channels);
    free(exrHeader.pixel_types);
    free(exrHeader.requested_pixel_types);

    if (ret != TINYEXR_SUCCESS)
    {
        std::string msg = "SaveEXRImageToFile failed: " + path;
        if (exrErr) { msg += " ("; msg += exrErr; msg += ")"; }
        throw std::runtime_error(msg);
    }

    printf("[Supernova] Adapter %d — Saved: %s  (%u x %u)\n",
           m_adapterIndex, path.c_str(), m_width, m_height);
}
