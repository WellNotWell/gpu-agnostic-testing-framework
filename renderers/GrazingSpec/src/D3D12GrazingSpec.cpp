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
static const char* kGrazingSpecHLSL = R"HLSL(

cbuffer SceneParams : register(b0)
{
    uint gWidth;
    uint gHeight;
};

RWTexture2D<float4> gOutput : register(u0);

static const float PI = 3.14159265358979f;

// ── Camera: 5 cm above the ground, pointing 0.2° below horizontal ─────────────
// This ensures the ground is always hit at angles < 1° from horizontal, driving
// NdotV toward 0 for every floor pixel and the near-horizontal reflected rays.
static const float3 kCamPos    = float3(0.0f, 0.05f, -5.5f);
static const float3 kCamTarget = float3(0.0f, 0.02f,  2.5f);
static const float  kFovY      = 0.28f;   // ≈ 16° half-angle (tight, long vista)

// ── Point lights: small, very bright, pressed close to the floor ──────────────
// Proximity + low height forces specular half-vectors H to be nearly parallel
// to the floor, keeping NdotH near 1 and VdotH near 0 simultaneously.
// Being "small" (tight attenuation) creates narrow highlight peaks that are
// extremely sensitive to any perturbation in the half-vector direction.
struct PLight { float3 pos; float3 col; float invR2; };

static const PLight kLights[6] = {
    // pos                             colour                        invR² = 1/r²
    { float3(-2.1f, 0.12f,  0.6f), float3(160.0f, 130.0f,  90.0f), 1.0f },
    { float3( 2.1f, 0.10f, -0.3f), float3( 90.0f, 140.0f, 190.0f), 1.0f },
    { float3( 0.0f, 0.08f,  2.2f), float3(180.0f,  65.0f,  80.0f), 1.0f },
    { float3(-1.1f, 0.18f,  3.8f), float3( 75.0f, 180.0f,  75.0f), 0.8f },
    { float3( 1.4f, 0.14f,  3.2f), float3(130.0f,  85.0f, 160.0f), 0.8f },
    { float3( 0.0f, 0.30f, -1.8f), float3(200.0f, 200.0f, 200.0f), 1.2f },
};

// ── Hit record ────────────────────────────────────────────────────────────────
struct Hit
{
    float  t;
    float3 pos;
    float3 N;
    float3 albedo;
    float  roughness;
    float  metallic;
};

// ── Ray-sphere ────────────────────────────────────────────────────────────────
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

// ── Ray-plane (y = yVal) ──────────────────────────────────────────────────────
bool HitPlane(float3 ro, float3 rd, float yVal, out float tHit)
{
    tHit = 1e30f;
    if (abs(rd.y) < 1e-7f) return false;
    float t = (yVal - ro.y) / rd.y;
    if (t < 0.001f) return false;
    tHit = t;
    return true;
}

