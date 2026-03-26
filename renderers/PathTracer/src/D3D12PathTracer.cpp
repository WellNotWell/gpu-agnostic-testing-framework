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
static const char* kPathTracerHLSL = R"HLSL(

// ── Scene constants ─────────────────────────────────────────────────────────
cbuffer SceneParams : register(b0)
{
    uint gWidth;
    uint gHeight;
};

RWTexture2D<float4> gOutput : register(u0);

static const float PI = 3.14159265f;
static const int   SPP         = 8;
static const int   MAX_BOUNCES = 2;

// ── Hash / noise ─────────────────────────────────────────────────────────────
// sin() precision differs between Intel Gen12 and NVIDIA Ampere (±1-2 ULP).
// With SPP*bounces calls per pixel the divergence accumulates measurably.
float hash21(float2 p)
{
    p = frac(p * float2(443.8975f, 397.2973f));
    p += dot(p.xy, p.yx + float2(19.19f, 31.31f));
    return frac(p.x * p.y);
}

float2 hash22(float2 p)
{
    return float2(
        hash21(p),
        hash21(p + float2(1.7f, 0.31f))
    );
}

// ── Cosine-weighted hemisphere sampling ──────────────────────────────────────
// Uses sin/cos of phi → vendor-specific FP output → different ray directions.
float3 cosineSample(float2 xi, float3 N)
{
    float phi      = 2.0f * PI * xi.x;
    float cosT     = sqrt(max(1.0f - xi.y, 0.0f));
    float sinT     = sqrt(max(xi.y, 0.0f));

    float3 T, B;
    if (abs(N.x) > 0.9f)
        T = normalize(cross(N, float3(0, 1, 0)));
    else
        T = normalize(cross(N, float3(1, 0, 0)));
    B = cross(N, T);

    return sinT * cos(phi) * T + sinT * sin(phi) * B + cosT * N;
}

// ── Hit record ───────────────────────────────────────────────────────────────
struct HitInfo
{
    float  t;
    float3 normal;
    float3 albedo;
    float3 emission;
    float  metallic;
    float  roughness;
};

// ── Sphere intersection helper ───────────────────────────────────────────────
// sqrt(discriminant) — near-zero discriminant handled differently per vendor.
bool intersectSphere(float3 ro, float3 rd,
                     float3 center, float radius,
                     out float tHit)
{
    float3 oc = ro - center;
    float  b  = dot(oc, rd);
    float  c  = dot(oc, oc) - radius * radius;
    float  d  = b * b - c;
    tHit = 1e9f;
    if (d < 0.0f) return false;
    float t = -b - sqrt(d);
    if (t < 0.001f) { t = -b + sqrt(d); }
    if (t < 0.001f) return false;
    tHit = t;
    return true;
}

