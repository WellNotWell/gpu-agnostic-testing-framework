cbuffer SceneParams : register(b0) {
    uint gWidth;
    uint gHeight;
    uint gGrassCount;
};

struct GrassBlade {
    float4 positionAndHeight;
    float4 facingAndWidth;
};

RWStructuredBuffer<GrassBlade> gGrassDataOut : register(u0);

float hash(uint n) {
    n = (n ^ 61u) ^ (n >> 16u);
    n *= 9u; n ^= (n >> 4u); n *= 0x27d4eb2du; n ^= (n >> 15u);
    float x = float(n) * 2.3283064365386963e-10f;
    x = frac(sin(x * 43758.5453123f) * 43758.5453123f);
    return frac(sin(x * 43758.5453123f) * 43758.5453123f);
}

[numthreads(64, 1, 1)]
void CSMain(uint3 DTid : SV_DispatchThreadID) {
    uint idx = DTid.x;
    if (idx >= gGrassCount) return;

    float x = hash(idx * 3) * 20.0f - 10.0f;
    float z = hash(idx * 3 + 1) * 20.0f - 10.0f;
    
    float angle = hash(idx * 3 + 2) * 3.14159f * 2.0f;
    float3 facing = float3(cos(angle), 0, sin(angle));
    
    GrassBlade blade;
    blade.positionAndHeight = float4(x, 0.0f, z, 0.8f + hash(idx) * 0.4f);
    blade.facingAndWidth = float4(facing.x, facing.y, facing.z, 0.14f);
    
    gGrassDataOut[idx] = blade;
}

StructuredBuffer<GrassBlade> gGrassDataIn : register(t0);

struct PSInput {
    float4 position : SV_POSITION;
    float3 color : COLOR;
    float2 uv : TEXCOORD;
};

matrix createViewProj() {
    float3 camPos = float3(0.0f, 2.0f, -10.0f);
    float3 lookAt = float3(0.0f, 0.0f, 0.0f);
    float3 up = float3(0.0f, 1.0f, 0.0f);
    float3 zaxis = normalize(lookAt - camPos);
    float3 xaxis = normalize(cross(up, zaxis));
    float3 yaxis = cross(zaxis, xaxis);
    matrix view = matrix(
        xaxis.x, yaxis.x, zaxis.x, 0,
        xaxis.y, yaxis.y, zaxis.y, 0,
        xaxis.z, yaxis.z, zaxis.z, 0,
        -dot(xaxis, camPos), -dot(yaxis, camPos), -dot(zaxis, camPos), 1
    );
    float aspect = (float)gWidth / (float)gHeight;
    float fov = 1.0f / tan(1.0f / 2.0f);
    matrix proj = matrix(
        fov/aspect, 0, 0, 0,
        0, fov, 0, 0,
        0, 0, 1.0001f, 1,
        0, 0, -0.10001f, 0
    );
    return mul(view, proj);
}

PSInput VSMain(uint vertexID : SV_VertexID, uint instanceID : SV_InstanceID) {
    GrassBlade blade = gGrassDataIn[instanceID];
    
    uint segment = vertexID / 2;
    float v = segment / 7.0f;
    float sign = (vertexID % 2 == 0) ? -1.0f : 1.0f;
    if (vertexID == 14) { sign = 0.0f; v = 1.0f; }

    float windStrength = sin(blade.positionAndHeight.x * 0.5f + blade.positionAndHeight.z * 0.5f) * 0.5f + 0.5f;
    float3 windDir = normalize(float3(1.0f, 0.0f, 1.0f));
    float3 windOffset = windDir * windStrength * (v * v) * 0.5f;
    
    float3 right = cross(float3(0,1,0), blade.facingAndWidth.xyz);
    float3 pos = blade.positionAndHeight.xyz;
    pos += right * blade.facingAndWidth.w * sign * (1.0f - v);
    pos += float3(0,1,0) * blade.positionAndHeight.w * v;
    pos += windOffset;

    PSInput output;
    output.position = mul(float4(pos, 1.0f), createViewProj());
    
    float3 baseColor = float3(0.05f, 0.2f, 0.05f);
    float3 tipColor = float3(0.2f, 0.6f, 0.1f);
    output.color = lerp(baseColor, tipColor, v);
    output.uv = float2(sign, v);
    
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET {
    float edge = 1.0f - abs(input.uv.x);
    float shading = lerp(0.60f, 1.0f, edge * edge);
    return float4(input.color * shading, 1.0f);
}