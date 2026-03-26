#include "D3D12Supernova.h"
#include "tinyexr.h"

// Compute shader: Supernova scene (HDR Clipping Exploit, cs_5_0).
// No tone-mapping, no gamma, no saturate() — raw HDR float output.
static const char* kSupernovaHLSL = R"HLSL(

cbuffer SceneParams : register(b0)
{
    uint gWidth;
    uint gHeight;
};

RWTexture2D<float4> gOutput : register(u0);

static const float PI = 3.14159265358979f;

// camera
static const float3 kCamPos    = float3(0.0f,  1.5f, -6.0f);
static const float3 kCamTarget = float3(0.0f,  0.3f,  4.0f);
static const float  kFovY      = 0.40f;   // ≈ 23° полуугол

// point lights
struct PLight { float3 pos; float3 col; float invR2; };
static const PLight kLights[4] = {
    // pos                             colour                        1/r²
    { float3(-2.5f, 3.0f,  0.0f), float3(4.0f, 3.5f, 2.5f), 0.25f },
    { float3( 2.5f, 3.0f,  1.5f), float3(2.5f, 3.5f, 5.0f), 0.25f },
    { float3( 0.0f, 4.0f,  4.0f), float3(5.0f, 2.0f, 2.0f), 0.20f },
    { float3( 0.0f, 5.0f, -2.0f), float3(4.0f, 4.0f, 4.5f), 0.30f },
};

// hit record (emissive non-zero only for floor)
struct Hit
{
    float  t;
    float3 pos;
    float3 N;
    float3 albedo;
    float  roughness;
    float  metallic;
    float3 emissive;   // raw HDR emission, float3(0,0,0) = не эмиттер
};

bool HitSphere(float3 ro, float3 rd, float3 cen, float r, out float tHit)
{
    float3 oc   = ro - cen;
    float  b    = dot(oc, rd);
    float  c    = dot(oc, oc) - r * r;
    float  disc = b * b - c;
    tHit = 1e30f;
    if (disc < 0.0f) return false;
    float sq = sqrt(disc);
    float t  = -b - sq;
    if (t < 0.001f) t = -b + sq;
    if (t < 0.001f) return false;
    tHit = t;
    return true;
}

bool HitPlane(float3 ro, float3 rd, float yVal, out float tHit)
{
    tHit = 1e30f;
    if (abs(rd.y) < 1e-7f) return false;
    float t = (yVal - ro.y) / rd.y;
    if (t < 0.001f) return false;
    tHit = t;
    return true;
}

bool Intersect(float3 ro, float3 rd, out Hit hit)
{
    hit.t         = 1e30f;
    hit.pos       = float3(0, 0, 0);
    hit.N         = float3(0, 1, 0);
    hit.albedo    = float3(0, 0, 0);
    hit.roughness = 0.5f;
    hit.metallic  = 0.0f;
    hit.emissive  = float3(0, 0, 0);
    bool any = false;
    float tHit;

    // floor y=0: emissive, vendor FP divergence via sin(large x) range-reduction
    if (HitPlane(ro, rd, 0.0f, tHit) && tHit < hit.t)
    {
        hit.t   = tHit;
        hit.pos = ro + tHit * rd;
        hit.N   = float3(0, 1, 0);

        // sin(x * 1e5): Intel and NVIDIA use different range-reduction → divergent noise
        float noise = frac(sin(dot(rd, float3(12.9898f, 78.233f, 45.164f))
                           * 100000.0f) * 43758.5453f);

        // [200, 10000] nits: both clip to white on SDR, FLIP HDR sees 50x difference
        float extremeIntensity = lerp(200.0f, 10000.0f, noise);
        hit.emissive  = float3(1.0f, 1.0f, 1.0f) * extremeIntensity;
        hit.albedo    = float3(1.0f, 1.0f, 1.0f);
        hit.roughness = 1.0f;
        hit.metallic  = 0.0f;
        any = true;
    }

    // chrome sphere
    if (HitSphere(ro, rd, float3(0.0f, 0.7f, 1.0f), 0.7f, tHit) && tHit < hit.t)
    {
        hit.t         = tHit;
        hit.pos       = ro + tHit * rd;
        hit.N         = normalize(hit.pos - float3(0.0f, 0.7f, 1.0f));
        hit.albedo    = float3(0.95f, 0.95f, 0.97f);
        hit.roughness = 0.005f;
        hit.metallic  = 1.0f;
        hit.emissive  = float3(0, 0, 0);
        any = true;
    }

    // gold sphere
    if (HitSphere(ro, rd, float3(-2.2f, 0.5f, 2.5f), 0.5f, tHit) && tHit < hit.t)
    {
        hit.t         = tHit;
        hit.pos       = ro + tHit * rd;
        hit.N         = normalize(hit.pos - float3(-2.2f, 0.5f, 2.5f));
        hit.albedo    = float3(1.00f, 0.78f, 0.34f);
        hit.roughness = 0.012f;
        hit.metallic  = 1.0f;
        hit.emissive  = float3(0, 0, 0);
        any = true;
    }

    // copper sphere
    if (HitSphere(ro, rd, float3(2.2f, 0.5f, 2.5f), 0.5f, tHit) && tHit < hit.t)
    {
        hit.t         = tHit;
        hit.pos       = ro + tHit * rd;
        hit.N         = normalize(hit.pos - float3(2.2f, 0.5f, 2.5f));
        hit.albedo    = float3(0.95f, 0.54f, 0.29f);
        hit.roughness = 0.018f;
        hit.metallic  = 1.0f;
        hit.emissive  = float3(0, 0, 0);
        any = true;
    }

    return any;
}

