cbuffer SceneParams : register(b0)
{
    uint gWidth;
    uint gHeight;
};

RWTexture2D<float4> gOutput : register(u0);

static const float PI = 3.14159265358979f;

static const float3 kCamPos    = float3(0.0f, 0.05f, -5.5f);
static const float3 kCamTarget = float3(0.0f, 0.02f,  2.5f);
static const float  kFovY      = 0.28f;

struct PLight { float3 pos; float3 col; float invR2; };

static const PLight kLights[6] = {
    { float3(-2.1f, 0.12f,  0.6f), float3(160.0f, 130.0f,  90.0f), 1.0f },
    { float3( 2.1f, 0.10f, -0.3f), float3( 90.0f, 140.0f, 190.0f), 1.0f },
    { float3( 0.0f, 0.08f,  2.2f), float3(180.0f,  65.0f,  80.0f), 1.0f },
    { float3(-1.1f, 0.18f,  3.8f), float3( 75.0f, 180.0f,  75.0f), 0.8f },
    { float3( 1.4f, 0.14f,  3.2f), float3(130.0f,  85.0f, 160.0f), 0.8f },
    { float3( 0.0f, 0.30f, -1.8f), float3(200.0f, 200.0f, 200.0f), 1.2f },
};

struct Hit
{
    float  t;
    float3 pos;
    float3 N;
    float3 albedo;
    float  roughness;
    float  metallic;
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
    bool any = false;
    float tHit;

    if (HitPlane(ro, rd, 0.0f, tHit) && tHit < hit.t)
    {
        hit.t   = tHit;
        hit.pos = ro + tHit * rd;
        hit.N   = float3(0, 1, 0);

        float divergence = frac(sin(dot(hit.pos, float3(12.9898f, 78.233f, 45.164f))) * 43758.5453f);

        float2 uvGrid = hit.pos.xz * 200.0f + (divergence * 15.0f);

        bool checker = (frac(uvGrid.x) > 0.5f) != (frac(uvGrid.y) > 0.5f);

        if (checker) {
            hit.albedo = float3(0.0f, 1.0f, 1.0f);
        } else {
            hit.albedo = float3(1.0f, 0.0f, 1.0f);
        }

        hit.roughness = 0.05f;
        hit.metallic  = 0.5f;
        any = true;
    }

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

float3 CookTorranceBRDF(float3 N, float3 V, float3 L,
                        float3 albedo, float roughness, float metallic)
{
    float3 H     = normalize(L + V);

    float NdotL  = dot(N, L);
    float NdotV  = dot(N, V);
    float NdotH  = dot(N, H);
    float VdotH  = dot(V, H);

    if (NdotL < 0.0f || NdotV < 0.0f) return float3(0, 0, 0);

    float a   = roughness * roughness;
    float a2  = a * a;
    float den = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    float D   = a2 / (PI * den * den);

    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);
    float3 F  = F0 + (1.0f - F0) * pow(max(1.0f - VdotH, 0.0f), 5.0f);

    float k  = (roughness + 1.0f) * (roughness + 1.0f) / 8.0f;
    float gV = NdotV / (NdotV * (1.0f - k) + k);
    float gL = NdotL / (NdotL * (1.0f - k) + k);

    float3 spec = D * F * (gV * gL) / (4.0f * NdotV * NdotL);

    float3 kd   = (1.0f - F) * (1.0f - metallic);
    float3 diff = kd * albedo / PI;

    return (diff + spec) * NdotL;
}

float3 DirectLighting(Hit hit, float3 V)
{
    float3 col = float3(0, 0, 0);

    [loop]
    for (int i = 0; i < 6; ++i)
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

float3 SkyColor(float3 rd)
{
    float h = saturate(rd.y * 12.0f);
    return lerp(float3(0.10f, 0.13f, 0.20f), float3(0.01f, 0.01f, 0.03f), h);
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
        float3 V0 = -rd;
        colour = DirectLighting(hit0, V0);

        if (hit0.metallic > 0.5f)
        {
            float3 R1 = reflect(-V0, hit0.N);
            Hit    hit1;
            if (Intersect(hit0.pos + R1 * 0.003f, R1, hit1))
            {
                float3 V1      = -R1;
                float3 refCol  = DirectLighting(hit1, V1);

                float3 F0r = lerp(float3(0.04f, 0.04f, 0.04f),
                                   hit0.albedo, hit0.metallic);
                float  ndv = max(dot(hit0.N, V0), 0.0f);
                float3 Fr  = F0r + (1.0f - F0r) * pow(max(1.0f - ndv, 0.0f), 5.0f);

                colour += refCol * Fr;
            }
        }

        float lum = dot(colour, float3(0.2126f, 0.7152f, 0.0722f));
        colour    = colour / (lum + 1.0f);
    }
    else
    {
        colour = SkyColor(rd);
    }

    colour = pow(max(colour, 0.0f), 1.0f / 2.2f);
    colour = saturate(colour);
    gOutput[id.xy] = float4(colour, 1.0f);
}
