#include "../Desktop/Uniforms.h"

using namespace gpu;
constexpr sampler tiled(address::repeat, filter::linear, mip_filter::linear, max_anisotropy(4));
constexpr sampler skySampler(s_address::repeat, t_address::clamp_to_edge, filter::linear, mip_filter::linear);
constexpr sampler linearSampler(address::clamp_to_edge, filter::linear);
constexpr sampler shadowSampler(address::clamp_to_edge, filter::linear, compare_func::less_equal);

struct Screen
{
    float4 position [[position]];
    float2 uv;
};
struct Fragment
{
    float4 position [[position]];
    float3 world, normal, tangent;
    float3 color;
    float2 uv;
};

#include "../Desktop/Lighting.h"

vertex Screen fullscreen(uint i [[vertex_id]])
{
    float2 p = float2(i == 1 ? 2 : 0, i == 2 ? 2 : 0);
    return {float4(p * float2(2,-2) + float2(-1,1), 1, 1), p};
}

fragment half4 skyColor(Screen in [[stage_in]], constant Frame& frame [[buffer(1)]],
                        texture2d<float> sky [[texture(0)]])
{
    float2 n = in.uv * float2(2,-2) + float2(-1,1);
    float3 dir = normalize(frame.forward.xyz + frame.right.xyz * n.x + frame.up.xyz * n.y);
    float3 result = panorama(sky,dir,frame,0.0);
    float horizon = 1 - smoothstep(-0.03f,0.125f,dir.z);
    return half4(half3(mix(result,frame.fog.rgb,horizon * (frame.weather == 2 ? 0.92 : 0.47))),0);
}

vertex Screen shadowVertex(device const Vertex* vertices [[buffer(0)]], constant Frame& frame [[buffer(1)]],
                           constant Instance& object [[buffer(2)]], uint i [[vertex_id]])
{
    float4 world = object.model * float4(float3(vertices[i].position),1);
    return {frame.light * world, vertices[i].uv};
}

fragment void shadowLeaf(Screen in [[stage_in]], texture2d<float> frond [[texture(8)]])
{
    if (frond.sample(tiled,in.uv).a < 0.4) discard_fragment();
}

vertex Fragment worldVertex(device const Vertex* vertices [[buffer(0)]], constant Frame& frame [[buffer(1)]],
                            constant Instance& object [[buffer(2)]], uint i [[vertex_id]])
{
    Vertex v = vertices[i];
    float4 p = object.model * float4(float3(v.position),1);
    float3 color = unpack_unorm4x8_to_float(v.color).zyx;
    float3 normal = (object.model * float4(float3(v.normal),0)).xyz;
    float3 tangent = (object.model * float4(float3(v.tangent),0)).xyz;
    return {frame.projection * p, p.xyz, normal, tangent, color * color * object.tint.rgb, v.uv};
}

struct Glyph
{
    float4 position [[position]];
    float2 uv;
    half4 color;
    uint image [[flat]];
};

vertex Glyph glyphVertex(device const OverlayVertex* vertices [[buffer(0)]], uint i [[vertex_id]])
{
    auto v = vertices[i];
    return {float4(v.position,0,1), v.uv, half4(unpack_unorm4x8_to_float(v.color).zyxw), v.image};
}

fragment half4 glyphColor(Glyph in [[stage_in]], texture2d<half> atlas [[texture(0)]],
#ifdef DGP_WORLD
                          texture2d<half> district [[texture(2)]],
#endif
                          texture2d<half> logo [[texture(1)]])
{
    half4 color = in.color;
    if (in.image == 1) color.a *= atlas.sample(linearSampler,in.uv).r;
    if (in.image == 2) color *= logo.sample(linearSampler,in.uv);
#ifdef DGP_WORLD
    if (in.image == 3) color *= district.sample(linearSampler,in.uv);
#endif
    return color;
}