// Cook-Torrance BRDF (GGX NDF · Smith G · Schlick F)
float3 CookTorranceBRDF(float3 N, float3 V, float3 L,
                        float3 albedo, float roughness, float metallic)
{
    float3 H     = normalize(L + V);
    float NdotL  = saturate(dot(N, L));
    float NdotV  = saturate(dot(N, V));
    float NdotH  = saturate(dot(N, H));
    float VdotH  = saturate(dot(V, H));

    if (NdotL < 1e-5f || NdotV < 1e-5f) return float3(0, 0, 0);

    float a   = roughness * roughness;
    float a2  = a * a;
    float den = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    float D   = a2 / max(PI * den * den, 1e-7f);

    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);
    float3 F  = F0 + (1.0f - F0) * pow(max(1.0f - VdotH, 0.0f), 5.0f);

    float k  = (roughness + 1.0f) * (roughness + 1.0f) / 8.0f;
    float gV = NdotV / max(NdotV * (1.0f - k) + k, 1e-7f);
    float gL = NdotL / max(NdotL * (1.0f - k) + k, 1e-7f);

    float3 spec = D * F * (gV * gL) / max(4.0f * NdotV * NdotL, 1e-7f);
    float3 kd   = (1.0f - F) * (1.0f - metallic);
    float3 diff = kd * albedo / PI;
    return (diff + spec) * NdotL;
}

// direct lighting
float3 DirectLighting(Hit hit, float3 V)
{
    float3 col = float3(0, 0, 0);
    [loop]
    for (int i = 0; i < 4; ++i)
    {
        float3 toL  = kLights[i].pos - hit.pos;
        float  dist = length(toL);
        float3 L    = toL / dist;

        Hit sh;
        if (Intersect(hit.pos + L * 0.003f, L, sh) && sh.t < dist - 0.003f)
            continue;

        float  atten = kLights[i].invR2 / (dist * dist + 1e-3f);
        float3 brdf  = CookTorranceBRDF(hit.N, V, L,
                                         hit.albedo, hit.roughness, hit.metallic);
        col += brdf * kLights[i].col * atten;
    }
    return col;
}

// dark sky so floor dominates
float3 SkyColor(float3 rd)
{
    float h = saturate(rd.y * 3.0f);
    return lerp(float3(0.04f, 0.06f, 0.10f), float3(0.004f, 0.005f, 0.015f), h);
}

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gWidth || id.y >= gHeight) return;

    float aspect = float(gWidth) / float(gHeight);
    float2 uv    = (float2(id.xy) + 0.5f) / float2(gWidth, gHeight) * 2.0f - 1.0f;
    uv.y = -uv.y;

    float3 fwd   = normalize(kCamTarget - kCamPos);
    float3 right = normalize(cross(fwd, float3(0, 1, 0)));
    float3 up    = cross(right, fwd);
    float3 rd    = normalize(fwd + uv.x * aspect * kFovY * right + uv.y * kFovY * up);

    float3 colour;
    Hit hit0;

    if (Intersect(kCamPos, rd, hit0))
    {
        if (any(hit0.emissive))
        {
            colour = hit0.emissive; // floor: raw HDR emission
        }
        else
        {
            float3 V0 = -rd;
            colour = DirectLighting(hit0, V0);

            // one specular bounce
            if (hit0.metallic > 0.5f)
            {
                float3 R1 = reflect(-V0, hit0.N);
                Hit    hit1;
                if (Intersect(hit0.pos + R1 * 0.003f, R1, hit1))
                {
                    float3 V1     = -R1;
                    float3 refCol = any(hit1.emissive)
                                    ? hit1.emissive
                                    : DirectLighting(hit1, V1);

                    float3 F0r = lerp(float3(0.04f, 0.04f, 0.04f),
                                       hit0.albedo, hit0.metallic);
                    float  ndv = saturate(dot(hit0.N, V0));
                    float3 Fr  = F0r + (1.0f - F0r) * pow(max(1.0f - ndv, 0.0f), 5.0f);
                    colour += refCol * Fr;
                }
            }
        }
    }
    else
    {
        colour = SkyColor(rd);
    }

    // no tone-mapping, no gamma — raw HDR values
    gOutput[id.xy] = float4(colour, 1.0f);
}

)HLSL";

