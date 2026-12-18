#pragma once

#include "Game.h"
#include "Uniforms.h"
#include <functional>

namespace gp
{
constexpr const char* Maps[]{"RoadWear","Tarmac","Aggregate","Ripples","Veil","Strata","Circuit","Frond","Glazing","Beads"};
constexpr const char* Skies[]{"SkyKey","SkyRidge","SkyHarbor"};

struct Draw
{
    size_t buffer;
    gpu::Instance object;
    bool lit, casts;
};

struct ViewSize
{
    int width, height, shadow;
};

ViewSize viewSize(int w, int h, const Game& game, bool lowPower);

// Each backend owns its immutable GPU buffers. Only the venue suffix is
// replaced on a circuit change; the fleet and landmark meshes are reused.
class Scene
{
public:
    using Upload = std::function<size_t(const std::vector<gpu::Vertex>&,const std::vector<int>&)>;
    void loadModels(const Upload& upload);
    void loadTrack(const dg::Track& track, const Upload& upload);
#ifdef DGP_WORLD
    void loadWorld(const dg::Landscape& scene, const Upload& upload);
#endif
    bool street = false;
    std::vector<Draw> draws(gpu::Frame& frame, const Game& game, const std::vector<dg::Car>& cars,
                            int player, ViewSize size);
    int course = -1;

private:
    struct Part
    {
        size_t buffer;
        gpu::Surface material;
        dg::Point center;
        double radius;
    };
    using Group = std::vector<Part>;
    struct CarModel
    {
        std::array<Group,5> parts;
        Group contact, jets, spray;
    };

    Assets assets;
    CarModel models[dg::Models];
    Group props[4], terrain, signals[3];
    std::vector<dg::Landmark> landmarks;
    std::vector<dg::Fixture> fixtures;
    void mesh(const Upload& upload, Group& group, const dg::Mesh& data, gpu::Surface kind);
    void part(const Upload& upload, Group& group, const dg::Part& data);
};
}
