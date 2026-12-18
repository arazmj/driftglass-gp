#pragma once

#include "Game.h"
#include "Uniforms.h"

namespace gp
{
struct Hit
{
    int row = -1, direction = 0;
};

class Overlay
{
public:
    static constexpr int atlasSize = 2048;
    std::vector<uint8_t> buildAtlas();
    void draw(const Game& game, int width, int height, const std::vector<dg::Car>& cars,
              const gpu::Frame views[2]);
    Hit hit(float x, float y) const;
    std::vector<gpu::OverlayVertex> vertices;

private:
    static constexpr float sizes[]{42,108};
    static constexpr float rowHeight(float size) { return size*1.3f+8; }
    struct Glyph { float u, v, width, advance; };
    Glyph glyphs[2][95]{};
    struct Row { float x, y, w, h; bool adjustable; };
    std::vector<Row> targets;
    float w = 1440, h = 810, origin = 0, screenWidth = 1440;
    void quad(float2 a, float2 b, float2 c, float2 d, unsigned color, unsigned image = 0,
              float2 uv = {0,0}, float2 size = {1,1});
    void box(float x, float y, float width, float height, dg::RGB color, float opacity = 1);
    void slant(float x, float y, float width, float height, dg::RGB color, float opacity = 1);
    void line(float2 a, float2 b, float thickness, dg::RGB color, float opacity = 1);
    void text(std::string value, float x, float y, float size, dg::RGB color, float limit = 0,
              float alignment = 0, bool italic = false);
    void map(const dg::Track& track, float x, float y, float size, const dg::Race* race, int seat);
    void menu(const Game& game);
    void hud(const Game& game, int player, const std::vector<dg::Car>& cars, const gpu::Frame& frame);
};
}