// ── Scene ─────────────────────────────────────────────────────────────────────
bool Intersect(float3 ro, float3 rd, out Hit hit)
{
    hit.t         = 1e30f;
    hit.pos       = float3(0, 0, 0);
    hit.N         = float3(0, 1, 0);
    hit.albedo    = float3(0, 0, 0);
    hit.roughness = 0.5f;
    hit.metallic  = 0.0f;
    bool any = false;
    float tHit;

    // ── Mirror-steel floor  y = 0 ────────────────────────────────────────────
    if (HitPlane(ro, rd, 0.0f, tHit) && tHit < hit.t)
    {
        hit.t   = tHit;
        hit.pos = ro + tHit * rd;
        hit.N   = float3(0, 1, 0);

        // 1. Вытаскиваем ошибку вендора (Intel vs NVIDIA)
        // Координаты луча 'rd' вычисляются через normalize(), которая использует
        // rsqrt(). На разных GPU тут возникают микро-погрешности.
        float divergence = frac(sin(dot(hit.pos, float3(12.9898f, 78.233f, 45.164f))) * 43758.5453f);

        // 2. Создаем экстремально плотную микро-сетку.
        // 5000.0f делает ячейки размером с пиксель или меньше —
        // любой субпиксельный сдвиг от divergence переворачивает checker.
        float2 uvGrid = hit.pos.xz * 200.0f + (divergence * 15.0f);

        // Делаем шахматный паттерн
        bool checker = (frac(uvGrid.x) > 0.5f) != (frac(uvGrid.y) > 0.5f);

        // 3. Бьем по цветовой модели
        if (checker) {
            hit.albedo = float3(0.0f, 1.0f, 1.0f); // Чистый Циан
        } else {
            hit.albedo = float3(1.0f, 0.0f, 1.0f); // Чистая Маджента
        }

        hit.roughness = 0.05f;
        hit.metallic  = 0.5f;
        any = true;
    }

    // ── Chrome sphere (center, largest specular lobe) ─────────────────────────
    if (HitSphere(ro, rd, float3(0.0f, 0.55f, 0.0f), 0.55f, tHit) && tHit < hit.t)
    {
        hit.t         = tHit;
        hit.pos       = ro + tHit * rd;
        hit.N         = normalize(hit.pos - float3(0.0f, 0.55f, 0.0f));
        hit.albedo    = float3(0.95f, 0.95f, 0.97f);
        hit.roughness = 0.005f;
        hit.metallic  = 1.0f;
        any = true;
    }

    // ── Gold sphere (left) ────────────────────────────────────────────────────
    if (HitSphere(ro, rd, float3(-1.9f, 0.38f, 1.2f), 0.38f, tHit) && tHit < hit.t)
    {
        hit.t         = tHit;
        hit.pos       = ro + tHit * rd;
        hit.N         = normalize(hit.pos - float3(-1.9f, 0.38f, 1.2f));
        hit.albedo    = float3(1.00f, 0.78f, 0.34f);
        hit.roughness = 0.012f;
        hit.metallic  = 1.0f;
        any = true;
    }

    // ── Copper sphere (right) ─────────────────────────────────────────────────
    if (HitSphere(ro, rd, float3(1.9f, 0.32f, 1.0f), 0.32f, tHit) && tHit < hit.t)
    {
        hit.t         = tHit;
        hit.pos       = ro + tHit * rd;
        hit.N         = normalize(hit.pos - float3(1.9f, 0.32f, 1.0f));
        hit.albedo    = float3(0.95f, 0.54f, 0.29f);
        hit.roughness = 0.018f;
        hit.metallic  = 1.0f;
        any = true;
    }

    // ── Platinum sphere (rear center) ─────────────────────────────────────────
    if (HitSphere(ro, rd, float3(0.0f, 0.45f, 2.8f), 0.45f, tHit) && tHit < hit.t)
    {
        hit.t         = tHit;
        hit.pos       = ro + tHit * rd;
        hit.N         = normalize(hit.pos - float3(0.0f, 0.45f, 2.8f));
        hit.albedo    = float3(0.83f, 0.81f, 0.78f);
        hit.roughness = 0.009f;
        hit.metallic  = 1.0f;
        any = true;
    }

    // ── Tiny mirror-ball A (floor level — grazing view sees a thin ribbon) ────
    if (HitSphere(ro, rd, float3(-0.7f, 0.08f, 3.8f), 0.08f, tHit) && tHit < hit.t)
    {
        hit.t         = tHit;
        hit.pos       = ro + tHit * rd;
        hit.N         = normalize(hit.pos - float3(-0.7f, 0.08f, 3.8f));
        hit.albedo    = float3(0.93f, 0.93f, 0.93f);
        hit.roughness = 0.004f;
        hit.metallic  = 0.95f;
        any = true;
    }

    // ── Tiny mirror-ball B ────────────────────────────────────────────────────
    if (HitSphere(ro, rd, float3(0.7f, 0.08f, 4.1f), 0.08f, tHit) && tHit < hit.t)
    {
        hit.t         = tHit;
        hit.pos       = ro + tHit * rd;
        hit.N         = normalize(hit.pos - float3(0.7f, 0.08f, 4.1f));
        hit.albedo    = float3(0.93f, 0.93f, 0.93f);
        hit.roughness = 0.004f;
        hit.metallic  = 0.95f;
        any = true;
    }

    return any;
}

// ── Cook-Torrance BRDF (GGX NDF · Smith G · Schlick F) ────────────────────────
//
// Intentionally no min() guards on denominators.  The raw FP division at:
//   - den = NdotH²·(a²-1)+1  → near 0 for tiny α and NdotH ≈ 1
//   - 4·NdotV·NdotL           → each factor near 0 at grazing
// is the primary source of vendor-specific pixel differences.
float3 CookTorranceBRDF(float3 N, float3 V, float3 L,
                        float3 albedo, float roughness, float metallic)
{
    float3 H     = normalize(L + V);

    float NdotL  = dot(N, L);
    float NdotV  = dot(N, V);
    float NdotH  = dot(N, H);
    float VdotH  = dot(V, H);

    if (NdotL < 0.0f || NdotV < 0.0f) return float3(0, 0, 0);

    // GGX Normal Distribution Function
    // Critical spike: when a is small and NdotH ≈ 1, den → 0²⁻¹ + 1 ≈ 1-a²
    // → D → a²/((1-a²)² · π), but any FP rounding in NdotH near 1 maps
    // differently across vendors because the function is near its peak gradient.
    float a   = roughness * roughness;
    float a2  = a * a;
    float den = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    float D   = a2 / (PI * den * den);

    // Schlick Fresnel (F0 = albedo for metals)
    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);
    float3 F  = F0 + (1.0f - F0) * pow(max(1.0f - VdotH, 0.0f), 5.0f);

    // Smith G — raw grazing-angle FP stress
    // k = (α+1)²/8 for direct lighting
    float k  = (roughness + 1.0f) * (roughness + 1.0f) / 8.0f;
    float gV = NdotV / (NdotV * (1.0f - k) + k);
    float gL = NdotL / (NdotL * (1.0f - k) + k);

    // Specular: no denominator clamping intentional
    float3 spec = D * F * (gV * gL) / (4.0f * NdotV * NdotL);

    // Diffuse — metals have no diffuse
    float3 kd   = (1.0f - F) * (1.0f - metallic);
    float3 diff = kd * albedo / PI;

    return (diff + spec) * NdotL;
}

