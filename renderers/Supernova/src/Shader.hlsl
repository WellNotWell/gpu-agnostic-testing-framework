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
