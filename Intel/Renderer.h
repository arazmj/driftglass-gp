#pragma once

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include "Overlay.h"
#include <memory>

namespace gp
{
NSString* resource(const std::string& file);
dg::Controls drivingInput(const std::array<bool,128>& held, bool split, int player,
                          float stick, float brake, float gas, bool drift, bool boost);

class Renderer
{
public:
    explicit Renderer(id<MTLDevice> device);
    ~Renderer();
    void present(const Game& game, id<CAMetalDrawable> drawable);
    void offscreen(const Game& game, int width, int height, NSURL* png);
    Hit hit(float x, float y) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
