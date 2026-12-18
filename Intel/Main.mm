#include "Renderer.h"

#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <Carbon/Carbon.h>
#import <GameController/GameController.h>
#import <MetalKit/MetalKit.h>
#include <algorithm>
#include <atomic>
#include <stdexcept>

#if defined(DGP_WORLD) && defined(__arm64__)
static NSString* const appName = @"Driftglass GP World Drive";
static NSString* const appTitle = @"Driftglass GP  /  World Drive";
#elif !defined(__x86_64__)
#error The Intel compatibility app must be compiled for x86_64.
#else
static NSString* const appName = @"Driftglass GP Intel";
#ifdef DGP_WORLD
static NSString* const appTitle = @"Driftglass GP  /  World Drive  /  Intel";
#else
static NSString* const appTitle = @"Driftglass GP  /  Intel Metal";
#endif
#endif

namespace gp
{
void diagnostics(bool metal, NSURL* directory);
#ifdef DGP_WORLD
void worldChecks(NSURL* directory, bool live, const char* const* route);
#endif

dg::Controls drivingInput(const std::array<bool,128>& held,bool split,int player,
                          float stick,float brake,float gas,bool drift,bool boost)
{
    const bool arrows = player || !split;
    const bool left = (!player && held[kVK_ANSI_A]) || (arrows && held[kVK_LeftArrow]);
    const bool right = (!player && held[kVK_ANSI_D]) || (arrows && held[kVK_RightArrow]);
    if ((!player && held[kVK_ANSI_W]) || (arrows && held[kVK_UpArrow])) gas = 1;
    if ((!player && held[kVK_ANSI_S]) || (arrows && held[kVK_DownArrow])) brake = 1;
    dg::Controls cmd;
    cmd.steering = int(right)-int(left);
    if (!left && !right && std::abs(stick) > 0.14) cmd.steering = std::copysign((std::abs(stick)-0.14)/0.86,stick);
    cmd.throttle = brake > 0.08 ? -brake : gas;
    cmd.drift = (player ? held[kVK_ANSI_Comma] : held[kVK_Space]) || drift;
    cmd.boost = (player ? held[kVK_ANSI_Period] : held[kVK_Shift]) || boost;
    return cmd;
}

namespace
{
// The render callback owns the synth. No locking, allocation or AppKit access
// is needed to hand speed, driving state and menu cues to the audio thread.
struct Mixer
{
    dg::Synth synth;
    std::atomic<float> speed{}, music{}, effects{}, cue{};
    std::atomic<unsigned> flags{};
    void render(float* output, size_t count)
    {
        const unsigned bits = flags.load();
        const dg::Sound mix{effects.load(),music.load(),speed.load(),bool(bits&1),bool(bits&2),
                            bool(bits&4),bool(bits&8),bool(bits&16)};
        if (const float pitch = cue.exchange(0)) synth.beep(pitch, mix.menu ? 37 : 9);
        std::array<int16_t,512> samples;
        while (count)
        {
            size_t n = std::min(count,samples.size());
            synth.render({samples.data(),n},mix);
            for (size_t i = 0; i < n; ++i) *output++ = samples[i] / 32768.f;
            count -= n;
        }
    }
};

class Audio
{
    std::shared_ptr<Mixer> mix = std::make_shared<Mixer>();
    AVAudioEngine* engine = [AVAudioEngine new];
    AVAudioPlayer* player = nil;
    int song = -1;
public:
    explicit Audio(Game& game)
    {
        auto* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:dg::Synth::Rate channels:1];
        auto voices = mix;
        auto* source = [[AVAudioSourceNode alloc] initWithFormat:format renderBlock:
            ^OSStatus(BOOL*, const AudioTimeStamp*, AVAudioFrameCount frames, AudioBufferList* data) {
                voices->render(static_cast<float*>(data->mBuffers[0].mData),frames);
                return noErr;
            }];
        [engine attachNode:source];
        [engine connect:source to:engine.mainMixerNode format:format];
        NSError* error = nil;
        if (![engine startAndReturnError:&error])
        {
            NSLog(@"Driftglass audio: %@",error.localizedDescription);
            game.notify("Audio output unavailable. Check your Mac's sound device.");
        }
    }
    ~Audio() { [engine stop]; [player stop]; }
    void update(Game& game, bool active)
    {
        const auto sound = game.sound();
        mix->speed = sound.speed;
        mix->music = active ? sound.music : 0;
        mix->effects = active ? sound.effects : 0;
        mix->flags = sound.driving | (sound.sliding<<1) | (sound.boost<<2) | (sound.rain<<3) | (sound.menu<<4);
        if (game.beep) { mix->cue = game.beep; game.beep = 0; }
        const int next = sound.menu ? -1 : game.options.course;
        if (song != next)
        {
            [player stop];
            player = nil;
            song = next;
            if (song >= 0)
            {
                NSURL* url = [NSURL fileURLWithPath:resource("Music/"+std::to_string(song)+".m4a")];
                NSError* error = nil;
                player = [[AVAudioPlayer alloc] initWithContentsOfURL:url error:&error];
                if (!player)
                {
                    NSLog(@"Driftglass soundtrack: %@",error.localizedDescription);
                    game.notify("This track's soundtrack could not be opened.");
                }
                player.numberOfLoops = -1;
            }
        }
        if (!player) return;
        player.volume = sound.music * 0.81;
        if (!active || game.page == Page::Pause || (game.replayPaused && game.page == Page::Replay) || !game.music)
        {
            if (player.playing) [player pause];
        }
        else if (!player.playing && ![player play])
        {
            game.notify("Unable to play the soundtrack.");
            player = nil;
        }
    }
};

NSURL* userProfile()
{
    auto* manager = NSFileManager.defaultManager;
    NSURL* base = [manager URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
    NSURL* folder = [base URLByAppendingPathComponent:appName isDirectory:YES];
    if (![manager createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:nil])
        throw std::runtime_error("Cannot open the game profile in Application Support.");
    return folder;
}

void problem(NSString* text)
{
    NSAlert* alert = [NSAlert new];
    alert.messageText = appName;
    alert.informativeText = text;
    [alert runModal];
    [NSApp terminate:nil];
}
}
}