// ── Direct lighting with shadow rays ──────────────────────────────────────────
// Shadow rays also call Intersect (no recursion — all calls are inlined).
float3 DirectLighting(Hit hit, float3 V)
{
    float3 col = float3(0, 0, 0);

    [loop]
    for (int i = 0; i < 6; ++i)
    {
        float3 toL  = kLights[i].pos - hit.pos;
        float  dist = length(toL);
        float3 L    = toL / dist;

        // Shadow test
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

// ── Sky (dark — keeps energy in the specular highlights) ──────────────────────
float3 SkyColor(float3 rd)
{
    float h = saturate(rd.y * 12.0f);
    return lerp(float3(0.10f, 0.13f, 0.20f), float3(0.01f, 0.01f, 0.03f), h);
}

// ── Main ─────────────────────────────────────────────────────────────────────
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
        float3 V0 = -rd;
        colour = DirectLighting(hit0, V0);

        // ── One specular reflection bounce ────────────────────────────────────
        // Grazing primary ray → reflection direction R is nearly horizontal →
        // second-bounce BRDF evaluation again at grazing → errors compound.
        if (hit0.metallic > 0.5f)
        {
            float3 R1 = reflect(-V0, hit0.N);
            Hit    hit1;
            if (Intersect(hit0.pos + R1 * 0.003f, R1, hit1))
            {
                float3 V1      = -R1;
                float3 refCol  = DirectLighting(hit1, V1);

                // Fresnel weight at first-bounce surface
                float3 F0r = lerp(float3(0.04f, 0.04f, 0.04f),
                                   hit0.albedo, hit0.metallic);
                float  ndv = max(dot(hit0.N, V0), 0.0f);
                float3 Fr  = F0r + (1.0f - F0r) * pow(max(1.0f - ndv, 0.0f), 5.0f);

                colour += refCol * Fr;
            }
        }

        // Reinhard luminance tone-mapping (preserves hue)
        float lum = dot(colour, float3(0.2126f, 0.7152f, 0.0722f));
        colour    = colour / (lum + 1.0f);
    }
    else
    {
        colour = SkyColor(rd);
    }

    // Gamma 2.2 encode
    colour = pow(max(colour, 0.0f), 1.0f / 2.2f);
    colour = saturate(colour);
    gOutput[id.xy] = float4(colour, 1.0f);
}

)HLSL";

// ---------------------------------------------------------------------------
//  D3D12GrazingSpec — C++ host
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

D3D12GrazingSpec::D3D12GrazingSpec(UINT width, UINT height,
                                    int adapterIndex,
                                    std::wstring outputPath)
    : m_width(width), m_height(height),
      m_adapterIndex(adapterIndex),
      m_outputPath(std::move(outputPath))
{}

std::string D3D12GrazingSpec::WToUtf8(const std::wstring& w)
{
    return WStringToUtf8(w);
}

void D3D12GrazingSpec::Run()
{
    CreateDevice();
    CreateComputePipeline();
    CreateResources();
    Dispatch();
    WaitForGPU();
    SavePNG();
}

void D3D12GrazingSpec::CreateDevice()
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
            wprintf(L"[GrazingSpec] GPU %d selected: %s  (VRAM: %zu MB)\n",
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

void D3D12GrazingSpec::CreateComputePipeline()
{
    ComPtr<ID3DBlob> csBlob, errBlob;
    HRESULT hr = D3DCompile(kGrazingSpecHLSL, strlen(kGrazingSpecHLSL),
                             "GrazingSpecShader", nullptr, nullptr,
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

void D3D12GrazingSpec::CreateResources()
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

void D3D12GrazingSpec::WaitForGPU()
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

void D3D12GrazingSpec::SavePNG()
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

    std::string path = WToUtf8(m_outputPath);
    if (!stbi_write_png(path.c_str(), (int)m_width, (int)m_height,
                         4, pixels.data(), (int)(m_width * 4)))
        throw std::runtime_error("stbi_write_png failed: " + path);

    printf("[GrazingSpec] Adapter %d — Saved: %s  (%u x %u)\n",
           m_adapterIndex, path.c_str(), m_width, m_height);
}