// ── Scene geometry ───────────────────────────────────────────────────────────
bool intersectScene(float3 ro, float3 rd, out HitInfo hit)
{
    hit.t         = 1e9f;
    hit.normal    = float3(0, 1, 0);
    hit.albedo    = float3(0, 0, 0);
    hit.emission  = float3(0, 0, 0);
    hit.metallic  = 0.0f;
    hit.roughness = 1.0f;
    bool anyHit   = false;

    // ── Plane helper (inline) ──
    // Floor  y = -1
    {
        float t = (-1.0f - ro.y) / rd.y;
        if (t > 0.001f && t < hit.t) {
            hit.t    = t;
            float3 p = ro + t * rd;
            int cx = (int)floor(p.x * 2.0f) & 1;
            int cz = (int)floor(p.z * 2.0f) & 1;
            hit.normal   = float3(0, 1, 0);
            hit.albedo   = ((cx ^ cz) != 0) ? float3(0.85f, 0.85f, 0.85f)
                                             : float3(0.15f, 0.15f, 0.15f);
            hit.emission = 0.0f;
            hit.metallic = 0.0f; hit.roughness = 0.95f;
            anyHit = true;
        }
    }
    // Ceiling  y = 1
    {
        float t = (1.0f - ro.y) / rd.y;
        if (t > 0.001f && t < hit.t) {
            hit.t = t; hit.normal = float3(0, -1, 0);
            hit.albedo = float3(0.78f, 0.78f, 0.78f); hit.emission = 0.0f;
            hit.metallic = 0.0f; hit.roughness = 1.0f; anyHit = true;
        }
    }
    // Back wall  z = -1.5
    {
        float t = (-1.5f - ro.z) / rd.z;
        if (t > 0.001f && t < hit.t) {
            hit.t = t; hit.normal = float3(0, 0, 1);
            hit.albedo = float3(0.72f, 0.72f, 0.72f); hit.emission = 0.0f;
            hit.metallic = 0.0f; hit.roughness = 1.0f; anyHit = true;
        }
    }
    // Left wall  x = -1  (red)
    {
        float t = (-1.0f - ro.x) / rd.x;
        if (t > 0.001f && t < hit.t) {
            hit.t = t; hit.normal = float3(1, 0, 0);
            hit.albedo = float3(0.75f, 0.12f, 0.12f); hit.emission = 0.0f;
            hit.metallic = 0.0f; hit.roughness = 1.0f; anyHit = true;
        }
    }
    // Right wall  x = 1  (green)
    {
        float t = (1.0f - ro.x) / rd.x;
        if (t > 0.001f && t < hit.t) {
            hit.t = t; hit.normal = float3(-1, 0, 0);
            hit.albedo = float3(0.12f, 0.70f, 0.12f); hit.emission = 0.0f;
            hit.metallic = 0.0f; hit.roughness = 1.0f; anyHit = true;
        }
    }

    // Area-light sphere on ceiling
    {
        float tHit;
        if (intersectSphere(ro, rd, float3(0.0f, 0.80f, -0.55f), 0.18f, tHit) && tHit < hit.t) {
            hit.t = tHit;
            hit.normal   = normalize(ro + tHit * rd - float3(0.0f, 0.80f, -0.55f));
            hit.albedo   = float3(1, 1, 1);
            hit.emission = float3(13.0f, 12.0f, 10.5f);
            hit.metallic = 0.0f; hit.roughness = 1.0f; anyHit = true;
        }
    }

    // ── Gold metallic sphere (complex GGX specular — extra FP divergence) ──
    {
        float tHit;
        if (intersectSphere(ro, rd, float3(-0.38f, -0.60f, -0.72f), 0.38f, tHit) && tHit < hit.t) {
            hit.t        = tHit;
            hit.normal   = normalize(ro + tHit * rd - float3(-0.38f, -0.60f, -0.72f));
            hit.albedo   = float3(1.00f, 0.76f, 0.33f);   // gold
            hit.emission = 0.0f;
            hit.metallic  = 1.0f;
            hit.roughness = 0.08f;      // near-mirror: high specular gradient → more FP noise
            anyHit = true;
        }
    }

    // ── Blue diffuse sphere ──────────────────────────────────────────────────
    {
        float tHit;
        if (intersectSphere(ro, rd, float3(0.38f, -0.65f, -0.95f), 0.33f, tHit) && tHit < hit.t) {
            hit.t        = tHit;
            hit.normal   = normalize(ro + tHit * rd - float3(0.38f, -0.65f, -0.95f));
            hit.albedo   = float3(0.20f, 0.42f, 0.90f);
            hit.emission = 0.0f;
            hit.metallic  = 0.0f;
            hit.roughness = 1.0f;
            anyHit = true;
        }
    }

    return anyHit;
}