@interface RaceView : MTKView <NSWindowDelegate>
@end

@implementation RaceView
{
    std::unique_ptr<gp::Game> _game;
    std::unique_ptr<gp::Renderer> _renderer;
    std::unique_ptr<gp::Audio> _audio;
    std::array<bool,128> _held;
    unsigned _buttons[2];
    double _last;
}

- (instancetype)initWithFrame:(NSRect)frame device:(id<MTLDevice>)device
{
    self = [super initWithFrame:frame device:device];
    if (self)
    {
        self.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
        self.preferredFramesPerSecond = 60;
        self.autoResizeDrawable = YES;
        self.framebufferOnly = YES;
        _game = std::make_unique<gp::Game>(gp::userProfile().fileSystemRepresentation);
        _renderer = std::make_unique<gp::Renderer>(device);
        _audio = std::make_unique<gp::Audio>(*_game);
        _last = CACurrentMediaTime();
    }
    return self;
}

- (BOOL)acceptsFirstResponder { return YES; }

- (void)windowDidResignKey:(NSNotification*)note
{
    _held.fill(false);
    if (_game->page == gp::Page::Race && _game->mode != dg::Mode::Lan) _game->key(gp::Key::Pause);
    _audio->update(*_game,false);
}

- (void)windowDidBecomeKey:(NSNotification*)note { _last = CACurrentMediaTime(); }
- (void)windowWillClose:(NSNotification*)note { _game->disconnect(); }

