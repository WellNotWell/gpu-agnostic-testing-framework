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
