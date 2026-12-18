#include "Uniforms.h"

using namespace gpu;
constexpr sampler tiled(address::repeat, filter::linear, mip_filter::linear, max_anisotropy(4));
constexpr sampler skySampler(s_address::repeat, t_address::clamp_to_edge, filter::linear, mip_filter::linear);
constexpr sampler linearSampler(address::clamp_to_edge, filter::linear);
constexpr sampler shadowSampler(address::clamp_to_edge, filter::linear, compare_func::less_equal);
constant float pi = 3.141592654f;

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

vertex Screen fullscreen(uint i [[vertex_id]])
{
    float2 p = float2(i == 1 ? 2 : 0, i == 2 ? 2 : 0);
    return {float4(p * float2(2,-2) + float2(-1,1), 1, 1), p};
}

float3 panorama(texture2d<float> sky, float3 dir, constant Frame& frame, float lod)
{
    float2 uv = float2(atan2(dir.y, dir.x) * (0.5 / pi), acos(clamp(dir.z,-1.f,1.f)) / pi);
    float3 color = sky.sample(skySampler, uv, level(lod)).rgb;
    if (frame.course != 2)
    {
        float angle = length(dir - frame.sun.xyz);
        float3 hue = frame.course == 1 ? float3(1.0,0.68,0.34) : float3(1,0.91,0.78);
        color = mix(color, hue, 1 - smoothstep(0.045f,0.15f,angle));
        color += hue * (1.3 * exp(-angle * 15) + 10 * (1 - smoothstep(0.006f,0.014f,angle)));
    }
    if (frame.weather != 0)
    {
        float cloud = dot(color, float3(0.21,0.72,0.07));
        float3 grey = float3(0.8,0.9,1) * min(0.68f, cloud);
        color = mix(color,grey,frame.weather == 1 ? 0.88f : 0.69f);
        color = mix(min(color,1.1f),frame.fog.rgb,frame.weather == 1 ? 0.47f : 0.33f);
    }
    return color;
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

float sunVisibility(float3 p, float nl, constant Frame& f, depth2d<float> shadow)
{
    if (f.shadows == 0) return 1;
    float3 q = (f.light * float4(p,1)).xyz;
    float fade = smoothstep(0.78f,0.98f,max(abs(q.x),abs(q.y)));
    if (fade >= 1 || q.z <= 0 || q.z >= 1) return 1;
    float2 uv = q.xy * float2(0.5,-0.5) + 0.5;
    float z = q.z - (0.000074 + 0.00034 * (1 - nl));
    float2 t = 0.61 / float(shadow.get_width()) * float2(1,1);
    float sum = shadow.sample_compare(shadowSampler,uv+t,z) + shadow.sample_compare(shadowSampler,uv-t,z)
              + shadow.sample_compare(shadowSampler,uv+float2(-t.x,t.y),z)
              + shadow.sample_compare(shadowSampler,uv+float2(t.x,-t.y),z);
    return mix(0.25 * sum, 1.f, fade);
}

float3 fresnel(float3 base, float cosine)
{
    float p = 1 - saturate(cosine);
    return base + (1 - base) * (p*p*p*p*p);
}

float specular(float nh, float nl, float nv, float rough)
{
    float a = rough * rough;
    float d = (nh * a) * (nh * a) + 1 - nh * nh;
    float k = (rough+1)*(rough+1)*0.125;
    return min(32.f,a*a / max(0.000001f,4*pi*d*d*mix(nl,1.f,k)*mix(nv,1.f,k)));
}

float3 localLights(float3 p, float3 n, float3 reflection, constant Frame& f, float wet, bool road)
{
    float3 result = 0;
    for (uint i = 0; i < f.fixtureCount; ++i)
    {
        float3 offset = f.fixture[i].xyz - p;
        float dist2 = dot(offset,offset);
        float3 l = offset * rsqrt(dist2 + 0.001);
        float intensity = saturate(1 - dist2 * 0.00157) * 105 / (12 + dist2);
        float glint = powr(saturate(dot(l,reflection)),48.f) * wet;
        result += f.bulb[i].rgb * intensity * (saturate(dot(n,l)) + 4.0 * glint);
    }
    if (!road) return result * 0.66;
    for (uint i = 0; i < f.carCount; ++i)
    {
        float2 delta = p.xy - f.car[i].xy;
        float along = dot(delta, f.heading[i].xy);
        float across = abs(dot(delta, float2(-f.heading[i].y,f.heading[i].x)));
        float z = abs(p.z - f.car[i].z);
        float beams = smoothstep(1.6f,4.1f,along) * (1 - smoothstep(5.f,29.f,along));
        beams *= 1 - smoothstep(1.2f, 2.3 + max(0.f,along) * 0.38,across);
        float brake = saturate(1 - abs(along+2.63) * 0.48) * saturate(1 - across * 0.51);
        result += (float3(0.73,0.86,1.0) * beams * 0.68 +
                   float3(1,0.034,0.016) * brake * (0.21 + f.car[i].w)) * saturate(1 - z * 0.5);
    }
    return result;
}

fragment half4 worldColor(Fragment in [[stage_in]], constant Frame& f [[buffer(1)]],
                          constant Instance& o [[buffer(2)]], texture2d<float> sky [[texture(0)]],
                          texture2d<float> wearMap [[texture(1)]], texture2d<float> tarMap [[texture(2)]],
                          texture2d<float> aggregate [[texture(3)]], texture2d<float> ripples [[texture(4)]],
                          texture2d<float> veil [[texture(5)]], texture2d<float> stone [[texture(6)]],
                          texture2d<float> panels [[texture(7)]], texture2d<float> fronds [[texture(8)]],
                          texture2d<float> windows [[texture(9)]], texture2d<float> beads [[texture(10)]],
                          depth2d<float> shadow [[texture(11)]])
{
    float3 p = in.world, view = f.eye.xyz - p;
    float distance = length(view);
    float3 v = view / max(distance,0.001f);
    float3 n = normalize(in.normal);
    float3 t = normalize(in.tangent);
    if (dot(n,v) < 0) n = -n;
    float3 b = cross(n,t);
    float2 uv = in.uv;
    float3 color = in.color;
    float rough = 0.58, metal = 0.04, light = 0, wet = 0;
    const bool night = f.course == 2, rain = f.weather == 1;
    const Surface kind = o.surface;
    if (kind == Ghost)
        return half4(half3(0.12,1.18,1.04),half(0.16 + 0.38 * (1 - saturate(dot(n,v)))));
    if (kind == Contact || kind == Fence || kind == Spray || kind == Exhaust)
    {
        float alpha = veil.sample(tiled,uv).r * o.opacity;
        if (kind == Spray || kind == Exhaust)
            alpha *= 0.24 + veil.sample(tiled,uv+float2(-0.91,0.34)*o.motion).g * 1.38;
        return half4(half3(color*o.energy),half(saturate(alpha)));
    }
    if (kind == Road)
    {
        float3 wear = wearMap.sample(tiled,uv).rgb;
        float3 grit = tarMap.sample(tiled,uv*float2(11,4)).rgb;
        float3 bump = aggregate.sample(tiled,uv*float2(28,10)).rgb*2-1;
        wet = rain ? smoothstep(0.21f,0.83f,0.62*wear.g+0.38*grit.b) : 0.f;
        color *= (0.16+grit.r*0.93)*(wear.r*wear.r+0.14)*(1 - 0.59*wet);
        rough = mix((night ? 0.7 : 0.91)*(0.39+0.61*grit.g)-0.21*wear.b,0.102,wet);
        n = normalize(n+(t*bump.x+b*bump.y)*(0.85-0.82*wet));
        metal = 0;
    }
    else if (kind == Water)
    {
        float2 swell = ripples.sample(tiled,uv + float2(0.016,0.026)*f.time).xy*2-1;
        float2 wind = ripples.sample(tiled,uv*float2(3,4)-float2(0.023,0.015)*f.time).xy*2-1;
        n = normalize(n+float3(0.64*swell+0.33*wind,0));
        rough = 0.16;
        wet = 1;
    }
    else if (kind == Structure)
    {
        float3 patina = veil.sample(tiled,uv).rgb;
        color *= 0.24+0.69*patina.b+0.19*patina.g;
        rough = rain ? 0.34 : 0.58;
        metal = 0.16;
    }
    else if (kind == Terrain)
    {
        float3 layers = stone.sample(tiled,uv).rgb;
        color *= 0.11+layers.r*layers.r;
        n = normalize(n*1.38 + (layers.g*2-1)*t + (layers.b*2-1)*b);
        rough = 0.89;
    }
    else if (kind == Printed)
    {
        color *= panels.sample(tiled,uv).rgb;
        rough = 0.47;
        light = night ? 0.61 : 0.12;
    }
    else if (kind == Foliage)
    {
        float4 leaf = fronds.sample(tiled,uv);
        if (leaf.a < 0.40) discard_fragment();
        color *= leaf.rgb;
        light = 0.3 + 0.85 * saturate(-dot(n,f.sun.xyz));
        rough = 0.78;
    }
    else if (kind == Windows)
    {
        color *= windows.sample(tiled,uv).rgb;
        rough = 0.24;
        light = 2.24;
    }
    else if (kind == Paint || kind == Glass)
    {
        if (rain)
        {
            float3 drops = beads.sample(tiled,uv).rgb;
            n = normalize(n + (t*(2*drops.r-1)+b*(2*drops.g-1))*drops.b*0.38);
        }
        if (kind == Paint)
        {
            color *= (0.48+0.5*saturate(dot(n,v))) * clamp(0.67+0.42*(p.z-o.model[3].z),0.62,1.0);
            metal = 0.4;
            rough = rain ? 0.17 : 0.24;
        }
        else { rough = 0.094; metal = 0.26; }
    }
    else if (kind == Alloy) { metal = 0.86; rough = 0.245; }
    else if (kind == Chrome) { metal = 1; rough = 0.092; }
    else if (kind == Rubber) { metal = 0; rough = 0.86; }
    else if (kind == Carbon) { metal = 0.29; rough = 0.34; }
    else if (kind == Lamp || kind == Brake || kind == Sign || kind == Signal)
    {
        light = kind == Lamp ? (night || rain ? 3.56 : 1.71) : kind == Sign ? (night ? 3.41 : 0.93) : o.energy;
        rough = 0.22;
    }
    float nl = saturate(dot(n,f.sun.xyz));
    float nv = saturate(dot(n,v));
    float3 h = normalize(f.sun.xyz+v);
    float3 reflection = reflect(-v,n);
    float sun = sunVisibility(p,nl,f,shadow);
    float3 env = mix(float3(0.235,0.215,0.195),float3(0.42,0.56,0.76),n.z*0.5+0.5);
    if (f.course==1) env *= float3(1.33,1.04,0.98);
    if (night) env *= float3(0.35,0.49,0.78);
    float3 direct = f.sunlight.rgb * sun * nl;
    float3 diffuse = color * ((1-metal) * (env + direct) + light);
    float3 f0 = mix(float3(kind == Road ? 0.024 : 0.043), color, metal);
    float3 F = fresnel(f0, dot(v,h));
    float nh = saturate(dot(n,h));
    float3 highlights = F * specular(nh,nl,nv,rough);
    if (kind == Paint) highlights += 0.37 * fresnel(float3(0.04),dot(v,h)) * specular(nh,nl,nv,0.11);
    float3 outColor = diffuse + direct * highlights;
    if (rough < 0.59)
    {
        float3 skyLight = panorama(sky,reflection,f,rough*5.0);
        float3 ground = night ? float3(0.027,0.035,0.071) : float3(0.152,0.171,0.193);
        float3 reflected = mix(ground,skyLight,smoothstep(-0.18f,0.24f,reflection.z));
        float3 coat = fresnel(f0, nv);
        if (kind == Paint) coat = coat * 0.45 + fresnel(float3(0.046),nv)*0.68;
        if (kind == Glass) coat = mix(float3(0.081,0.118,0.165),float3(0.82),powr(1-nv,2.4f));
        if (kind == Road) coat *= wet * 0.88;
        outColor += reflected * coat * (1 - rough*rough) * (0.42 + 0.58*sun);
    }
    if ((f.fixtureCount > 0 || f.carCount > 0) && distance < 95 && kind != Foliage && kind != Windows)
        outColor += localLights(p,n,reflection,f,wet,kind == Road || kind == Structure) *
                    (color*(1-metal) + float3(0.047)*(1-rough));
    float haze = 1 - exp(-max(0.f,distance - 19) * f.fog.w);
    float3 fog = f.fog.rgb + 0.12*f.sunlight.rgb * powr(saturate(dot(-v,f.sun.xyz)),9.f);
    // Preserve a per-pixel reflection mask through the HDR resolve.
    return half4(half3(mix(outColor,fog,saturate(haze))),half(wet * (1 - haze)));
}

fragment half4 finishColor(Screen in [[stage_in]], constant Frame& f [[buffer(1)]],
                           texture2d<half> scene [[texture(0)]])
{
    float2 px = 1.0/float2(scene.get_width(),scene.get_height());
    float2 uv = in.uv, center = uv-0.5;
    half4 centerSample = scene.sample(linearSampler,uv);
    half3 m = centerSample.rgb;
    half3 a = scene.sample(linearSampler,uv+float2(px.x,0)).rgb;
    half3 b = scene.sample(linearSampler,uv-float2(px.x,0)).rgb;
    half3 c = scene.sample(linearSampler,uv+float2(0,px.y)).rgb;
    half3 d = scene.sample(linearSampler,uv-float2(0,px.y)).rgb;
    half3 smooth = (a+b+c+d)*0.25h;
    half3 edges = max(max(a,b),max(c,d))-min(min(a,b),min(c,d));
    float contrast = dot(float3(edges),float3(0.25,0.6,0.15));
    float3 color = mix(float3(m),float3(smooth),0.31*smoothstep(0.06f,0.55f,contrast));
    if (centerSample.a > 0.01h)
    {
        // Project the reflected ray back into this driver's scene only.
        float3 ray = f.forward.xyz + center.x*2*f.right.xyz - center.y*2*f.up.xyz;
        ray.z = -ray.z;
        float z = max(dot(f.forward.xyz,ray),0.1f);
        float2 reflected = 0.5 + float2(dot(ray,f.right.xyz)/dot(f.right.xyz,f.right.xyz),
                                        -dot(ray,f.up.xyz)/dot(f.up.xyz,f.up.xyz)) * (0.5/z);
        float2 border = smoothstep(float2(0),float2(0.08),min(reflected,1-reflected));
        float amount = centerSample.a * border.x * border.y * smoothstep(0.f,0.15f,ray.z);
        float3 mirror = float3(scene.sample(linearSampler,reflected).rgb);
        color += min(mirror,float3(2.4)) * amount * (f.course == 2 ? 0.33 : 0.115);
    }
    if (f.motion > 0 && f.speed > 20)
    {
        float2 ray = center * min(f.speed/74.0,1.1) * smoothstep(0.20f,0.54f,length(center)) * 0.006;
        float3 trail = 0;
        for (int i = 1; i <= 3; ++i) trail += float3(scene.sample(linearSampler,uv + ray*i).rgb);
        color = mix(color,trail/3.0,0.38*smoothstep(0.16f,0.39f,length(center)));
    }
    color += max(float3(0),float3(smooth)-1.1) * 0.09;
    if (f.course == 2) color *= 1.07;
    color = mix(float3(dot(color,float3(0.21,0.72,0.07))),color,0.94);
    color *= 1 - 0.48*dot(center,center);
    float3 mapped = saturate((color*(2.51*color+0.03))/(color*(2.43*color+0.59)+0.14));
    return half4(half3(powr(mapped,float3(1.0/2.2))),1);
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
                          texture2d<half> logo [[texture(1)]])
{
    half4 color = in.color;
    if (in.image == 1) color.a *= atlas.sample(linearSampler,in.uv).r;
    if (in.image == 2) color *= logo.sample(linearSampler,in.uv);
    return color;
}
