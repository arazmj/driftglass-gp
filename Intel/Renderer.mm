#include "Renderer.h"

#import <ImageIO/ImageIO.h>
#import <MetalKit/MetalKit.h>
#include <algorithm>
#include <map>
#include <stdexcept>

namespace gp
{
namespace
{
using dg::Point;
using gpu::Surface;
using Pipeline = id<MTLRenderPipelineState>;
using Encoder = id<MTLRenderCommandEncoder>;
using Texture = id<MTLTexture>;
constexpr auto hdr = MTLPixelFormatRGBA16Float, output = MTLPixelFormatBGRA8Unorm;
constexpr auto depth = MTLPixelFormatDepth32Float;
static_assert(sizeof(gpu::Vertex) == 48 && sizeof(gpu::OverlayVertex) == 24);

float4 vector(Point p, float w = 0)
{
    return {float(p.x),float(p.y),float(p.z),w};
}

float4 linear(dg::RGB rgb)
{
    float4 value{float(rgb>>16),float((rgb>>8)&255),float(rgb&255),255};
    return value * value / (255*255);
}

float4x4 transform(const dg::Frame& pose)
{
    return {vector(pose.forward),vector(pose.right),vector(pose.up),vector(pose.center,1)};
}

float4 axis(Point direction, Point center)
{
    return vector(direction, -direction.dot(center));
}

float4x4 projection(Point eye, Point forward, Point right, Point up, double sx, double sy)
{
    constexpr double near = 0.10, far = 3800;
    float4 z = axis(forward,eye);
    float4 depthRow = (z - float4{0,0,0,near}) * float(far/(far-near));
    return simd_transpose(float4x4{axis(right*(1/sx), eye),axis(up*(1/sy), eye),depthRow,z});
}

float4x4 lightProjection(Point focus, Point sun, int resolution)
{
    const Point x = sun.cross(dg::Up).unit(), y = sun.cross(x);
    constexpr double radius = 53;
    auto row = [=](Point dir) {
        auto value = axis(dir*(1/radius),focus);
        // Tie the moving shadow volume to whole texels to avoid crawling at speed.
        value.w = std::round(value.w*resolution/2)*2/resolution;
        return value;
    };
    float4 z = axis(sun*(-1.0/460),focus);
    z.w += 0.5;
    return simd_transpose(float4x4{row(x),row(y),z,float4{0,0,0,1}});
}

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

struct Part
{
    id<MTLBuffer> vertices, indices;
    NSUInteger count;
    Surface material;
    Point center;
    double radius;
};
using Group = std::vector<Part>;

struct CarModel
{
    std::array<Group,5> parts;
    Group contact, jets, spray;
};

struct Draw
{
    const Part* part;
    gpu::Instance object;
    bool lit, casts;
};

packed_float3 pack(Point p) { return {float(p.x),float(p.y),float(p.z)}; }

gpu::Vertex vertex(const dg::Vertex& source, Point face, Surface material)
{
    Point n = source.normal.dot(source.normal) > 0.1 ? source.normal : face;
    if (n.dot(n) < 0.1) n = dg::Up;
    Point t = source.tangent;
    if (t.dot(t) < 0.1) t = (std::abs(n.y) < 0.95 ? dg::Right : dg::Up).cross(n).unit();
    const auto p = source.pos;
    float2 uv{float(source.u),float(source.v)};
    if (material == Surface::Structure)
        uv = {float(std::abs(n.x) > 0.72 ? p.y : p.x)/3.2f,float(std::abs(n.z) > 0.72 ? p.y : p.z)/3.2f};
    if (material == Surface::Glass || material == Surface::Paint || material == Surface::Carbon)
        uv = {float(p.y - p.x*0.68),float(p.z + p.x*0.39)};
    return {pack(p),pack(n),uv,pack(t),source.color};
}

struct Visibility
{
    Point eye, forward, right, up, focus;
    double sx, sy;
    bool visible(Point center, double radius) const
    {
        Point p = center-eye;
        const double d = p.dot(forward);
        return d > -radius && std::abs(p.dot(right)) <= d*sx+radius*std::sqrt(1+sx*sx) &&
               std::abs(p.dot(up)) <= d*sy+radius*std::sqrt(1+sy*sy);
    }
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
    MTKTextureLoader* loader;
    Assets assets;
    Overlay ui;
    CarModel models[dg::Models];
    Group props[4], terrain, signals[3];
    std::vector<dg::Landmark> landmarks;
    std::vector<dg::Fixture> fixtures;
    int course = -1;
    int shadowSize = 0;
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