// ── Cook-Torrance GGX BRDF ───────────────────────────────────────────────────
// pow() and multiple divisions compound FP differences.
float3 evalBRDF(float3 N, float3 V, float3 L,
                float3 albedo, float metallic, float roughness)
{
    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);
    float3 H  = normalize(V + L);

    float NdotV = max(dot(N, V), 1e-4f);
    float NdotL = max(dot(N, L), 1e-4f);
    float NdotH = max(dot(N, H), 0.0f);
    float VdotH = max(dot(V, H), 0.0f);

    // GGX distribution — NdotH^2 with vendor-specific pow curve
    float a   = roughness * roughness;
    float a2  = a * a;
    float den = (NdotH * NdotH * (a2 - 1.0f) + 1.0f);
    float D   = a2 / (PI * den * den + 1e-7f);

    // Schlick Fresnel — pow(x,5) precision differs per vendor
    float3 F = F0 + (1.0f - F0) * pow(max(1.0f - VdotH, 0.0f), 5.0f);

    // Smith geometry
    float k  = (roughness + 1.0f) * (roughness + 1.0f) / 8.0f;
    float gV = NdotV / (NdotV * (1.0f - k) + k);
    float gL = NdotL / (NdotL * (1.0f - k) + k);
    float G  = gV * gL;

    float3 spec = (D * F * G) / (4.0f * NdotV * NdotL + 1e-7f);
    float3 kD   = (1.0f - F) * (1.0f - metallic);

    return (kD * albedo / PI + spec) * NdotL;
}

// ── Main compute shader ──────────────────────────────────────────────────────
[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gWidth || id.y >= gHeight) return;

    float aspect = (float)gWidth / (float)gHeight;
    float3 camPos = float3(0.0f, 0.0f, 1.35f);
    float  fov    = 0.55f;

    float3 color = float3(0, 0, 0);

    [loop]
    for (int s = 0; s < SPP; s++)
    {
        // Seed uses pixel + sample — passes through sin() in hash21 → vendor FP
        float2 seed = float2(
            (float)id.x * 0.00713f + (float)s * 0.37291f + 3.14159f,
            (float)id.y * 0.00517f + (float)s * 0.19873f + 2.71828f
        );

        // Anti-aliased pixel direction
        float2 jitter = hash22(seed) - 0.5f;
        float2 uv = float2(
            (id.x + jitter.x) / (float)gWidth  * 2.0f - 1.0f,
            1.0f - (id.y + jitter.y) / (float)gHeight * 2.0f
        );
        uv.x *= aspect;

        float3 rayDir = normalize(float3(uv * fov, -1.0f));
        float3 rayOri = camPos;

        float3 throughput   = float3(1, 1, 1);
        float3 sampleColor  = float3(0, 0, 0);

        [loop]
        for (int bounce = 0; bounce < MAX_BOUNCES; bounce++)
        {
            HitInfo hit;
            if (!intersectScene(rayOri, rayDir, hit))
            {
                // Sky gradient
                float sky = 0.5f * (rayDir.y + 1.0f);
                sampleColor += throughput * lerp(
                    float3(1.0f, 1.0f, 1.0f),
                    float3(0.5f, 0.70f, 1.0f), sky) * 0.25f;
                break;
            }

            sampleColor += throughput * hit.emission;
            if (any(hit.emission > 0.0f)) break;

            // New seed for this bounce (involves hit.t — a vendor-specific float)
            float2 bseed = float2(
                seed.x + bounce * 0.317f + hit.t * 0.00137f,
                seed.y + bounce * 0.519f + hit.t * 0.00179f
            );
            float2 xi = hash22(bseed);

            float3 N = hit.normal;
            float3 V = -rayDir;
            float3 newDir;

            if (hit.metallic > 0.5f)
            {
                // GGX importance-sampled reflected direction
                float3 reflected = reflect(rayDir, N);
                float3 offset    = cosineSample(xi, N) * hit.roughness;
                newDir = normalize(reflected + offset);
                if (dot(newDir, N) < 0.0f) newDir = reflected;
                throughput *= evalBRDF(N, V, newDir, hit.albedo, hit.metallic, hit.roughness) * PI;
            }
            else
            {
                // Cosine-weighted diffuse
                newDir     = cosineSample(xi, N);
                throughput *= hit.albedo;
            }

            rayOri = rayOri + hit.t * rayDir + N * 0.0015f;
            rayDir = newDir;
        }

        color += sampleColor;
    }

    color /= (float)SPP;

    // Reinhard tone-map then gamma — pow(x, 1/2.2) differs ±1 ULP per vendor
    color  = color / (color + 1.0f);
    color  = pow(max(color, 0.0f), 1.0f / 2.2f);

    gOutput[id.xy] = float4(saturate(color), 1.0f);
}

)HLSL";

