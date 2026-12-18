#include "Renderer.h"
#include "Scene.h"

#import <ImageIO/ImageIO.h>
#import <MetalKit/MetalKit.h>
#include <algorithm>
#include <stdexcept>

namespace gp
{
namespace
{
using Pipeline = id<MTLRenderPipelineState>;
using Encoder = id<MTLRenderCommandEncoder>;
using Texture = id<MTLTexture>;
using Buffer = id<MTLBuffer>;
using Blit = id<MTLBlitCommandEncoder>;
constexpr auto hdr = MTLPixelFormatRGBA16Float, output = MTLPixelFormatBGRA8Unorm;
constexpr auto depth = MTLPixelFormatDepth32Float;

void check(id<MTLCommandBuffer> buffer)
{
    [buffer commit];
    [buffer waitUntilCompleted];
    if (buffer.status != MTLCommandBufferStatusCompleted)
        throw std::runtime_error(buffer.error ? buffer.error.localizedDescription.UTF8String : "Metal command failed");
}

void saveFrame(id<MTLBuffer> pixels, int w, int h, int stride, NSURL* file)
{
    const auto* bytes = static_cast<const uint8_t*>(pixels.contents);
    unsigned lo = 255, hi = 0;
    for (int y = h/4; y < 3*h/4; y += 7)
        for (int x = w/4; x < 3*w/4; x += 7)
        {
            const unsigned green = bytes[y*stride+x*4+1];
            lo = std::min(lo,green);
            hi = std::max(hi,green);
        }
    if (hi-lo < 40) throw std::runtime_error("Metal frame readback was blank");
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr,pixels.contents,pixels.length,nullptr);
    CGImageRef image = CGImageCreate(w,h,8,32,stride,space,
        CGBitmapInfo(kCGBitmapByteOrder32Little) | CGBitmapInfo(kCGImageAlphaPremultipliedFirst),
        provider,nullptr,false,kCGRenderingIntentDefault);
    CGImageDestinationRef target = CGImageDestinationCreateWithURL((__bridge CFURLRef)file,CFSTR("public.png"),1,nullptr);
    if (target && image) CGImageDestinationAddImage(target,image,nullptr);
    bool ok = target && image && CGImageDestinationFinalize(target);
    if (target) CFRelease(target);
    CGImageRelease(image);
    CGDataProviderRelease(provider);
    CGColorSpaceRelease(space);
    if (!ok) throw std::runtime_error("Could not save Metal frame");
}

struct Buffers
{
    id<MTLBuffer> vertices, indices;
    NSUInteger count;
};


}

struct Renderer::Impl
{
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLLibrary> library;
    id<MTLDepthStencilState> writeDepth, readDepth;
    Pipeline world, backdrop, shadows, cutouts, overlay, translucent, composite;
    Texture textures[12]{}, scene, multisample, zbuffer, target, glyphs, logo;
#ifdef DGP_WORLD
    Texture atlas;
    std::weak_ptr<world::District> district;
#endif
    MTKTextureLoader* loader;
    Scene level;
    Overlay ui;
    std::vector<Buffers> buffers;
    size_t staticEnd = 0;
    ViewSize size{};
    unsigned samples = 0;

    Pipeline pipeline(NSString* vs, NSString* fs, MTLPixelFormat format, bool withDepth,
                      bool blend = false, unsigned count = 1)
    {
        auto* config = [MTLRenderPipelineDescriptor new];
        config.vertexFunction = [library newFunctionWithName:vs];
        if (fs) config.fragmentFunction = [library newFunctionWithName:fs];
        if (!config.vertexFunction || (fs && !config.fragmentFunction))
            throw std::runtime_error("Packaged Metal library is missing a shader");
        config.depthAttachmentPixelFormat = withDepth ? depth : MTLPixelFormatInvalid;
        config.rasterSampleCount = count;
        auto* color = config.colorAttachments[0];
        color.pixelFormat = format;
        if (blend)
        {
            color.blendingEnabled = YES;
            color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            color.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
        }
        NSError* error = nil;
        auto result = [device newRenderPipelineStateWithDescriptor:config error:&error];
        if (!result) throw std::runtime_error(error.localizedDescription.UTF8String);
        return result;
    }

    Texture image(const std::string& name, bool srgb = false)
    {
        NSURL* file = [NSURL fileURLWithPath:resource(name + ".png")];
        NSDictionary* options = @{ MTKTextureLoaderOptionSRGB:@(srgb),
            MTKTextureLoaderOptionGenerateMipmaps:@YES, MTKTextureLoaderOptionOrigin:MTKTextureLoaderOriginTopLeft,
            MTKTextureLoaderOptionTextureUsage:@(MTLTextureUsageShaderRead),
            MTKTextureLoaderOptionTextureStorageMode:@(MTLStorageModePrivate) };
        NSError* error = nil;
        Texture tex = [loader newTextureWithContentsOfURL:file options:options error:&error];
        if (!tex) throw std::runtime_error(name + ": " + error.localizedDescription.UTF8String);
        return tex;
    }

