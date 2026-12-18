#pragma once

#include "Geometry.h"
#include <map>
#include <string_view>

namespace dg
{
constexpr const char* Props[] = {"Marina", "Solar", "Spire", "Grandstand"};
enum class Finish { Solid, Paint, Glass, Rubber, Carbon, Metal, Chrome, Lamps, Brake };

struct Part
{
    Point pivot;
    std::map<Finish, Mesh> surfaces;
};

struct Model
{
    // Body, FL, FR, RL, RR. Wheel positions are assembled, never guessed.
    std::array<Part, 5> parts;
    Point low, high;
    bool load(std::string_view source, bool car, std::string& error);
    Mesh contactPatch() const;
};

std::vector<Landmark> placeProps(const Track& track, const Model& local, const Model& stand);
}