// ---------------------------------------------------------------------------
// D3D12PathTracer implementation
// ---------------------------------------------------------------------------

D3D12PathTracer::D3D12PathTracer(UINT width, UINT height,
                                 int adapterIndex, std::wstring outputPath)
    : m_width(width), m_height(height)
    , m_adapterIndex(adapterIndex)
    , m_outputPath(std::move(outputPath))
{}

// ---------------------------------------------------------------------------
void D3D12PathTracer::Run()
{
    CreateDevice();
    CreateComputePipeline();
    CreateResources();
    Dispatch();
    WaitForGPU();
    SavePNG();
}

// ---------------------------------------------------------------------------
void D3D12PathTracer::CreateDevice()
{
    ComPtr<IDXGIFactory4> factory;
    ThrowIfFailed(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");

    ComPtr<IDXGIAdapter1> selected;
    {
        ComPtr<IDXGIAdapter1> adapter;
        int gpuIdx = 0;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
        {
            DXGI_ADAPTER_DESC1 desc;
            adapter->GetDesc1(&desc);
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
            if (gpuIdx == m_adapterIndex)
            {
                selected = adapter;
                wprintf(L"[PathTracer] GPU %d selected: %s  (VRAM: %zu MB)\n",
                    gpuIdx, desc.Description,
                    desc.DedicatedVideoMemory / (1024 * 1024));
            }
            ++gpuIdx;
        }
        if (!selected)
            throw std::runtime_error(
                "Adapter index out of range. Run with --list-adapters.");
    }

    ThrowIfFailed(
        D3D12CreateDevice(selected.Get(), D3D_FEATURE_LEVEL_11_0,
                          IID_PPV_ARGS(&m_device)),
        "D3D12CreateDevice");

    D3D12_COMMAND_QUEUE_DESC qd = {};
    ThrowIfFailed(
        m_device->CreateCommandQueue(&qd, IID_PPV_ARGS(&m_commandQueue)),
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

    ThrowIfFailed(
        m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)),
        "CreateFence");
    m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (!m_fenceEvent) throw std::runtime_error("CreateEvent failed");
}

// ---------------------------------------------------------------------------
void D3D12PathTracer::CreateComputePipeline()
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

    // ── Compile HLSL compute shader at runtime ──
    ComPtr<ID3DBlob> shaderBlob, errBlob;
    HRESULT hr = D3DCompile(
        kPathTracerHLSL, strlen(kPathTracerHLSL),
        "PathTracer.hlsl", nullptr, nullptr,
        "CSMain", "cs_5_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
        &shaderBlob, &errBlob);
    if (FAILED(hr))
    {
        std::string err = errBlob ? (const char*)errBlob->GetBufferPointer() : "unknown";
        throw std::runtime_error("HLSL compile error: " + err);
    }

    D3D12_COMPUTE_PIPELINE_STATE_DESC psoDesc = {};
    psoDesc.pRootSignature = m_rootSignature.Get();
    psoDesc.CS             = { shaderBlob->GetBufferPointer(), shaderBlob->GetBufferSize() };
    ThrowIfFailed(
        m_device->CreateComputePipelineState(&psoDesc, IID_PPV_ARGS(&m_pso)),
        "CreateComputePipelineState");
}

// ---------------------------------------------------------------------------
void D3D12PathTracer::CreateResources()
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
void D3D12PathTracer::WaitForGPU()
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

// ---------------------------------------------------------------------------
void D3D12PathTracer::SavePNG()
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

    std::string path = WToUtf8(m_outputPath);
    if (!stbi_write_png(path.c_str(), (int)W, (int)H, 4,
                        pixels.data(), (int)(W * 4)))
        throw std::runtime_error("stbi_write_png failed: " + path);

    wprintf(L"[PathTracer] Saved: %s  (%u x %u)\n",
            m_outputPath.c_str(), W, H);
}

// ---------------------------------------------------------------------------
std::string D3D12PathTracer::WToUtf8(const std::wstring& w)
{
    if (w.empty()) return {};
    int sz = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(sz - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), sz, nullptr, nullptr);
    return s;
}
