#pragma once

#ifdef __METAL_VERSION__
#include <metal_stdlib>
using namespace metal;
#else
#include <simd/simd.h>
using simd::float2;
using simd::float4;
using simd::float4x4;
struct packed_float3 { float x, y, z; };
#endif

namespace gpu
{
enum Surface : unsigned
{
    Body, Paint, Glass, Rubber, Carbon, Alloy, Chrome, Lamp, Brake, Road, Water, Structure,
    Terrain, Foliage, Printed, Windows, Sign, Signal, Fence, Contact, Spray, Exhaust, Ghost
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
    unsigned course, weather, fixtureCount, carCount;
    float time, speed, motion, shadows;
};
}
