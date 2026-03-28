#include "D3D12GrassField.h"
#include "CompiledCS.h"
#include "CompiledPS.h"
#include "CompiledVS.h"

extern "C" int stbi_write_png(const char* filename, int x, int y, int comp, const void* data, int stride_bytes);

D3D12GrassField::D3D12GrassField(UINT width, UINT height, int adapterIndex, std::wstring outputPath)
        : D3D12AppBase(width, height, adapterIndex, std::move(outputPath)) {}

void D3D12GrassField::CreatePipelines() {
    // Root Signature
    D3D12_DESCRIPTOR_RANGE ranges[2] = {};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    ranges[0].NumDescriptors = 1;
    ranges[0].BaseShaderRegister = 0;

    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[1].NumDescriptors = 1;
    ranges[1].BaseShaderRegister = 0;

    D3D12_ROOT_PARAMETER params[3] = {};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.Num32BitValues = 3;
    params[0].Constants.ShaderRegister = 0;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &ranges[0];
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable.NumDescriptorRanges = 1;
    params[2].DescriptorTable.pDescriptorRanges = &ranges[1];
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc = {};
    rootSigDesc.NumParameters = 3;
    rootSigDesc.pParameters = params;
    rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> signature, error;
    ThrowIfFailed(D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error),
            "SerializeRootSig");
    ThrowIfFailed(m_device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
                          IID_PPV_ARGS(&m_rootSignature)),
            "CreateRootSig");

    // Compute PSO
    D3D12_COMPUTE_PIPELINE_STATE_DESC csDesc = {};
    csDesc.pRootSignature = m_rootSignature.Get();
    csDesc.CS = { g_CS, sizeof(g_CS) };
    ThrowIfFailed(m_device->CreateComputePipelineState(&csDesc, IID_PPV_ARGS(&m_computePSO)), "Create CS PSO");

    // Graphics PSO
    D3D12_GRAPHICS_PIPELINE_STATE_DESC psDesc = {};
    psDesc.pRootSignature = m_rootSignature.Get();
    psDesc.VS = { g_VS, sizeof(g_VS) };
    psDesc.PS = { g_PS, sizeof(g_PS) };
    psDesc.RasterizerState = DefaultRasterizerDesc();
    psDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    psDesc.BlendState = DefaultBlendDesc();
    psDesc.DepthStencilState.DepthEnable = TRUE;
    psDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    psDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    psDesc.SampleMask = UINT_MAX;
    psDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psDesc.NumRenderTargets = 1;
    psDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    psDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    psDesc.SampleDesc.Count = 1;
    ThrowIfFailed(m_device->CreateGraphicsPipelineState(&psDesc, IID_PPV_ARGS(&m_graphicsPSO)), "Create Graphics PSO");
}

void D3D12GrassField::CreateSceneResources() {
    // Heaps
    D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
    ThrowIfFailed(m_device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&m_rtvHeap)), "Create RTV Heap");
    m_rtvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc = { D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
    ThrowIfFailed(m_device->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&m_dsvHeap)), "Create DSV Heap");

    D3D12_DESCRIPTOR_HEAP_DESC descHeapDesc = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2,
        D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
    ThrowIfFailed(m_device->CreateDescriptorHeap(&descHeapDesc, IID_PPV_ARGS(&m_descHeap)), "Create SRV/UAV Heap");

    auto heapPropsDefault = HeapProps(D3D12_HEAP_TYPE_DEFAULT);

    // Render Target
    D3D12_RESOURCE_DESC rtDesc = {};
    rtDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rtDesc.Width = m_width;
    rtDesc.Height = m_height;
    rtDesc.DepthOrArraySize = 1;
    rtDesc.MipLevels = 1;
    rtDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rtDesc.SampleDesc = { 1, 0 };
    rtDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    rtDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE rtClear = { DXGI_FORMAT_R8G8B8A8_UNORM, { 0.5f, 0.7f, 1.0f, 1.0f } };
    ThrowIfFailed(m_device->CreateCommittedResource(&heapPropsDefault, D3D12_HEAP_FLAG_NONE, &rtDesc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, &rtClear, IID_PPV_ARGS(&m_renderTarget)));
    m_device->CreateRenderTargetView(m_renderTarget.Get(), nullptr, m_rtvHeap->GetCPUDescriptorHandleForHeapStart());

    // Depth Stencil
    D3D12_RESOURCE_DESC dsDesc = rtDesc;
    dsDesc.Format = DXGI_FORMAT_D32_FLOAT;
    dsDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE dsClear = { DXGI_FORMAT_D32_FLOAT, { 1.0f, 0 } };
    ThrowIfFailed(m_device->CreateCommittedResource(&heapPropsDefault, D3D12_HEAP_FLAG_NONE, &dsDesc,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, &dsClear, IID_PPV_ARGS(&m_depthStencil)));
    m_device->CreateDepthStencilView(m_depthStencil.Get(), nullptr, m_dsvHeap->GetCPUDescriptorHandleForHeapStart());

    UINT grassStride = 32;
    D3D12_RESOURCE_DESC grassDesc = BufferDesc(m_grassCount * grassStride);
    grassDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ThrowIfFailed(m_device->CreateCommittedResource(&heapPropsDefault, D3D12_HEAP_FLAG_NONE, &grassDesc,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&m_grassBuffer)));

    auto handle = m_descHeap->GetCPUDescriptorHandleForHeapStart();
    UINT handleInc = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc = {};
    uavDesc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    uavDesc.Format = DXGI_FORMAT_UNKNOWN;
    uavDesc.Buffer.NumElements = m_grassCount;
    uavDesc.Buffer.StructureByteStride = grassStride;
    m_device->CreateUnorderedAccessView(m_grassBuffer.Get(), nullptr, &uavDesc, handle);

    handle.ptr += handleInc;
    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.Format = DXGI_FORMAT_UNKNOWN;
    srvDesc.Buffer.NumElements = m_grassCount;
    srvDesc.Buffer.StructureByteStride = grassStride;
    m_device->CreateShaderResourceView(m_grassBuffer.Get(), &srvDesc, handle);

    m_readbackRowPitch = (m_width * 4 + 255) & ~255;
    auto rbProps = HeapProps(D3D12_HEAP_TYPE_READBACK);
    auto rbDesc = BufferDesc(m_readbackRowPitch * m_height);
    ThrowIfFailed(m_device->CreateCommittedResource(&rbProps, D3D12_HEAP_FLAG_NONE, &rbDesc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_readbackBuffer)));
}