    template<class T> id<MTLBuffer> stage(const std::vector<T>& data)
    {
        auto buffer = [device newBufferWithBytes:data.data() length:data.size()*sizeof(T)
                                          options:MTLResourceStorageModeShared];
        if (!buffer) throw std::runtime_error("Metal buffer allocation failed");
        return buffer;
    }

    template<class T> id<MTLBuffer> upload(id<MTLBlitCommandEncoder> blit, const std::vector<T>& data)
    {
        auto staging = stage(data);
        auto result = [device newBufferWithLength:staging.length options:MTLResourceStorageModePrivate];
        if (!result) throw std::runtime_error("Not enough GPU memory for track or car models");
        [blit copyFromBuffer:staging sourceOffset:0 toBuffer:result destinationOffset:0 size:staging.length];
        return result;
    }

    void mesh(id<MTLBlitCommandEncoder> blit, Group& group, const dg::Mesh& data, Surface kind)
    {
        if (data.vertices.empty()) return;
        std::map<std::pair<int,int>,std::vector<gpu::Vertex>> chunks;
        if (!data.indices.empty())
        {
            auto& vertices = chunks[{0,0}];
            vertices.reserve(data.vertices.size());
            for (const auto& source : data.vertices) vertices.push_back(vertex(source,source.normal,kind));
        }
        else
        {
            // Cull the large procedural road and scenery by tile. Keep distant
            // ridgelines together and preserve all per-face normals and UV seams.
            for (size_t i = 0; i < data.vertices.size(); i += 3)
            {
                auto* v = data.vertices.data()+i;
                const Point p = v[0].pos;
                const bool tile = data.vertices.size() > 28000 && std::hypot(p.x-100,p.y-200) < 520;
                auto& vertices = chunks[tile ? std::pair{int(std::floor(p.x/96)),int(std::floor(p.y/96))} :
                                                std::pair{-99,-99}];
                const Point face = (v[1].pos-p).cross(v[2].pos-p).unit();
                for (int j = 0; j < 3; ++j) vertices.push_back(vertex(v[j],face,kind));
            }
        }
        for (auto& [cell, vertices] : chunks)
        {
            Point lo{1e8,1e8,1e8}, hi{-1e8,-1e8,-1e8};
            for (const auto& v : vertices)
            {
                const auto p = v.position;
                lo = {std::min(lo.x,double(p.x)),std::min(lo.y,double(p.y)),std::min(lo.z,double(p.z))};
                hi = {std::max(hi.x,double(p.x)),std::max(hi.y,double(p.y)),std::max(hi.z,double(p.z))};
            }
            group.push_back({upload(blit,vertices),data.indices.empty() ? nil : upload(blit,data.indices),
                data.indices.empty() ? vertices.size() : data.indices.size(),kind,(lo+hi)*0.5,(hi-lo).length()*0.5});
        }
    }