- (void)keyDown:(NSEvent*)event
{
    using gp::Key;
    const auto code = event.keyCode;
#ifdef DGP_WORLD
    if (_game->searching() && !(event.modifierFlags & NSEventModifierFlagCommand))
    {
        if (code == kVK_Delete) _game->key(Key::Delete);
        else if (code == kVK_Escape) _game->key(Key::Back);
        else if (code == kVK_Return || code == kVK_ANSI_KeypadEnter)
        {
            if (!event.isARepeat) _game->key(Key::Enter);
        }
        else if (code == kVK_UpArrow) _game->key(Key::Up);
        else if (code == kVK_DownArrow) _game->key(Key::Down);
        else if (event.characters.length) _game->world->text(*_game,gp::world::latin(event.characters.UTF8String));
        return;
    }
#endif
    if (event.modifierFlags & NSEventModifierFlagCommand) { [super keyDown:event]; return; }
    if (_game->editing())
    {
        if (code == kVK_Delete) _game->key(Key::Delete);
        else if (code == kVK_Escape) _game->key(Key::Back);
        else if (code == kVK_Return || code == kVK_ANSI_KeypadEnter) _game->key(Key::Enter);
        else
        {
            for (NSUInteger i = 0; i < event.characters.length; ++i)
            {
                const auto c = [event.characters characterAtIndex:i];
                if (c < 128) _game->type(char(c));
            }
        }
        return;
    }
    if (code < _held.size()) _held[code] = true;
    if (event.isARepeat) return;
    switch (code)
    {
        case kVK_F11: _game->toggleFullscreen = true; break;
        case kVK_Return: case kVK_ANSI_KeypadEnter: case kVK_Space: _game->key(Key::Enter); break;
        case kVK_Escape: _game->key(Key::Back); break;
        case kVK_ANSI_P: _game->key(Key::Pause); break;
        case kVK_ANSI_W: case kVK_UpArrow: _game->key(Key::Up); break;
        case kVK_ANSI_S: case kVK_DownArrow: _game->key(Key::Down); break;
        case kVK_ANSI_A: case kVK_LeftArrow: _game->key(Key::Left); break;
        case kVK_ANSI_D: case kVK_RightArrow: _game->key(Key::Right); break;
        case kVK_ANSI_C: _game->key(Key::Camera); break;
        case kVK_ANSI_M: _game->key(Key::Camera2); break;
        case kVK_ANSI_R: _game->key(Key::Recover); break;
        case kVK_ANSI_Slash: _game->key(Key::Recover2); break;
    }
}

- (void)keyUp:(NSEvent*)event
{
    if (event.keyCode < _held.size()) _held[event.keyCode] = false;
}

- (void)flagsChanged:(NSEvent*)event
{
    _held[kVK_Shift] = (event.modifierFlags & NSEventModifierFlagShift) != 0;
}

- (void)point:(NSEvent*)event click:(BOOL)click
{
    if (_game->editing() || _game->driving()) return;
    auto p = [self convertPoint:event.locationInWindow fromView:nil];
    float y = p.y / self.bounds.size.height;
    auto hit = _renderer->hit(p.x/self.bounds.size.width,self.isFlipped ? y : 1-y);
    if (hit.row < 0 || hit.row >= int(_game->rows.size())) return;
    _game->select(hit.row);
    if (click) _game->choose(hit.direction);
}

- (void)mouseMoved:(NSEvent*)event { [self point:event click:NO]; }
#ifdef DGP_WORLD
- (void)paste:(id)sender
{
    if (!_game->searching()) return;
    NSString* value = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
    if (value.length && value.length<=100)
        _game->world->text(*_game,gp::world::latin(value.UTF8String));
    else _game->notify("Paste a short city name or latitude, longitude.");
}

