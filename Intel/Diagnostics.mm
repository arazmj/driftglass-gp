#include "Renderer.h"
#include "Checks.h"

#import <AVFoundation/AVFoundation.h>
#import <Carbon/Carbon.h>

namespace gp
{
void diagnostics(bool metal, NSURL* directory)
{
    require(![NSFileManager.defaultManager fileExistsAtPath:directory.path] &&
            [NSFileManager.defaultManager createDirectoryAtURL:directory withIntermediateDirectories:YES
                                                   attributes:nil error:nil],"Select a new diagnostics directory");
    if (!metal)
    {
        cpuChecks(directory.fileSystemRepresentation,[](int i) {
            NSURL* url = [NSURL fileURLWithPath:resource("Music/"+std::to_string(i)+".m4a")];
            AVAudioFile* file = [[AVAudioFile alloc] initForReading:url error:nil];
            require(file && file.processingFormat.channelCount == 2 && file.length/file.processingFormat.sampleRate > 90,
                    "Missing or truncated soundtrack");
            AVAudioPCMBuffer* pcm = [[AVAudioPCMBuffer alloc] initWithPCMFormat:file.processingFormat frameCapacity:4096];
            require([file readIntoBuffer:pcm error:nil] && pcm.frameLength == 4096,"Soundtrack decode failed");
        });
#ifdef DGP_WORLD
        worldCpuChecks();
        std::array<bool,128> held{};
        held[kVK_ANSI_W]=held[kVK_ANSI_D]=held[kVK_Space]=true;
        auto gas=drivingInput(held,false,0,0,0,0,false,false);
        held[kVK_ANSI_S]=true;
        require(gas.throttle>0 && gas.steering>0 && gas.drift &&
                drivingInput(held,false,0,0,0,0,false,false).throttle<0,"Mac driving keys failed");
#endif
#ifdef __arm64__
        puts("DGP ARM64 CPU CHECK PASSED: 7 original models, 3 circuits and 3 decoded soundtracks");
#else
        puts("DGP INTEL CPU CHECK PASSED: x86_64, 7 original models, 3 circuits and 3 decoded soundtracks");
#endif
        return;
    }
    auto device = MTLCreateSystemDefaultDevice();
    require(device != nil,"A Metal GPU is required for the rendered lap");
#ifdef __arm64__
    const char* edition = "ARM64 METAL";
#else
    const char* edition = "INTEL METAL";
#endif
    printf("Driftglass %s: %s\n",edition,device.name.UTF8String);
    Renderer renderer(device);
    renderedLap(edition,[&](const Game& game,int w,int h,const char* file) {
        @autoreleasepool
        {
            renderer.offscreen(game,w,h,file ? [directory URLByAppendingPathComponent:@(file)] : nil);
            if (game.page == Page::Home) require(renderer.hit(0.16,0.263).row == 0,"Menu hit test failed");
        }
    });
}

#ifdef DGP_WORLD
void worldChecks(NSURL* directory,bool live,const char* const* route)
{
    fs::path output=directory.fileSystemRepresentation;
    require(fs::create_directories(output),"Use an unused World Drive capture folder");
    auto device=MTLCreateSystemDefaultDevice();
    require(device!=nil,"Metal unavailable");
    printf("World Drive / Metal: %s\n",device.name.UTF8String);
    Renderer renderer(device);
    renderedDrives(output,[&](const Game& game,int w,int h,const char* file) {
        @autoreleasepool
        {
            renderer.offscreen(game,w,h,file ? [directory URLByAppendingPathComponent:@(file)] : nil);
        }
    },[&](float x,float y){return renderer.hit(x,y).row;},live,route);
}
#endif
}
