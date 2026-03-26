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