- (BOOL)mapEvent:(NSEvent*)event action:(gp::world::Pointer)action
{
    if (_game->page!=gp::Page::World) return NO;
    auto p = [self convertPoint:event.locationInWindow fromView:nil];
    auto size = self.bounds.size;
    return _game->world->pointer(*_game,action,p.x,self.isFlipped ? p.y : size.height-p.y,size.width,size.height);
}
- (void)mouseDragged:(NSEvent*)event { [self mapEvent:event action:gp::world::Pointer::Drag]; }
- (void)mouseUp:(NSEvent*)event { [self mapEvent:event action:gp::world::Pointer::Up]; }
- (void)scrollWheel:(NSEvent*)event
{
    if (std::abs(event.scrollingDeltaY)>0.15 && event.momentumPhase==NSEventPhaseNone)
        [self mapEvent:event action:event.scrollingDeltaY>0 ? gp::world::Pointer::In : gp::world::Pointer::Out];
}
#endif
- (void)mouseDown:(NSEvent*)event
{
#ifdef DGP_WORLD
    if ([self mapEvent:event action:gp::world::Pointer::Down]) return;
#endif
    [self point:event click:YES];
}
- (void)rightMouseDown:(NSEvent*)event { _game->key(gp::Key::Back); }

- (gp::Inputs)controls
{
    using gp::Key;
    gp::Inputs input{};
    if (!self.window.isKeyWindow) return input;
    NSArray<GCController*>* controllers = GCController.controllers;
    for (int i = 0; i < 2; ++i)
    {
        auto* pad = i < int(controllers.count) ? controllers[i].extendedGamepad : nil;
        input[i] = gp::drivingInput(_held,_game->split(),i,pad.leftThumbstick.xAxis.value,
            pad.leftTrigger.value,pad.rightTrigger.value,pad.buttonA.pressed,pad.buttonX.pressed);
        auto* dpad = pad.dpad;
        const bool pressed[]{bool(dpad.up.pressed),bool(dpad.down.pressed),bool(dpad.left.pressed),
            bool(dpad.right.pressed),bool(pad.buttonA.pressed),bool(pad.buttonB.pressed),
            bool(pad.buttonY.pressed),bool(pad.buttonMenu.pressed)};
        const Key keys[]{Key::Up,Key::Down,Key::Left,Key::Right,Key::Enter,
            _game->page == gp::Page::Race ? (i ? Key::Recover2 : Key::Recover) : Key::Back,
            i ? Key::Camera2 : Key::Camera,Key::Pause};
        unsigned bits = 0;
        for (int k = 0; k < int(std::size(pressed)); ++k)
        {
            if (!pressed[k]) continue;
            bits |= 1u<<k;
            if (!(_buttons[i] & (1u<<k)) && (!i || _game->split())) _game->key(keys[k]);
        }
        _buttons[i] = bits;
    }
    return input;
}

- (void)drawRect:(NSRect)rect
{
    @autoreleasepool
    {
        if (!_game || !_renderer || !_audio) return;
        try
        {
            if (_game->quit) { [NSApp terminate:nil]; return; }
            if (_game->toggleFullscreen)
            {
                _game->toggleFullscreen = false;
                [self.window toggleFullScreen:nil];
            }
            _game->fullscreen = (self.window.styleMask & NSWindowStyleMaskFullScreen) != 0;
            const double now = CACurrentMediaTime();
            _game->advance(now-_last,[self controls]);
            _last = now;
            _audio->update(*_game,self.window.isKeyWindow);
            id<CAMetalDrawable> drawable = self.currentDrawable;
            if (drawable) _renderer->present(*_game,drawable);
        }
        catch (const std::exception& error)
        {
            self.paused = YES;
            gp::problem(@(error.what()));
        }
    }
}
@end

@interface RaceApp : NSObject <NSApplicationDelegate>
@property(nonatomic,strong) NSWindow* window;
@end

