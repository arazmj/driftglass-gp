#include "Renderer.h"
#include "Checks.h"

#import <AVFoundation/AVFoundation.h>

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
        puts("DGP INTEL CPU CHECK PASSED: x86_64, 7 original models, 3 circuits and 3 decoded soundtracks");
        return;
    }
    auto device = MTLCreateSystemDefaultDevice();
    require(device != nil,"A Metal GPU is required for the rendered lap");
    printf("Driftglass Intel x86_64 | Metal: %s\n",device.name.UTF8String);
    Renderer renderer(device);
    renderedLap("INTEL METAL",[&](const Game& game,int w,int h,const char* file) {
        @autoreleasepool
        {
            renderer.offscreen(game,w,h,file ? [directory URLByAppendingPathComponent:@(file)] : nil);
            if (game.page == Page::Home) require(renderer.hit(0.16,0.263).row == 0,"Menu hit test failed");
        }
    });
}
}
