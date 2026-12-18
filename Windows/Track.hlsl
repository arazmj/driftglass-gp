#define DGP_D3D11 1
#include "../Desktop/Uniforms.h"

cbuffer ViewData : register(b0) { Frame f; };
cbuffer DrawData : register(b1) { Instance o; };
Texture2D<float4> sky : register(t0);
Texture2D<float4> wearMap : register(t1);
Texture2D<float4> tarMap : register(t2);
Texture2D<float4> aggregate : register(t3);
Texture2D<float4> ripples : register(t4);
Texture2D<float4> veil : register(t5);
Texture2D<float4> stone : register(t6);
Texture2D<float4> panels : register(t7);
Texture2D<float4> fronds : register(t8);
Texture2D<float4> windows : register(t9);
Texture2D<float4> beads : register(t10);
Texture2D<float> shadow : register(t11);
Texture2D<float4> scene : register(t12);
Texture2D<float> atlas : register(t13);
Texture2D<float4> logo : register(t14);
Texture2D<float4> district : register(t15);
SamplerState tiled : register(s0);
SamplerState skySampler : register(s1);
SamplerState linearSampler : register(s2);
SamplerComparisonState shadowSampler : register(s3);

struct Screen
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};
struct Fragment
{
    float4 position : SV_Position;
    float3 world : TEXCOORD0;
    float3 normal : NORMAL;
    float3 tangent : TANGENT;
    float3 color : COLOR;
    float2 uv : TEXCOORD1;
};

#include "../Desktop/Lighting.h"

Screen fullscreen(uint i : SV_VertexID)
{
    float2 uv = float2(i == 1 ? 2 : 0, i == 2 ? 2 : 0);
    Screen result = {float4(uv * float2(2,-2) + float2(-1,1),1,1), uv};
    return result;
}

float4 skyColor(Screen input) : SV_Target
{
    float2 n = input.uv * float2(2,-2) + float2(-1,1);
    float3 dir = normalize(f.forward.xyz + f.right.xyz * n.x + f.up.xyz * n.y);
    float3 result = panorama(sky,dir,f,0);
    float horizon = 1 - smoothstep(-0.03,0.125,dir.z);
    return float4(lerp(result,f.fog.rgb,horizon * (f.weather == 2 ? 0.92 : 0.47)),0);
}

Screen shadowVertex(float3 position : POSITION, float2 uv : TEXCOORD0)
{
    Screen result = {mul(f.light,mul(o.model,float4(position,1))),uv};
    return result;
}

void shadowLeaf(Screen input)
{
    clip(fronds.Sample(tiled,input.uv).a - 0.4);
}

Fragment worldVertex(float3 position : POSITION, float3 normal : NORMAL, float2 uv : TEXCOORD0,
                     float3 tangent : TANGENT, float4 color : COLOR)
{
    float4 p = mul(o.model,float4(position,1));
    Fragment result = {mul(f.projection,p),p.xyz,mul(o.model,float4(normal,0)).xyz,
                       mul(o.model,float4(tangent,0)).xyz,color.bgr*color.bgr*o.tint.rgb,uv};
    return result;
}

struct Glyph
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
    nointerpolation uint image : TEXCOORD1;
};

Glyph glyphVertex(float2 position : POSITION, float2 uv : TEXCOORD0, float4 color : COLOR, uint image : TEXCOORD1)
{
    Glyph result = {float4(position,0,1),uv,color.bgra,image};
    return result;
}

float4 glyphColor(Glyph input) : SV_Target
{
    float4 color = input.color;
    if (input.image == 1) color.a *= atlas.SampleLevel(linearSampler,input.uv,0);
    if (input.image == 2) color *= logo.Sample(linearSampler,input.uv);
    if (input.image == 3) color *= district.SampleLevel(linearSampler,input.uv,0);
    return color;
}
