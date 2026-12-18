#ifndef DRIFTGLASS_UNIFORMS
#define DRIFTGLASS_UNIFORMS

#ifdef __METAL_VERSION__
#include <metal_stdlib>
using namespace metal;
#elif !defined(DGP_D3D11)
struct packed_float3 { float x, y, z; };

struct float2
{
    float x, y;
    float2 operator+(float2 a) const { return {x+a.x,y+a.y}; }
    float2 operator-(float2 a) const { return {x-a.x,y-a.y}; }
    float2 operator*(float2 a) const { return {x*a.x,y*a.y}; }
    float2 operator*(float a) const { return {x*a,y*a}; }
    float2 operator/(float a) const { return {x/a,y/a}; }
};

struct alignas(16) float4
{
    float x, y, z, w;
    float4 operator+(float4 a) const { return {x+a.x,y+a.y,z+a.z,w+a.w}; }
    float4 operator-(float4 a) const { return {x-a.x,y-a.y,z-a.z,w-a.w}; }
    float4 operator*(float a) const { return {x*a,y*a,z*a,w*a}; }
    float4 operator*(float4 a) const { return {x*a.x,y*a.y,z*a.z,w*a.w}; }
    float4 operator/(float a) const { return {x/a,y/a,z/a,w/a}; }
};

// Both GPU backends consume column-major matrices with clip depth in [0,1].
struct float4x4
{
    float4 a, b, c, d;
    float4 operator*(float4 p) const { return a*p.x + b*p.y + c*p.z + d*p.w; }
    float4x4 transposed() const
    {
        return {{a.x,b.x,c.x,d.x},{a.y,b.y,c.y,d.y},{a.z,b.z,c.z,d.z},{a.w,b.w,c.w,d.w}};
    }
};
#endif

#ifdef DGP_D3D11
typedef uint Surface;
static const uint
#else
namespace gpu
{
enum Surface : unsigned {
#endif
    Body=0, Paint=1, Glass=2, Rubber=3, Carbon=4, Alloy=5, Chrome=6, Lamp=7, Brake=8,
    Road=9, Water=10, Structure=11, Terrain=12, Foliage=13, Printed=14, Windows=15,
    Sign=16, Signal=17, Fence=18, Contact=19, Spray=20, Exhaust=21, Ghost=22
#ifdef DGP_WORLD
    , Facade=23, Canopy=24
#endif
#ifdef DGP_D3D11
;
#else
};

struct Vertex
{
    packed_float3 position, normal;
    float2 uv;
    packed_float3 tangent;
    unsigned color;
};

struct OverlayVertex
{
    float2 position, uv;
    unsigned color;
    unsigned image;
};
#endif

struct Instance
{
    float4x4 model;
    float4 tint;
    Surface surface;
    float energy;
    float opacity;
    float motion;
};

struct Frame
{
    float4x4 projection, light;
    float4 eye, forward, right, up;
    float4 sun, sunlight, fog;
    float4 fixture[6], bulb[6];
    float4 car[8], heading[8];
#ifdef DGP_D3D11
    uint course, weather, fixtureCount, carCount;
#else
    unsigned course, weather, fixtureCount, carCount;
#endif
    float time, speed, motion, shadows;
};
#if !defined(__METAL_VERSION__) && !defined(DGP_D3D11)
static_assert(sizeof(Vertex) == 48 && sizeof(OverlayVertex) == 24);
static_assert(sizeof(Instance) == 96 && sizeof(Frame) == 720);
#endif
#ifndef DGP_D3D11
}
#endif
#endif