// ---------------------------------------------------------------------------
//  D3D12Supernova
// ---------------------------------------------------------------------------

static std::string WStringToUtf8(const std::wstring& w)
{
    if (w.empty()) return {};
    int sz = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(),
                                  nullptr, 0, nullptr, nullptr);
    std::string s(sz, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(),
                         s.data(), sz, nullptr, nullptr);
    return s;
}

D3D12Supernova::D3D12Supernova(UINT width, UINT height,
                                int adapterIndex,
                                std::wstring outputPath)
    : m_width(width), m_height(height),
      m_adapterIndex(adapterIndex),
      m_outputPath(std::move(outputPath))
{}

std::string D3D12Supernova::WToUtf8(const std::wstring& w)
{
    return WStringToUtf8(w);
}

void D3D12Supernova::Run()
{
    CreateDevice();
    CreateComputePipeline();
    CreateResources();
    Dispatch();
    WaitForGPU();
    SaveEXR();
}

void D3D12Supernova::CreateDevice()
{
    ComPtr<IDXGIFactory4> factory;
    ThrowIfFailed(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");

    ComPtr<IDXGIAdapter1> adapter;
    int hwIdx = 0;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
    {
        DXGI_ADAPTER_DESC1 desc;
        adapter->GetDesc1(&desc);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        if (hwIdx == m_adapterIndex)
        {
            wprintf(L"[Supernova] GPU %d selected: %s  (VRAM: %zu MB)\n",
                hwIdx, desc.Description,
                desc.DedicatedVideoMemory / (1024 * 1024));
            break;
        }
        ++hwIdx;
        adapter.Reset();
    }
    if (!adapter) ThrowIfFailed(E_FAIL, "Adapter index out of range");

    ThrowIfFailed(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0,
                                     IID_PPV_ARGS(&m_device)),
                  "D3D12CreateDevice");

    D3D12_COMMAND_QUEUE_DESC qd = {};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ThrowIfFailed(m_device->CreateCommandQueue(&qd, IID_PPV_ARGS(&m_commandQueue)),
                  "CreateCommandQueue");
    ThrowIfFailed(m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                    IID_PPV_ARGS(&m_commandAllocator)),
                  "CreateCommandAllocator");
    ThrowIfFailed(m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                               m_commandAllocator.Get(), nullptr,
                                               IID_PPV_ARGS(&m_commandList)),
                  "CreateCommandList");
    ThrowIfFailed(m_commandList->Close(), "Close command list");

    ThrowIfFailed(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE,
                                         IID_PPV_ARGS(&m_fence)),
                  "CreateFence");
    m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (!m_fenceEvent) ThrowIfFailed(E_FAIL, "CreateEvent failed");
}

void D3D12Supernova::CreateComputePipeline()
{
    ComPtr<ID3DBlob> csBlob, errBlob;
    HRESULT hr = D3DCompile(kSupernovaHLSL, strlen(kSupernovaHLSL),
                             "SupernovaShader", nullptr, nullptr,
                             "CSMain", "cs_5_0",
                             D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                             &csBlob, &errBlob);
    if (FAILED(hr))
    {
        if (errBlob)
            fprintf(stderr, "Shader compile error:\n%s\n",
                    (const char*)errBlob->GetBufferPointer());
        ThrowIfFailed(hr, "D3DCompile failed");
    }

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
    psd.CS = { csBlob->GetBufferPointer(), csBlob->GetBufferSize() };
    ThrowIfFailed(m_device->CreateComputePipelineState(&psd, IID_PPV_ARGS(&m_pso)),
                  "CreateComputePipelineState");
}

void D3D12Supernova::CreateResources()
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

void D3D12Supernova::WaitForGPU()
{
    ++m_fenceValue;
    ThrowIfFailed(m_commandQueue->Signal(m_fence.Get(), m_fenceValue), "Signal");
    if (m_fence->GetCompletedValue() < m_fenceValue)
    {
        ThrowIfFailed(m_fence->SetEventOnCompletion(m_fenceValue, m_fenceEvent),
                      "SetEventOnCompletion");
        WaitForSingleObject(m_fenceEvent, INFINITE);
    }
}

void D3D12Supernova::SaveEXR()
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

    std::string path = WToUtf8(m_outputPath);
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
