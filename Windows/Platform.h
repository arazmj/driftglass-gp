#pragma once

#include "Overlay.h"
#include <memory>
#include <winsock2.h>
#include <windows.h>

namespace gp
{
void check(HRESULT result, const char* operation);
fs::path profilePath();
void checkAudio();
void checkSong(int index);

class Audio
{
public:
    Audio();
    ~Audio();
    void update(Game& game, bool active);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

class Renderer
{
public:
    explicit Renderer(bool warp);
    ~Renderer();
    Hit hit(float x, float y) const;
    HRESULT present(const Game& game, HWND window);
    void offscreen(const Game& game, int width, int height, const fs::path& capture);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
