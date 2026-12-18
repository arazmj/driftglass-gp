// One material and lighting implementation for Metal 2.3 and Direct3D 11.
#ifdef DGP_D3D11
#define mix lerp
#define powr pow
#define fract frac
#define TILE(tex, coords) tex.Sample(tiled, coords)
#define SCENE(coords) scene.SampleLevel(linearSampler, coords, 0)
#define BODY_Z o.model[2][3]
static const float pi = 3.141592654f;
float3 panorama(Texture2D<float4> sky, float3 dir, Frame frame, float lod)
#else
#define TILE(tex, coords) tex.sample(tiled, coords)
#define SCENE(coords) scene.sample(linearSampler, coords)
#define BODY_Z o.model[3].z
constant float pi = 3.141592654f;
float3 panorama(texture2d<float> sky, float3 dir, constant Frame& frame, float lod)
#endif
{
    float2 uv = float2(atan2(dir.y, dir.x) * (0.5 / pi), acos(clamp(dir.z,-1.f,1.f)) / pi);
#ifdef DGP_D3D11
    float3 color = sky.SampleLevel(skySampler,uv,lod).rgb;
#else
    float3 color = sky.sample(skySampler, uv, level(lod)).rgb;
#endif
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

#ifdef DGP_D3D11
float sunVisibility(float3 p, float nl, Frame f, Texture2D<float> shadow)
#else
float sunVisibility(float3 p, float nl, constant Frame& f, depth2d<float> shadow)
#endif
{
    if (f.shadows == 0) return 1;
#ifdef DGP_D3D11
    float3 q = mul(f.light,float4(p,1)).xyz;
#else
    float3 q = (f.light * float4(p,1)).xyz;
#endif
    float fade = smoothstep(0.78f,0.98f,max(abs(q.x),abs(q.y)));
    if (fade >= 1 || q.z <= 0 || q.z >= 1) return 1;
    float2 uv = q.xy * float2(0.5,-0.5) + 0.5;
    float z = q.z - (0.000074 + 0.00034 * (1 - nl));
#ifdef DGP_D3D11
    uint width, height;
    shadow.GetDimensions(width,height);
    float2 t = 0.61 / float2(width,height);
#define PCF(offset) shadow.SampleCmpLevelZero(shadowSampler,uv+(offset),z)
#else
    float2 t = 0.61 / float(shadow.get_width()) * float2(1,1);
#define PCF(offset) shadow.sample_compare(shadowSampler,uv+(offset),z)
#endif
    float sum = PCF(t) + PCF(-t) + PCF(float2(-t.x,t.y)) + PCF(float2(t.x,-t.y));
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

#ifdef DGP_D3D11
float3 localLights(float3 p, float3 n, float3 reflection, Frame f, float wet, bool road)
#else
float3 localLights(float3 p, float3 n, float3 reflection, constant Frame& f, float wet, bool road)
#endif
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
    for (uint j = 0; j < f.carCount; ++j)
    {
        float2 delta = p.xy - f.car[j].xy;
        float along = dot(delta, f.heading[j].xy);
        float across = abs(dot(delta, float2(-f.heading[j].y,f.heading[j].x)));
        float z = abs(p.z - f.car[j].z);
        float beams = smoothstep(1.6f,4.1f,along) * (1 - smoothstep(5.f,29.f,along));
        beams *= 1 - smoothstep(1.2f, 2.3 + max(0.f,along) * 0.38,across);
        float brake = saturate(1 - abs(along+2.63) * 0.48) * saturate(1 - across * 0.51);
        result += (float3(0.73,0.86,1.0) * beams * 0.68 +
                   float3(1,0.034,0.016) * brake * (0.21 + f.car[j].w)) * saturate(1 - z * 0.5);
    }
    return result;
}

#ifdef DGP_D3D11
float4 worldColor(Fragment frag) : SV_Target
#else
fragment half4 worldColor(Fragment frag [[stage_in]], constant Frame& f [[buffer(1)]],
                          constant Instance& o [[buffer(2)]], texture2d<float> sky [[texture(0)]],
                          texture2d<float> wearMap [[texture(1)]], texture2d<float> tarMap [[texture(2)]],
                          texture2d<float> aggregate [[texture(3)]], texture2d<float> ripples [[texture(4)]],
                          texture2d<float> veil [[texture(5)]], texture2d<float> stone [[texture(6)]],
                          texture2d<float> panels [[texture(7)]], texture2d<float> fronds [[texture(8)]],
                          texture2d<float> windows [[texture(9)]], texture2d<float> beads [[texture(10)]],
                          depth2d<float> shadow [[texture(11)]])
#endif
{
    float3 p = frag.world, view = f.eye.xyz - p;
    float distance = length(view);
    float3 v = view / max(distance,0.001f);
    float3 n = normalize(frag.normal);
    float3 t = normalize(frag.tangent);
    if (dot(n,v) < 0) n = -n;
    float3 b = cross(n,t);
    float2 uv = frag.uv;
    float3 color = frag.color;
    float rough = 0.58, metal = 0.04, light = 0, wet = 0;
    const bool night = f.course == 2, rain = f.weather == 1;
    const Surface kind = o.surface;
    if (kind == Ghost)
        return half4(half3(0.12,1.18,1.04),half(0.16 + 0.38 * (1 - saturate(dot(n,v)))));
    if (kind == Contact || kind == Fence || kind == Spray || kind == Exhaust)
    {
        float alpha = TILE(veil,uv).r * o.opacity;
        if (kind == Spray || kind == Exhaust)
            alpha *= 0.24 + TILE(veil,uv+float2(-0.91,0.34)*o.motion).g * 1.38;
        return half4(half3(color*o.energy),half(saturate(alpha)));
    }
    if (kind == Road)
    {
        float3 wear = TILE(wearMap,uv).rgb;
        float3 grit = TILE(tarMap,uv*float2(11,4)).rgb;
        float3 bump = TILE(aggregate,uv*float2(28,10)).rgb*2-1;
        wet = rain ? smoothstep(0.21f,0.83f,0.62*wear.g+0.38*grit.b) : 0.f;
        color *= (0.16+grit.r*0.93)*(wear.r*wear.r+0.14)*(1 - 0.59*wet);
        rough = mix((night ? 0.7 : 0.91)*(0.39+0.61*grit.g)-0.21*wear.b,0.102,wet);
        n = normalize(n+(t*bump.x+b*bump.y)*(0.85-0.82*wet));
        metal = 0;
    }
    else if (kind == Water)
    {
        float2 swell = TILE(ripples,uv + float2(0.016,0.026)*f.time).xy*2-1;
        float2 wind = TILE(ripples,uv*float2(3,4)-float2(0.023,0.015)*f.time).xy*2-1;
        n = normalize(n+float3(0.64*swell+0.33*wind,0));
        rough = 0.16;
        wet = 1;
    }
    else if (kind == Structure)
    {
        float3 patina = TILE(veil,uv).rgb;
        color *= 0.24+0.69*patina.b+0.19*patina.g;
#ifdef DGP_WORLD
        rough = f.course == 3 ? (rain ? 0.55 : 0.8) : (rain ? 0.34 : 0.58);
#else
        rough = rain ? 0.34 : 0.58;
#endif
        metal = 0.16;
    }
    else if (kind == Terrain)
    {
        float3 layers = TILE(stone,uv).rgb;
        color *= 0.11+layers.r*layers.r;
        n = normalize(n*1.38 + (layers.g*2-1)*t + (layers.b*2-1)*b);
        rough = 0.89;
    }
    else if (kind == Printed)
    {
        color *= TILE(panels,uv).rgb;
        rough = 0.47;
        light = night ? 0.61 : 0.12;
    }
    else if (kind == Foliage)
    {
        float4 leaf = TILE(fronds,uv);
#ifdef DGP_D3D11
        clip(leaf.a - 0.4);
#else
        if (leaf.a < 0.40) discard_fragment();
#endif
        color *= leaf.rgb;
        light = 0.3 + 0.85 * saturate(-dot(n,f.sun.xyz));
        rough = 0.78;
    }
    else if (kind == Windows)
    {
        color *= TILE(windows,uv).rgb;
        rough = 0.24;
        light = 2.24;
    }
#ifdef DGP_WORLD
    else if (kind == Facade)
    {
        // UV units are actual storeys and facade bays, not a fixed texture
        // stretched over an entire outline. Fade mullions below pixel size.
        bool tower = color.b > color.r * 1.05;
        float2 cell = fract(uv);
        float2 clipBay = abs(cell-0.5);
        float2 aa = clamp(fwidth(uv),float2(0.006,0.006),float2(0.23,0.23));
        float2 halfSize = tower ? float2(0.478,0.41) : float2(0.315,0.335);
        if (uv.y < 1.04) halfSize = float2(0.425,0.38);
        float2 aperture = 1-smoothstep(halfSize-aa,halfSize+aa,clipBay);
        float pane = aperture.x*aperture.y*smoothstep(-0.1f,0.16f,uv.y);
        float variance = fract(sin(dot(floor(uv),float2(23.187,77.327)))*1193.7);
        float3 ray = reflect(-v,n);
        float3 reflected = panorama(sky,ray,f,1.2);
        float3 glazing = mix(float3(0.017,0.026,0.037),min(reflected,float3(1.2,1.2,1.2)),
                             (tower ? 0.33 : 0.125)*smoothstep(-0.08f,0.59f,-v.z));
        float floorShade = fract(sin(floor(uv.y)*17.13)*3904.0);
        float cover = smoothstep(0.04f,0.55f,ray.z+0.18*sin(17*ray.y+13*ray.x));
        glazing *= (0.62+0.42*variance)*(0.71+0.29*floorShade)*(0.62+cover*0.48);
        glazing *= tower ? 0.42+color*1.13 : float3(0.68,0.82,0.92);
        if (variance<0.032) glazing = mix(glazing,float3(0.79,0.54,0.32),0.57);
        if (variance>0.87) glazing=mix(glazing,float3(0.33,0.29,0.24),0.18);
        float band = 1-smoothstep(0.405f,0.506f,clipBay.y);
        float sill = smoothstep(halfSize.y-0.015,halfSize.y+0.014,clipBay.y);
        color *= (0.53+0.47*band)*(0.54+0.46*smoothstep(0.f,5.f,uv.y));
        color *= (0.88+0.23*TILE(veil,p.xy*0.015+float2(0,p.z*0.02)).g);
        glazing *= 0.83+0.17*sill;
        color = mix(color,glazing,pane);
        light = pane*(tower?0.63:0.35);
        rough = mix(0.73f,0.32f,pane);
        metal = 0.17*pane;
    }
    else if (kind == Canopy)
    {
        float3 leaf = TILE(veil,uv*0.23).rgb;
        float3 detail = TILE(tarMap,uv*0.16).rgb;
        color *= 0.24 + leaf.g*0.81 + leaf.r*0.22 + detail.g*0.38;
        n=normalize(n+float3(leaf.r-0.5,leaf.g-0.5,leaf.b-0.5)*1.21+(detail-0.5)*1.6);
        light=0.21+0.33*saturate(-dot(n,f.sun.xyz));
        rough=0.93;
        metal=0;
    }
#endif
    else if (kind == Paint || kind == Glass)
    {
        if (rain)
        {
            float3 drops = TILE(beads,uv).rgb;
            n = normalize(n + (t*(2*drops.r-1)+b*(2*drops.g-1))*drops.b*0.38);
        }
        if (kind == Paint)
        {
            color *= (0.48+0.5*saturate(dot(n,v))) * clamp(0.67+0.42*(p.z-BODY_Z),0.62,1.0);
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
    float3 f0 = mix(float3(1,1,1)*(kind == Road ? 0.024 : 0.043), color, metal);
    float3 F = fresnel(f0, dot(v,h));
    float nh = saturate(dot(n,h));
    float3 highlights = F * specular(nh,nl,nv,rough);
    if (kind == Paint) highlights += 0.37 * fresnel(float3(0.04,0.04,0.04),dot(v,h)) * specular(nh,nl,nv,0.11);
    float3 outColor = diffuse + direct * highlights;
    if (rough < 0.59)
    {
        float3 skyLight = panorama(sky,reflection,f,rough*5.0);
        float3 ground = night ? float3(0.027,0.035,0.071) : float3(0.152,0.171,0.193);
        float3 reflected = mix(ground,skyLight,smoothstep(-0.18f,0.24f,reflection.z));
        float3 coat = fresnel(f0, nv);
        if (kind == Paint) coat = coat * 0.45 + fresnel(float3(0.046,0.046,0.046),nv)*0.68;
        if (kind == Glass) coat = mix(float3(0.081,0.118,0.165),float3(0.82,0.82,0.82),powr(1-nv,2.4f));
        if (kind == Road) coat *= wet * 0.88;
#ifdef DGP_WORLD
        if (kind == Facade) coat *= 0.23;
#endif
        outColor += reflected * coat * (1 - rough*rough) * (0.42 + 0.58*sun);
    }
    if ((f.fixtureCount > 0 || f.carCount > 0) && distance < 95 && kind != Foliage && kind != Windows)
        outColor += localLights(p,n,reflection,f,wet,kind == Road || kind == Structure) *
                    (color*(1-metal) + 0.047*(1-rough));
    float haze = 1 - exp(-max(0.f,distance - 19) * f.fog.w);
    float3 fog = f.fog.rgb + 0.12*f.sunlight.rgb * powr(saturate(dot(-v,f.sun.xyz)),9.f);
    // Preserve a per-pixel reflection mask through the HDR resolve.
    return half4(half3(mix(outColor,fog,saturate(haze))),half(wet * (1 - haze)));
}

#ifdef DGP_D3D11
float4 finishColor(Screen frag) : SV_Target
{
    uint width, height;
    scene.GetDimensions(width,height);
    float2 px = 1.0 / float2(width,height);
#else
fragment half4 finishColor(Screen frag [[stage_in]], constant Frame& f [[buffer(1)]],
                           texture2d<half> scene [[texture(0)]])
{
    float2 px = 1.0/float2(scene.get_width(),scene.get_height());
#endif
    float2 uv = frag.uv, center = uv-0.5;
    half4 centerSample = SCENE(uv);
    half3 m = centerSample.rgb;
    half3 a = SCENE(uv+float2(px.x,0)).rgb;
    half3 b = SCENE(uv-float2(px.x,0)).rgb;
    half3 c = SCENE(uv+float2(0,px.y)).rgb;
    half3 d = SCENE(uv-float2(0,px.y)).rgb;
    half3 average = (a+b+c+d)*half(0.25);
    half3 edges = max(max(a,b),max(c,d))-min(min(a,b),min(c,d));
    float contrast = dot(float3(edges),float3(0.25,0.6,0.15));
    float3 color = mix(float3(m),float3(average),0.31*smoothstep(0.06f,0.55f,contrast));
    if (centerSample.a > half(0.01))
    {
        // Project the reflected ray back into this driver's scene only.
        float3 ray = f.forward.xyz + center.x*2*f.right.xyz - center.y*2*f.up.xyz;
        ray.z = -ray.z;
        float z = max(dot(f.forward.xyz,ray),0.1f);
        float2 reflected = 0.5 + float2(dot(ray,f.right.xyz)/dot(f.right.xyz,f.right.xyz),
                                        -dot(ray,f.up.xyz)/dot(f.up.xyz,f.up.xyz)) * (0.5/z);
        float2 border = smoothstep(float2(0,0),float2(0.08,0.08),min(reflected,1-reflected));
        float amount = centerSample.a * border.x * border.y * smoothstep(0.f,0.15f,ray.z);
        float3 mirror = float3(SCENE(reflected).rgb);
        color += min(mirror,float3(2.4,2.4,2.4)) * amount * (f.course == 2 ? 0.33 : 0.115);
    }
    if (f.motion > 0 && f.speed > 20)
    {
        float2 ray = center * min(f.speed/74.0,1.1) * smoothstep(0.20f,0.54f,length(center)) * 0.006;
        float3 trail = 0;
        for (int i = 1; i <= 3; ++i) trail += float3(SCENE(uv + ray*i).rgb);
        color = mix(color,trail/3.0,0.38*smoothstep(0.16f,0.39f,length(center)));
    }
    color += max(float3(0,0,0),float3(average)-1.1) * 0.09;
    if (f.course == 2) color *= 1.07;
    color = mix(float3(1,1,1)*dot(color,float3(0.21,0.72,0.07)),color,0.94);
    color *= 1 - 0.48*dot(center,center);
    float3 mapped = saturate((color*(2.51*color+0.03))/(color*(2.43*color+0.59)+0.14));
    return half4(half3(powr(mapped,float3(1,1,1)/2.2)),1);
}
