#include "D3D12ToxicShadows.h"

extern "C" int stbi_write_png(const char* filename, int x, int y, int comp, const void* data, int stride_bytes);

#include "CompiledPS.h"
#include "CompiledVS.h"

D3D12ToxicShadows::D3D12ToxicShadows(UINT width, UINT height, int adapterIndex, std::wstring outputPath)
        : D3D12AppBase(width, height, adapterIndex, std::move(outputPath)) {}

void D3D12ToxicShadows::CreatePipelines() {
    D3D12_ROOT_PARAMETER param = {};
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    param.Constants.Num32BitValues = 3;
    param.Constants.ShaderRegister = 0;
    param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rsd = {};
    rsd.NumParameters = 1;
    rsd.pParameters = &param;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> rsBlob, rsErr;
    ThrowIfFailed(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &rsBlob, &rsErr),
            "D3D12SerializeRootSignature");
    ThrowIfFailed(m_device->CreateRootSignature(0, rsBlob->GetBufferPointer(), rsBlob->GetBufferSize(),
                          IID_PPV_ARGS(&m_rootSignature)),
            "CreateRootSignature");

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psd = {};
    psd.pRootSignature = m_rootSignature.Get();
    psd.VS = { g_VertexShader, sizeof(g_VertexShader) };
    psd.PS = { g_PixelShader, sizeof(g_PixelShader) };

    psd.BlendState.AlphaToCoverageEnable = FALSE;
    psd.BlendState.IndependentBlendEnable = FALSE;
    psd.BlendState.RenderTarget[0].BlendEnable = FALSE;
    psd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    psd.SampleMask = UINT_MAX;

    psd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    psd.RasterizerState.DepthClipEnable = TRUE;

    psd.DepthStencilState.DepthEnable = FALSE;
    psd.DepthStencilState.StencilEnable = FALSE;

    psd.InputLayout = { nullptr, 0 };

    psd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psd.NumRenderTargets = 1;
    psd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    psd.SampleDesc = { 1, 0 };

    ThrowIfFailed(m_device->CreateGraphicsPipelineState(&psd, IID_PPV_ARGS(&m_pso)), "CreateGraphicsPipelineState");
}

void D3D12ToxicShadows::CreateSceneResources() {
    D3D12_RESOURCE_DESC rtDesc = {};
    rtDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rtDesc.Width = m_width;
    rtDesc.Height = m_height;
    rtDesc.DepthOrArraySize = 1;
    rtDesc.MipLevels = 1;
    rtDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rtDesc.SampleDesc = { 1, 0 };
    rtDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_CLEAR_VALUE clearVal = {};
    clearVal.Format = DXGI_FORMAT_R8G8B8A8_UNORM;

    D3D12_HEAP_PROPERTIES hp = {};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    ThrowIfFailed(m_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rtDesc,
                          D3D12_RESOURCE_STATE_RENDER_TARGET, &clearVal, IID_PPV_ARGS(&m_renderTarget)),
            "CreateRenderTarget");

    D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc = {};
    rtvHeapDesc.NumDescriptors = 1;
    rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    ThrowIfFailed(m_device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&m_rtvHeap)), "CreateRTVHeap");

    D3D12_RENDER_TARGET_VIEW_DESC rtvDesc = {};
    rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    m_device->CreateRenderTargetView(m_renderTarget.Get(), &rtvDesc, m_rtvHeap->GetCPUDescriptorHandleForHeapStart());

    UINT rowPitch =
            (m_width * 4u + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
    m_readbackRowPitch = rowPitch;

    D3D12_RESOURCE_DESC rbDesc = {};
    rbDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rbDesc.Width = (UINT64) rowPitch * m_height;
    rbDesc.Height = 1;
    rbDesc.DepthOrArraySize = 1;
    rbDesc.MipLevels = 1;
    rbDesc.Format = DXGI_FORMAT_UNKNOWN;
    rbDesc.SampleDesc = { 1, 0 };
    rbDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    D3D12_HEAP_PROPERTIES rbHp = {};
    rbHp.Type = D3D12_HEAP_TYPE_READBACK;
    ThrowIfFailed(m_device->CreateCommittedResource(&rbHp, D3D12_HEAP_FLAG_NONE, &rbDesc,
                          D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_readbackBuffer)),
            "CreateReadbackBuffer");
}

void D3D12ToxicShadows::Dispatch() {
    struct CbData {
        float resX;
        float resY;
        float time;
    };
    CbData cb = { static_cast<float>(m_width), static_cast<float>(m_height), 0.0f };

    ThrowIfFailed(m_commandAllocator->Reset(), "CommandAllocator::Reset");
    ThrowIfFailed(m_commandList->Reset(m_commandAllocator.Get(), nullptr), "CommandList::Reset");

    m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());
    m_commandList->SetPipelineState(m_pso.Get());
    m_commandList->SetGraphicsRoot32BitConstants(0, 3, &cb, 0);

    D3D12_VIEWPORT vp = { 0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, 1.0f };
    D3D12_RECT scissor = { 0, 0, static_cast<LONG>(m_width), static_cast<LONG>(m_height) };
    m_commandList->RSSetViewports(1, &vp);
    m_commandList->RSSetScissorRects(1, &scissor);

    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    m_commandList->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);

    m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_commandList->DrawInstanced(3, 1, 0, 0);

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = m_renderTarget.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    barrier.Transition.Subresource = 0;
    m_commandList->ResourceBarrier(1, &barrier);

    D3D12_TEXTURE_COPY_LOCATION srcLoc = {};
    srcLoc.pResource = m_renderTarget.Get();
    srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    srcLoc.SubresourceIndex = 0;

    D3D12_TEXTURE_COPY_LOCATION dstLoc = {};
    dstLoc.pResource = m_readbackBuffer.Get();
    dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dstLoc.PlacedFootprint.Offset = 0;
    dstLoc.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    dstLoc.PlacedFootprint.Footprint.Width = m_width;
    dstLoc.PlacedFootprint.Footprint.Height = m_height;
    dstLoc.PlacedFootprint.Footprint.Depth = 1;
    dstLoc.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(m_readbackRowPitch);

    m_commandList->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);
    ThrowIfFailed(m_commandList->Close(), "Close command list");

    ID3D12CommandList* lists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(1, lists);
}

void D3D12ToxicShadows::SaveOutput() {
    UINT8* mapped = nullptr;
    D3D12_RANGE readRange = { 0, m_readbackRowPitch * m_height };
    ThrowIfFailed(m_readbackBuffer->Map(0, &readRange, reinterpret_cast<void**>(&mapped)), "Map readback buffer");

    std::vector<UINT8> pixels(static_cast<size_t>(m_width) * m_height * 4);
    for (UINT row = 0; row < m_height; ++row)
        memcpy(pixels.data() + row * m_width * 4, mapped + row * m_readbackRowPitch, static_cast<size_t>(m_width) * 4);

    D3D12_RANGE writeRange = {};
    m_readbackBuffer->Unmap(0, &writeRange);

    std::string path = WToString(m_outputPath);
    if (!stbi_write_png(path.c_str(), static_cast<int>(m_width), static_cast<int>(m_height), 4, pixels.data(),
                static_cast<int>(m_width * 4)))
        throw std::runtime_error("stbi_write_png failed: " + path);

    printf("[ToxicShadows] Adapter %d - Saved: %s  (%u x %u)\n", m_adapterIndex, path.c_str(), m_width, m_height);
}