@implementation RaceApp
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender { return YES; }
- (void)applicationDidFinishLaunching:(NSNotification*)notification
{
    auto device = MTLCreateSystemDefaultDevice();
    if (!device) { gp::problem(@"This Mac needs a Metal-capable graphics device."); return; }
    auto* menu = [NSMenu new];
    auto* appMenu = [[NSMenu alloc] initWithTitle:@"Driftglass GP"];
    auto* appItem = [menu addItemWithTitle:@"Driftglass GP" action:nil keyEquivalent:@""];
    appItem.submenu = appMenu;
    [appMenu addItemWithTitle:@"Hide Driftglass GP" action:@selector(hide:) keyEquivalent:@"h"];
    [appMenu addItemWithTitle:@"Quit Driftglass GP" action:@selector(terminate:) keyEquivalent:@"q"];
#ifdef DGP_WORLD
    auto* editMenu = [[NSMenu alloc] initWithTitle:@"Edit"];
    [menu addItemWithTitle:@"Edit" action:nil keyEquivalent:@""].submenu = editMenu;
    [editMenu addItemWithTitle:@"Paste location" action:@selector(paste:) keyEquivalent:@"v"];
#endif
    auto* windowMenu = [[NSMenu alloc] initWithTitle:@"Window"];
    auto* windowItem = [menu addItemWithTitle:@"Window" action:nil keyEquivalent:@""];
    windowItem.submenu = windowMenu;
    [windowMenu addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    auto* full = [windowMenu addItemWithTitle:@"Toggle Full Screen" action:@selector(toggleFullScreen:) keyEquivalent:@"f"];
    full.keyEquivalentModifierMask = NSEventModifierFlagControl | NSEventModifierFlagCommand;
    NSApp.mainMenu = menu;
    const NSSize available = NSScreen.mainScreen.visibleFrame.size;
    const double width = std::min({1520.0,available.width*0.92,available.height*1.51});
    const NSRect content = NSMakeRect(0,0,width,width*9/16);
    self.window = [[NSWindow alloc] initWithContentRect:content styleMask:NSWindowStyleMaskTitled |
        NSWindowStyleMaskResizable | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    self.window.title = appTitle;
    self.window.releasedWhenClosed = NO;
    self.window.contentMinSize = NSMakeSize(920,518);
    self.window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
    self.window.acceptsMouseMovedEvents = YES;
    try
    {
        auto* view = [[RaceView alloc] initWithFrame:content device:device];
        self.window.contentView = view;
        self.window.delegate = view;
        [self.window makeFirstResponder:view];
        [self.window center];
        [self.window makeKeyAndOrderFront:nil];
    }
    catch (const std::exception& error) { gp::problem(@(error.what())); }
}
- (void)applicationWillTerminate:(NSNotification*)notification
{
    if ([self.window.contentView isKindOfClass:RaceView.class])
        [(RaceView*)self.window.contentView windowWillClose:notification];
}
@end

int main(int argc, const char* argv[])
{
    @autoreleasepool
    {
#ifdef DGP_WORLD
        const bool route = argc>=2 && !strcmp(argv[1],"--world-route");
        if (argc >= 2 && (route || !strcmp(argv[1],"--world-check") || !strcmp(argv[1],"--world-live")))
        {
            if (argc!=(route?6:3))
            {
                fprintf(stderr,"Specify a new capture directory and, for --world-route, a cached city and two lat,lon pairs.\n");
                return 2;
            }
            try
            {
                gp::worldChecks([NSURL fileURLWithPath:@(argv[2]) isDirectory:YES],
                                !strcmp(argv[1],"--world-live"),route ? argv+3 : nullptr);
                return 0;
            }
            catch (const std::exception& error)
            {
                fprintf(stderr,"World Drive check failed: %s\n",error.what());
                return 1;
            }
        }
#endif
        if (argc >= 2 && (!strcmp(argv[1],"--cpu-check") || !strcmp(argv[1],"--metal-check")))
        {
            if (argc != 3) { fprintf(stderr,"Specify an unused diagnostics directory.\n"); return 2; }
            try
            {
                gp::diagnostics(!strcmp(argv[1],"--metal-check"),[NSURL fileURLWithPath:@(argv[2]) isDirectory:YES]);
                return 0;
            }
            catch (const std::exception& error)
            {
                fprintf(stderr,"Driftglass check failed: %s\n",error.what());
                return 1;
            }
        }
        NSApplication* app = NSApplication.sharedApplication;
        __attribute__((objc_precise_lifetime)) RaceApp* delegate = [RaceApp new];
        app.delegate = delegate;
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        [app run];
        return 0;
    }
}
