#include "Platform.h"
#include "Checks.h"

#include <xaudio2.h>
#include <wrl/client.h>
#include <algorithm>
#include <fstream>

namespace gp
{
namespace
{
constexpr unsigned songRate = 48000;

Microsoft::WRL::ComPtr<IXAudio2> createEngine()
{
    Microsoft::WRL::ComPtr<IXAudio2> engine;
    check(XAudio2Create(engine.GetAddressOf(),0,XAUDIO2_DEFAULT_PROCESSOR),"XAudio2 failed");
    return engine;
}

std::vector<int16_t> loadSong(int index)
{
    std::ifstream in(resourcePath("Music/"+std::to_string(index)+".pcm"),std::ios::binary|std::ios::ate);
    const std::streamoff size = in.tellg();
    require(size >= 90*songRate*4 && size <= 125*songRate*4 && size%4 == 0,"Missing or truncated stereo soundtrack");
    std::vector<int16_t> samples(size/sizeof(int16_t));
    in.seekg(0);
    require(bool(in.read(reinterpret_cast<char*>(samples.data()),size)),"Could not read the soundtrack");
    return samples;
}

WAVEFORMATEX pcm(WORD channels, DWORD rate)
{
    const WORD block = channels*2;
    return {WAVE_FORMAT_PCM,channels,rate,rate*block,block,16,0};
}
}

void checkAudio()
{
    // Engine creation doesn't need the physical playback endpoint that
    // CreateMasteringVoice requires. The SDK may resolve XAudio2 at runtime.
    auto engine = createEngine();
    require(engine && GetModuleHandleW(L"xaudio2_9.dll"),"Missing Windows XAudio2 2.9 runtime");
    dg::Synth synth;
    std::array<int16_t,2048> block{};
    dg::Sound mix;
    mix.speed = 43;
    mix.driving = true;
    synth.render(block,mix);
    require(std::any_of(block.begin(),block.end(),[](int sample) { return std::abs(sample) > 128; }),
            "Silent engine effects");
    puts("XAudio2 2.9 initialized; synthesized race effects passed without an output device");
}

void checkSong(int index)
{
    const auto samples = loadSong(index);
    for (int i = 0; i < 2; ++i)
    {
        int peak = 0;
        for (size_t j = i; j < samples.size(); j += 2) peak = std::max(peak,std::abs(int(samples[j])));
        require(peak > 128,"Silent soundtrack channel");
    }
}

struct Audio::Impl
{
    Microsoft::WRL::ComPtr<IXAudio2> engine = createEngine();
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice *fx = nullptr, *music = nullptr;
    std::vector<int16_t> track;
    dg::Synth synth;
    std::array<std::array<int16_t,512>,4> chunks{};
    size_t first = 0;
    int song = -1;
    bool playing = false;

    ~Impl()
    {
        if (music) music->DestroyVoice();
        if (fx) fx->DestroyVoice();
        if (master) master->DestroyVoice();
    }

    void select(int next)
    {
        if (music)
        {
            music->DestroyVoice();
            music = nullptr;
            playing = false;
        }
        song = next;
        if (song < 0) { track.clear(); return; }
        track = loadSong(song);
        const auto format = pcm(2,songRate);
        check(engine->CreateSourceVoice(&music,&format),"Cannot create the music channel");
        XAUDIO2_BUFFER sound{};
        sound.AudioBytes = UINT32(track.size()*sizeof(int16_t));
        sound.pAudioData = reinterpret_cast<const BYTE*>(track.data());
        sound.LoopCount = XAUDIO2_LOOP_INFINITE;
        check(music->SubmitSourceBuffer(&sound),"Cannot load the music channel");
    }
};

Audio::Audio() : impl(std::make_unique<Impl>())
{
    check(impl->engine->CreateMasteringVoice(&impl->master),"No sound device available");
    auto format = pcm(1,dg::Synth::Rate);
    check(impl->engine->CreateSourceVoice(&impl->fx,&format),"Cannot create the effects channel");
    check(impl->fx->Start(),"Cannot play the effects channel");
}

Audio::~Audio() = default;

void Audio::update(Game& game, bool active)
{
    auto& m = *impl;
    const auto mix = game.sound();
    if (game.beep) { m.synth.beep(game.beep,mix.menu ? 37 : 9); game.beep = 0; }
    check(m.fx->SetVolume(active ? 1.f : 0.f),"Cannot update the sound level");
    XAUDIO2_VOICE_STATE state{};
    m.fx->GetState(&state,XAUDIO2_VOICE_NOSAMPLESPLAYED);
    // XAudio2 borrows each block until it leaves the voice's FIFO.
    for (size_t i = state.BuffersQueued; i < m.chunks.size(); ++i)
    {
        auto& block = m.chunks[m.first];
        m.synth.render(block,mix);
        XAUDIO2_BUFFER sound{};
        sound.AudioBytes = UINT32(sizeof block);
        sound.pAudioData = reinterpret_cast<const BYTE*>(block.data());
        check(m.fx->SubmitSourceBuffer(&sound),"Cannot queue synthesized sound");
        m.first = (m.first+1)%m.chunks.size();
    }
    const int next = mix.menu ? -1 : game.options.course;
    if (next != m.song) m.select(next);
    if (!m.music) return;
    check(m.music->SetVolume(float(mix.music*0.81)),"Cannot set music volume");
    const bool play = active && mix.driving && game.music;
    if (play != m.playing)
    {
        check(play ? m.music->Start() : m.music->Stop(),"Cannot change music playback");
        m.playing = play;
    }
}
}