void D3D12GrassField::Dispatch() {
    ThrowIfFailed(m_commandAllocator->Reset(), "ResetAllocator");
    ThrowIfFailed(m_commandList->Reset(m_commandAllocator.Get(), m_computePSO.Get()), "ResetCommandList");

    ID3D12DescriptorHeap* heaps[] = { m_descHeap.Get() };
    m_commandList->SetDescriptorHeaps(1, heaps);
    m_commandList->SetComputeRootSignature(m_rootSignature.Get());
    m_commandList->SetComputeRoot32BitConstant(0, m_width, 0);
    m_commandList->SetComputeRoot32BitConstant(0, m_height, 1);
    m_commandList->SetComputeRoot32BitConstant(0, m_grassCount, 2);

    auto gpuHandle = m_descHeap->GetGPUDescriptorHandleForHeapStart();
    UINT handleInc = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    m_commandList->SetComputeRootDescriptorTable(1, gpuHandle);
    m_commandList->Dispatch((m_grassCount + 63) / 64, 1, 1);

    auto barrierUAV = TransitionBarrier(m_grassBuffer.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    m_commandList->ResourceBarrier(1, &barrierUAV);

    m_commandList->SetPipelineState(m_graphicsPSO.Get());
    m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());
    m_commandList->SetGraphicsRoot32BitConstant(0, m_width, 0);
    m_commandList->SetGraphicsRoot32BitConstant(0, m_height, 1);

    gpuHandle.ptr += handleInc;
    m_commandList->SetGraphicsRootDescriptorTable(2, gpuHandle);

    D3D12_VIEWPORT vp = { 0.0f, 0.0f, (float) m_width, (float) m_height, 0.0f, 1.0f };
    D3D12_RECT sr = { 0, 0, (LONG) m_width, (LONG) m_height };
    m_commandList->RSSetViewports(1, &vp);
    m_commandList->RSSetScissorRects(1, &sr);

    auto rtvHandle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    auto dsvHandle = m_dsvHeap->GetCPUDescriptorHandleForHeapStart();
    m_commandList->OMSetRenderTargets(1, &rtvHandle, FALSE, &dsvHandle);

    float clearColor[] = { 0.5f, 0.7f, 1.0f, 1.0f };
    m_commandList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
    m_commandList->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

    m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    m_commandList->DrawInstanced(15, m_grassCount, 0, 0);

    auto barrierRT = TransitionBarrier(m_renderTarget.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
    m_commandList->ResourceBarrier(1, &barrierRT);

    D3D12_TEXTURE_COPY_LOCATION dstLoc = {};
    dstLoc.pResource = m_readbackBuffer.Get();
    dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dstLoc.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    dstLoc.PlacedFootprint.Footprint.Width = m_width;
    dstLoc.PlacedFootprint.Footprint.Height = m_height;
    dstLoc.PlacedFootprint.Footprint.Depth = 1;
    dstLoc.PlacedFootprint.Footprint.RowPitch = (UINT) m_readbackRowPitch;

    D3D12_TEXTURE_COPY_LOCATION srcLoc = {};
    srcLoc.pResource = m_renderTarget.Get();
    srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    srcLoc.SubresourceIndex = 0;

    m_commandList->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);
    ThrowIfFailed(m_commandList->Close(), "CloseCommandList");

    ID3D12CommandList* lists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(1, lists);
}

void D3D12GrassField::SaveOutput() {
    if (m_outputPath.empty()) return;
    UINT8* mapped = nullptr;
    D3D12_RANGE readRange = { 0, m_readbackRowPitch * m_height };
    ThrowIfFailed(m_readbackBuffer->Map(0, &readRange, reinterpret_cast<void**>(&mapped)), "Map readback");

    std::vector<UINT8> pixels(m_width * m_height * 4);
    for (UINT row = 0; row < m_height; ++row) {
        memcpy(pixels.data() + row * m_width * 4, mapped + row * m_readbackRowPitch, m_width * 4);
    }
    m_readbackBuffer->Unmap(0, nullptr);

    std::string path = WToString(m_outputPath);
    stbi_write_png(path.c_str(), m_width, m_height, 4, pixels.data(), m_width * 4);
}