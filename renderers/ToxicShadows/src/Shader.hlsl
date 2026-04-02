float4 VSMain(uint id : SV_VertexID) : SV_POSITION
{
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * 2.0f - 1.0f, 0.0f, 1.0f);
}

cbuffer SceneParams : register(b0)
{
    float2 Resolution;
    float Time;
};

float Map(float3 p)
{
    float sphere = length(p - float3(0.0, 1.0, 0.0)) - 1.0;
    float plane = p.y;
    return min(sphere, plane);
}

float3 CalcNormal(float3 p)
{
    const float2 e = float2(0.001, 0.0);
    return normalize(float3(
        Map(p + e.xyy) - Map(p - e.xyy),
        Map(p + e.yxy) - Map(p - e.yxy),
        Map(p + e.yyx) - Map(p - e.yyx)
    ));
}

float CalcSoftShadow(float3 ro, float3 rd, float mint, float maxt, float k)
{
    float res = 1.0;
    float t = mint;
    for(int i = 0; i < 32 && t < maxt; i++)
    {
        float h = Map(ro + rd * t);
        if(h < 0.001) return 0.0;
        res = min(res, k * h / t);
        t += clamp(h, 0.02, 0.10);
    }
    return clamp(res, 0.0, 1.0);
}

float4 PSMain(float4 position : SV_POSITION) : SV_TARGET
{
    float2 uv = (position.xy * 2.0 - Resolution.xy) / Resolution.y;
    uv.y = -uv.y;

    float3 ro = float3(0.0, 2.0, -4.0);
    float3 rd = normalize(float3(uv.x, uv.y - 0.2, 1.5));

    float t = 0.0;
    for(int i = 0; i < 100; i++)
    {
        float d = Map(ro + rd * t);
        if(d < 0.001 || t > 20.0) break;
        t += d;
    }

    float3 finalColor = float3(0.05, 0.05, 0.06);

    if(t < 20.0)
    {
        float3 p = ro + rd * t;
        float3 n = CalcNormal(p);

        float3 albedo = float3(0.8, 0.8, 0.8);

        float3 lightPos = float3(2.0, 4.0, -2.0);
        float3 l = normalize(lightPos - p);

        float diff = max(dot(n, l), 0.0);
        float shadow = CalcSoftShadow(p, l, 0.02, 10.0, 8.0);

        float ambient = clamp(0.5 + 0.5 * n.y, 0.0, 1.0) * 0.2;

        finalColor = albedo * (diff * shadow * float3(1.0, 0.95, 0.9) + ambient * float3(0.8, 0.9, 1.0));
    }

    float hw_val = 1234567.89 + (uv.x * uv.y) * 1e-7;

    for(int i = 0; i < 5; i++)
    {
        hw_val = frac(sin(hw_val) * 87654.321);
    }

    float luma = dot(finalColor, float3(0.2126, 0.7152, 0.0722));
    float shadowMask = 1.0 - smoothstep(0.0, 0.10, luma);

    float shift = hw_val * 0.035 * shadowMask;

    finalColor.g += shift;
    finalColor.r -= shift * 0.5;
    finalColor.b -= shift * 0.5;

    finalColor = max(finalColor, 0.0);

    finalColor = pow(abs(finalColor), float3(1.0/2.2, 1.0/2.2, 1.0/2.2));

    return float4(finalColor, 1.0);
}