    Texture texture(MTLPixelFormat format, int width, int height, MTLTextureUsage usage, unsigned count = 1)
    {
        MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
            width:width height:height mipmapped:NO];
        desc.usage = usage;
        desc.storageMode = MTLStorageModePrivate;
        if (count > 1)
        {
            desc.textureType = MTLTextureType2DMultisample;
            desc.sampleCount = count;
        }
        Texture result = [device newTextureWithDescriptor:desc];
        if (!result) throw std::runtime_error("Not enough GPU memory for Metal render targets");
        return result;
    }

    template<class T> Buffer stage(const std::vector<T>& data)
    {
        auto buffer = [device newBufferWithBytes:data.data() length:data.size()*sizeof(T)
                                          options:MTLResourceStorageModeShared];
        if (!buffer) throw std::runtime_error("Metal buffer allocation failed");
        return buffer;
    }

    template<class T> Buffer upload(Blit blit, const std::vector<T>& data)
    {
        auto staging = stage(data);
        auto result = [device newBufferWithLength:staging.length options:MTLResourceStorageModePrivate];
        if (!result) throw std::runtime_error("Not enough GPU memory for track or car models");
        [blit copyFromBuffer:staging sourceOffset:0 toBuffer:result destinationOffset:0 size:staging.length];
        return result;
    }

    Scene::Upload uploader(Blit blit)
    {
        return [this,blit](const std::vector<gpu::Vertex>& vertices, const std::vector<int>& indices) {
            buffers.push_back({upload(blit,vertices),indices.empty() ? nil : upload(blit,indices),
                               indices.empty() ? vertices.size() : indices.size()});
            return buffers.size()-1;
        };
    }

    explicit Impl(id<MTLDevice> gpuDevice) : device(gpuDevice)
    {
        queue = [device newCommandQueueWithMaxCommandBufferCount:3];
        NSError* error = nil;
        library = [device newLibraryWithURL:[NSURL fileURLWithPath:resource("default.metallib")] error:&error];
        if (!library || !queue) throw std::runtime_error(error ? error.localizedDescription.UTF8String : "Metal is unavailable");
        shadows = pipeline(@"shadowVertex",nil,MTLPixelFormatInvalid,true);
        cutouts = pipeline(@"shadowVertex",@"shadowLeaf",MTLPixelFormatInvalid,true);
        composite = pipeline(@"fullscreen",@"finishColor",output,false);
        overlay = pipeline(@"glyphVertex",@"glyphColor",output,false,true);
        auto* ds = [MTLDepthStencilDescriptor new];
        ds.depthCompareFunction = MTLCompareFunctionLessEqual;
        ds.depthWriteEnabled = YES;
        writeDepth = [device newDepthStencilStateWithDescriptor:ds];
        ds.depthWriteEnabled = NO;
        readDepth = [device newDepthStencilStateWithDescriptor:ds];
        loader = [[MTKTextureLoader alloc] initWithDevice:device];
        for (int i = 0; i < 10; ++i) textures[i+1] = image(Maps[i],i >= 6 && i <= 8);
        logo = image("Wordmark");
        auto commands = [queue commandBuffer];
        auto blit = [commands blitCommandEncoder];
        const int size = Overlay::atlasSize;
        glyphs = texture(MTLPixelFormatR8Unorm,size,size,MTLTextureUsageShaderRead);
        [blit copyFromBuffer:stage(ui.buildAtlas()) sourceOffset:0 sourceBytesPerRow:size
            sourceBytesPerImage:size*size sourceSize:MTLSizeMake(size,size,1) toTexture:glyphs
            destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
        level.loadModels(uploader(blit));
        staticEnd = buffers.size();
        [blit endEncoding];
        check(commands);
    }

    void circuit(const dg::Track& track)
    {
        if (!level.street && level.course == track.id) return;
        buffers.resize(staticEnd);
        textures[0] = image(Skies[track.id],true);
        auto commands = [queue commandBuffer];
        auto blit = [commands blitCommandEncoder];
        level.loadTrack(track,uploader(blit));
        [blit endEncoding];
        check(commands);
    }

    void resize(int w, int h, const Game& game)
    {
        const auto next = viewSize(w,h,game,device.lowPower);
        const int width = next.width, height = next.height;
        // MSAA is optional. Bound the extra color and depth storage on Retina displays.
        unsigned count = 1;
        if (game.detail != 2 && width*height <= 3300000)
        {
            if (game.detail == 1 && [device supportsTextureSampleCount:4]) count = 4;
            else if ([device supportsTextureSampleCount:2]) count = 2;
            else if (!device.lowPower && [device supportsTextureSampleCount:4]) count = 4;
        }
        bool recreate = samples != count;
        if (recreate)
        {
            world = pipeline(@"worldVertex",@"worldColor",hdr,true,false,count);
            backdrop = pipeline(@"fullscreen",@"skyColor",hdr,true,false,count);
            translucent = pipeline(@"worldVertex",@"worldColor",hdr,true,true,count);
            samples = count;
        }
        if (recreate || scene.width != NSUInteger(width) || scene.height != NSUInteger(height))
        {
            multisample = count > 1 ? texture(hdr,width,height,MTLTextureUsageRenderTarget,count) : nil;
            scene = texture(hdr,width,height,MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
            zbuffer = texture(depth,width,height,MTLTextureUsageRenderTarget,count);
        }
        if (next.shadow != size.shadow)
            textures[11] = texture(depth,next.shadow,next.shadow,MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
        size = next;
    }

    void draw(Encoder encoder, const Draw& item, bool shadow)
    {
        const auto& batch = buffers[item.buffer];
        [encoder setVertexBuffer:batch.vertices offset:0 atIndex:0];
        [encoder setVertexBytes:&item.object length:sizeof(item.object) atIndex:2];
        if (!shadow) [encoder setFragmentBytes:&item.object length:sizeof(item.object) atIndex:2];
        if (batch.indices)
            [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:batch.count indexType:MTLIndexTypeUInt32
                               indexBuffer:batch.indices indexBufferOffset:0];
        else [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:batch.count];
    }

    void renderView(id<MTLCommandBuffer> commands, const gpu::Frame& frame, const std::vector<Draw>& list)
    {
        auto* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.depthAttachment.texture = textures[11];
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionStore;
        pass.depthAttachment.clearDepth = 1;
        auto encoder = [commands renderCommandEncoderWithDescriptor:pass];
        [encoder setDepthStencilState:writeDepth];
        [encoder setVertexBytes:&frame length:sizeof(frame) atIndex:1];
        [encoder setFragmentTexture:textures[8] atIndex:8];
        [encoder setDepthBias:0.3 slopeScale:1.38 clamp:0.002];
        for (bool leaf : {false,true})
        {
            [encoder setRenderPipelineState:leaf ? cutouts : shadows];
            for (const auto& item : list)
                if (item.casts && (item.object.surface == gpu::Foliage) == leaf) draw(encoder,item,true);
        }
        [encoder endEncoding];
        pass.colorAttachments[0].texture = multisample ? multisample : scene;
        pass.colorAttachments[0].resolveTexture = multisample ? scene : nil;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = multisample ? MTLStoreActionMultisampleResolve : MTLStoreActionStore;
        pass.depthAttachment.texture = zbuffer;
        pass.depthAttachment.storeAction = MTLStoreActionDontCare;
        encoder = [commands renderCommandEncoderWithDescriptor:pass];
        [encoder setFragmentTextures:textures withRange:NSMakeRange(0,12)];
        [encoder setVertexBytes:&frame length:sizeof(frame) atIndex:1];
        [encoder setFragmentBytes:&frame length:sizeof(frame) atIndex:1];
        [encoder setRenderPipelineState:backdrop];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        for (bool alpha : {false,true})
        {
            [encoder setDepthStencilState:alpha ? readDepth : writeDepth];
            [encoder setRenderPipelineState:alpha ? translucent : world];
            for (const auto& item : list)
                if (item.lit && (item.object.surface >= gpu::Fence && item.object.surface <= gpu::Ghost) == alpha)
                    draw(encoder,item,false);
        }
        [encoder endEncoding];
    }

    void overlayPass(Encoder encoder, const Game& game, const std::vector<dg::Car>& cars,
                     const gpu::Frame views[2], int w, int h)
    {
        ui.draw(game,w,h,cars,views);
        [encoder setViewport:MTLViewport{0,0,double(w),double(h),0,1}];
        [encoder setRenderPipelineState:overlay];
        [encoder setFragmentTexture:glyphs atIndex:0];
        [encoder setFragmentTexture:logo atIndex:1];
#ifdef DGP_WORLD
        [encoder setFragmentTexture:atlas ? atlas : logo atIndex:2];
#endif
        [encoder setVertexBuffer:stage(ui.vertices) offset:0 atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:ui.vertices.size()];
    }

#ifdef DGP_WORLD
    void updateDistrict(const Game& game)
    {
        if (!game.world || !game.world->map) return;
        auto& drive = *game.world;
        bool map = district.lock() != drive.map;
        if (!map && !drive.scene) return;
        auto commands = [queue commandBuffer];
        auto blit = [commands blitCommandEncoder];
        if (map)
        {
            constexpr int side = world::MapPixels;
            atlas = texture(MTLPixelFormatRGBA8Unorm,side,side,MTLTextureUsageShaderRead);
            [blit copyFromBuffer:stage(drive.map->pixels) sourceOffset:0 sourceBytesPerRow:side*4
             sourceBytesPerImage:side*side*4 sourceSize:MTLSizeMake(side,side,1) toTexture:atlas
             destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
            district = drive.map;
        }
        if (drive.scene)
        {
            buffers.resize(staticEnd);
            if (level.course!=0) textures[0]=image(Skies[0],true);
            level.loadWorld(*drive.scene,uploader(blit));
            drive.scene.reset();
        }
        [blit endEncoding];
        check(commands);
    }
#endif

    id<MTLCommandBuffer> encode(const Game& game, Texture surface)
    {
        const int w = int(surface.width), h = int(surface.height);
#ifdef DGP_WORLD
        updateDistrict(game);
        if (game.page == Page::World)
        {
            auto commands = [queue commandBuffer];
            auto* pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.colorAttachments[0].texture = surface;
            pass.colorAttachments[0].loadAction = MTLLoadActionClear;
            pass.colorAttachments[0].storeAction = MTLStoreActionStore;
            auto encoder = [commands renderCommandEncoderWithDescriptor:pass];
            overlayPass(encoder,game,{},nullptr,w,h);
            [encoder endEncoding];
            return commands;
        }
        if (!game.street())
#endif
            circuit(game.track());
        resize(w,h,game);
        auto commands = [queue commandBuffer];
        if (!commands) throw std::runtime_error("Could not acquire a Metal command buffer");
        const auto cars = game.displayedCars();
        gpu::Frame views[2]{};
        const int count = game.split() ? 2 : 1;
        for (int i = 0; i < count; ++i)
        {
            auto& frame = views[i];
            renderView(commands,frame,level.draws(frame,game,cars,i,size));
            auto* pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.colorAttachments[0].texture = surface;
            pass.colorAttachments[0].loadAction = i ? MTLLoadActionLoad : MTLLoadActionDontCare;
            pass.colorAttachments[0].storeAction = MTLStoreActionStore;
            auto encoder = [commands renderCommandEncoderWithDescriptor:pass];
            const int x = w*i/count, width = w*(i+1)/count-x;
            [encoder setViewport:MTLViewport{double(x),0,double(width),double(h),0,1}];
            [encoder setRenderPipelineState:composite];
            [encoder setFragmentTexture:scene atIndex:0];
            [encoder setFragmentBytes:&frame length:sizeof(frame) atIndex:1];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            if (i == count-1) overlayPass(encoder,game,cars,views,w,h);
            [encoder endEncoding];
        }
        return commands;
    }
};

Renderer::Renderer(id<MTLDevice> device) : impl(std::make_unique<Impl>(device)) {}
Renderer::~Renderer() = default;
Hit Renderer::hit(float x, float y) const { return impl->ui.hit(x,y); }

void Renderer::present(const Game& game, id<CAMetalDrawable> drawable)
{
    auto commands = impl->encode(game,drawable.texture);
    [commands presentDrawable:drawable];
    [commands addCompletedHandler:^(id<MTLCommandBuffer> buffer) {
        if (buffer.error) NSLog(@"Driftglass GPU: %@",buffer.error.localizedDescription);
    }];
    [commands commit];
}

void Renderer::offscreen(const Game& game, int width, int height, NSURL* png)
{
    if (impl->target.width != NSUInteger(width) || impl->target.height != NSUInteger(height))
        impl->target = impl->texture(output,width,height,MTLTextureUsageRenderTarget);
    auto commands = impl->encode(game,impl->target);
    // Discrete Intel-Mac GPUs require texture transfers through buffers, not shared textures.
    const int stride = (width*4+255)&~255;
    id<MTLBuffer> pixels = nil;
    if (png)
    {
        pixels = [impl->device newBufferWithLength:stride*height options:MTLResourceStorageModeShared];
        if (!pixels) throw std::runtime_error("Metal readback allocation failed");
        auto blit = [commands blitCommandEncoder];
        [blit copyFromTexture:impl->target sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
            sourceSize:MTLSizeMake(width,height,1) toBuffer:pixels destinationOffset:0
            destinationBytesPerRow:stride destinationBytesPerImage:stride*height];
        [blit endEncoding];
    }
    check(commands);
    if (png) saveFrame(pixels,width,height,stride,png);
}
}