    void part(id<MTLBlitCommandEncoder> blit, Group& group, const dg::Part& data)
    {
        constexpr Surface finishes[]{gpu::Body,gpu::Paint,gpu::Glass,gpu::Rubber,gpu::Carbon,gpu::Alloy,
                                     gpu::Chrome,gpu::Lamp,gpu::Brake};
        static_assert(std::size(finishes) == static_cast<size_t>(dg::Finish::Brake)+1);
        for (const auto& [kind, surface] : data.surfaces)
            mesh(blit,group,surface,finishes[static_cast<int>(kind)]);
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
        const char* maps[]{"RoadWear","Tarmac","Aggregate","Ripples","Veil","Strata","Circuit","Frond","Glazing","Beads"};
        for (int i = 0; i < 10; ++i) textures[i+1] = image(maps[i],i >= 6 && i <= 8);
        logo = image("Wordmark");
        auto commands = [queue commandBuffer];
        auto blit = [commands blitCommandEncoder];
        const int size = Overlay::atlasSize;
        glyphs = texture(MTLPixelFormatR8Unorm,size,size,MTLTextureUsageShaderRead);
        [blit copyFromBuffer:stage(ui.buildAtlas()) sourceOffset:0 sourceBytesPerRow:size
            sourceBytesPerImage:size*size sourceSize:MTLSizeMake(size,size,1) toTexture:glyphs
            destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
        for (int i = 0; i < dg::Models; ++i)
        {
            const auto& model = assets.cars[i];
            auto& car = models[i];
            for (int j = 0; j < 5; ++j) part(blit,car.parts[j],model.parts[j]);
            mesh(blit,car.parts[0],dg::plate(i),gpu::Printed);
            mesh(blit,car.contact,model.contactPatch(),gpu::Contact);
            const auto& wheel = model.parts[4].pivot;
            mesh(blit,car.spray,dg::wake(wheel.x,wheel.y),gpu::Spray);
            mesh(blit,car.jets,dg::jets(i),gpu::Exhaust);
        }
        for (int i = 0; i < 4; ++i) part(blit,props[i],assets.props[i].parts[0]);
        [blit endEncoding];
        check(commands);
    }

    void circuit(const dg::Track& track)
    {
        if (course == track.id) return;
        terrain.clear();
        for (auto& pair : signals) pair.clear();
        textures[0] = image(std::array{"SkyKey","SkyRidge","SkyHarbor"}[track.id],true);
        landmarks = dg::placeProps(track,assets.props[track.id],assets.props[3]);
        auto sceneData = dg::buildTrack(track,0,landmarks);
        fixtures = std::move(sceneData.lights);
        auto commands = [queue commandBuffer];
        auto blit = [commands blitCommandEncoder];
        mesh(blit,terrain,sceneData.water,track.id == 1 ? gpu::Terrain : gpu::Water);
        mesh(blit,terrain,sceneData.asphalt,gpu::Road);
        mesh(blit,terrain,sceneData.stone,gpu::Terrain);
        mesh(blit,terrain,sceneData.leaves,gpu::Foliage);
        mesh(blit,terrain,sceneData.buildings,gpu::Windows);
        mesh(blit,terrain,sceneData.panels,gpu::Printed);
        mesh(blit,terrain,sceneData.signs,gpu::Sign);
        mesh(blit,terrain,sceneData.fence,gpu::Fence);
        for (auto& section : sceneData.sections) mesh(blit,terrain,section,gpu::Structure);
        for (int i = 0; i < 3; ++i) mesh(blit,signals[i],sceneData.signals[i],gpu::Signal);
        [blit endEncoding];
        check(commands);
        course = track.id;
    }

    void resize(int w, int h, const Game& game)
    {
        const int views = game.split() ? 2 : 1;
        double scale = 1;
        if (game.detail == 0)
        {
            const double budget = game.split() ? 1180000 : device.lowPower ? 1440000 : 2073600;
            scale = std::min(1.0,std::sqrt(budget / (double(w)*h)));
        }
        else if (game.detail == 2) scale = std::min(0.72,std::sqrt(930000.0 / (double(w)*h)));
        int width = std::max(1,int(std::round(w*scale/views))), height = std::max(1,int(std::round(h*scale)));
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
        const int size = game.detail == 2 ? 768 : game.split() || device.lowPower ? 1280 : 2048;
        if (size != shadowSize)
        {
            textures[11] = texture(depth,size,size,MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
            shadowSize = size;
        }
    }

    Visibility setup(gpu::Frame& f, const Game& game, const std::vector<dg::Car>& cars, int player)
    {
        const auto view = game.view(cars,player);
        Point front = (view.target-view.position).unit();
        Point right = view.up.cross(front).unit(), up = front.cross(right);
        const double sy = std::tan(view.verticalFov*dg::Tau/720);
        const double sx = sy * scene.width/scene.height;
        const Point focus = view.position + front*23;
        const double yaw = dg::SunYaw*dg::Tau/360, angle = dg::SunElevation[course]*dg::Tau/360;
        const Point sun{std::cos(angle)*std::cos(yaw),std::cos(angle)*std::sin(yaw),std::sin(angle)};
        f.projection = projection(view.position,front,right,up,sx,sy);
        f.eye = vector(view.position);
        f.forward = vector(front);
        f.right = vector(right*sx);
        f.up = vector(up*sy);
        f.light = lightProjection(focus,sun,shadowSize);
        f.sun = vector(sun);
        f.course = course;
        f.weather = game.options.weather;
        f.shadows = 1;
        f.time = float(game.time);
        f.motion = game.motion;
        f.speed = game.driving() ? float(cars[game.page == Page::Replay ? game.follow : game.seat(player)].speed) : 0;
        const bool night = course == 2, rain = f.weather == 1;
        f.sunlight = linear(night ? 0xbad4ff : rain ? 0xe2efff : course == 1 ? 0xffbf85 : 0xffe7ca)
                     * (night ? 0.61f : 1.78f) * (rain ? 0.4f : 1.f);
        f.fog = linear(night ? 0x29365e : rain ? 0x82929e : course == 1 ? 0xd09469 : 0x89afbf);
        f.fog.w = f.weather == 2 ? 0.0098 : rain ? 0.0046 : 0.00143;
        if (!fixtures.empty())
        {
            std::partial_sort(fixtures.begin(),fixtures.begin()+std::min<size_t>(6,fixtures.size()),fixtures.end(),
                [focus](const auto& a, const auto& b) {
                    return (a.position-focus).length() < (b.position-focus).length();
                });
            for (const auto& lamp : fixtures)
            {
                if (f.fixtureCount == 6 || (lamp.position-focus).length() > 83) break;
                f.fixture[f.fixtureCount] = vector(lamp.position);
                f.bulb[f.fixtureCount++] = linear(lamp.color);
            }
        }
        if (night || f.weather)
            for (const auto& car : cars)
            {
                const auto pose = dg::carFrame(game.track(),car.distance,car.offset,car.visualYaw());
                if (car.retired || (pose.center-focus).length() > 80) continue;
                f.car[f.carCount] = vector(pose.center,car.braking ? 2.6f : 0);
                f.heading[f.carCount++] = vector(pose.forward);
            }
        return {view.position,front,right,up,focus,sx,sy};
    }

    std::vector<Draw> draws(const Visibility& view, const Game& game, const std::vector<dg::Car>& cars, int player)
    {
        std::vector<Draw> list;
        list.reserve(480);
        auto add = [&](const Group& group, const dg::Frame& pose, dg::RGB paint = 0xffffff, float energy = 0,
                       float opacity = 1, bool ghost = false) {
            for (const auto& batch : group)
            {
                const auto center = pose.at(batch.center.x,batch.center.y,batch.center.z);
                const auto kind = ghost ? gpu::Ghost : batch.material;
                const bool visible = view.visible(center,batch.radius);
                const bool casts = kind < gpu::Fence && kind != gpu::Water && kind != gpu::Windows &&
                                   kind != gpu::Road && kind != gpu::Sign && (center-view.focus).length() < 105+batch.radius;
                if (!visible && !casts) continue;
                const dg::RGB tint = kind == gpu::Paint || kind == gpu::Signal ? paint : 0xffffff;
                list.push_back({&batch,{transform(pose),linear(tint),kind,energy,opacity,float(game.time)},visible,casts});
            }
        };
        add(terrain,{});
        for (const auto& place : landmarks) add(props[place.model],place.frame);
        const double clock = game.race() ? game.race()->clock : -5;
        for (int i = 0; i < 3; ++i)
        {
            const bool active = clock >= i-3 && clock < 2.5;
            add(signals[i],{},!active ? 0x24333a : clock >= 0 ? 0x24ff6f : 0xff1a09,active ? 7:0);
        }
        auto vehicle = [&](const dg::Car& car, bool ghost) {
            const auto pose = dg::carFrame(game.track(),car.distance,car.offset,car.visualYaw());
            const Point offset = pose.center-view.eye;
            if (car.retired || offset.length() > 505) return;
            if (!ghost && game.page == Page::Race && !game.camera[player] && game.race()->intro == 0 &&
                car.slot != game.seat(player) && std::abs(offset.dot(view.right)) < 1.56 &&
                std::abs(offset.dot(view.forward)-0.5) < 3.22) return;
            const auto& carModel = models[car.driver.model];
            const auto& parts = assets.cars[car.driver.model].parts;
            if (!ghost) add(carModel.contact,pose,0xffffff,0.26f,0.82f);
            const double pitch = car.braking ? -0.026 : car.boosting ? 0.018 : 0;
            dg::Frame body = pose;
            body.forward = (pose.forward+pose.up*pitch).unit();
            body.right = (pose.right-pose.up*(car.steer*car.speed*0.00067)).unit();
            body.up = body.forward.cross(body.right).unit();
            add(carModel.parts[0],body,dg::Paints[car.driver.paint],car.braking ? 10.f : 0.45f,1,ghost);
            const double spin = car.distance/std::max(0.2,parts[1].pivot.z);
            for (int i = 1; i <= 4; ++i)
            {
                const auto p = parts[i].pivot;
                auto wheel = pose.turned(i < 3 ? car.steer*0.297 : 0);
                wheel.center = pose.at(p.x,p.y,p.z);
                wheel.forward = wheel.forward*std::cos(spin)-pose.up*std::sin(spin);
                wheel.up = wheel.forward.cross(wheel.right);
                add(carModel.parts[i],wheel,0xffffff,0,1,ghost);
            }
            if (!ghost && car.boosting && car.speed > 2) add(carModel.jets,body,0xffffff,4.5,0.83);
            const bool skid = car.drift > 0.06 || car.impact > 0.23;
            if (!ghost && car.speed > 10 && game.motion && (skid || game.options.weather == 1))
                add(carModel.spray,pose,0xffffff,course == 2 ? 0.24 : 0.57,
                    std::min(1.,(car.speed-10)/46)*(skid ? 0.52 : 0.26));
        };
        for (const auto& car : cars) vehicle(car,false);
        if (game.mode == dg::Mode::Trial && game.page == Page::Race && game.ghost.best)
        {
            const double t = game.race()->clock-cars[0].lapStart;
            const auto p = game.ghost.sample(t);
            if (t > 0 && t < game.ghost.best && std::abs(p.distance-game.track().wrap(cars[0].distance)) > 3.0)
            {
                dg::Car car;
                car.driver.model = game.ghost.model;
                car.distance = p.distance;
                car.offset = p.lane;
                car.angle = p.yaw;
                vehicle(car,true);
            }
        }
        return list;
    }

    void draw(Encoder encoder, const Draw& item, bool shadow)
    {
        const auto& batch = *item.part;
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
                if (item.lit && (item.object.surface >= gpu::Fence) == alpha) draw(encoder,item,false);
        }
        [encoder endEncoding];
    }

    id<MTLCommandBuffer> encode(const Game& game, Texture surface)
    {
        circuit(game.track());
        const int w = int(surface.width), h = int(surface.height);
        resize(w,h,game);
        auto commands = [queue commandBuffer];
        if (!commands) throw std::runtime_error("Could not acquire a Metal command buffer");
        const auto cars = game.displayedCars();
        gpu::Frame views[2]{};
        const int count = game.split() ? 2 : 1;
        for (int i = 0; i < count; ++i)
        {
            auto& frame = views[i];
            const auto visibility = setup(frame,game,cars,i);
            renderView(commands,frame,draws(visibility,game,cars,i));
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
            if (i == count-1)
            {
                ui.draw(game,w,h,cars,views);
                [encoder setViewport:MTLViewport{0,0,double(w),double(h),0,1}];
                [encoder setRenderPipelineState:overlay];
                [encoder setFragmentTexture:glyphs atIndex:0];
                [encoder setFragmentTexture:logo atIndex:1];
                [encoder setVertexBuffer:stage(ui.vertices) offset:0 atIndex:0];
                [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:ui.vertices.size()];
            }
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
