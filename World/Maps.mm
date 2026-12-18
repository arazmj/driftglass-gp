#include "District.h"
#include "Game.h"

#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#include <algorithm>
#include <functional>
#include <stdexcept>
#include <zlib.h>

// URLSession's decoded response can be much larger than Content-Length.
// Limit received bytes as they arrive, and never forward a geographic query.
@interface DistrictRequest : NSObject <NSURLSessionDataDelegate>
@property(nonatomic,strong) NSMutableData* data;
@property(nonatomic,strong) dispatch_semaphore_t finished;
@property(nonatomic) NSUInteger limit;
@property(nonatomic) NSInteger status;
@property(nonatomic) BOOL failed;
@end
@implementation DistrictRequest
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)reply newRequest:(NSURLRequest*)request
    completionHandler:(void (^)(NSURLRequest*))complete
{
    complete(nil);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task
    didReceiveResponse:(NSURLResponse*)response completionHandler:(void (^)(NSURLSessionResponseDisposition))complete
{
    self.status = ((NSHTTPURLResponse*)response).statusCode;
    complete(self.status == 200 && response.expectedContentLength <= int64_t(self.limit)
             ? NSURLSessionResponseAllow : NSURLSessionResponseCancel);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)chunk
{
    if (chunk.length > self.limit-self.data.length) { self.failed = YES; [task cancel]; }
    else [self.data appendData:chunk];
}
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error
{
    if (error) self.failed = YES;
    dispatch_semaphore_signal(self.finished);
}
@end

namespace gp::world
{
std::string latin(std::string_view utf8)
{
    if (std::all_of(utf8.begin(),utf8.end(),[](unsigned char c){ return c>=32 && c<127; }))
        return std::string(utf8);
    NSString* value = [[NSString alloc] initWithBytes:utf8.data() length:utf8.size() encoding:NSUTF8StringEncoding];
    value = [value stringByApplyingTransform:NSStringTransformToLatin reverse:NO];
    value = [value stringByFoldingWithOptions:NSDiacriticInsensitiveSearch | NSWidthInsensitiveSearch
                                      locale:[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"]];
    std::string out;
    for (NSUInteger i=0; i<value.length; ++i)
    {
        auto c = [value characterAtIndex:i];
        if (c>=32 && c<127) out+=char(c);
    }
    return out;
}

namespace
{
NSString* const Planet = @"https://tiles.openfreemap.org/planet";
NSString* const Terrain = @"https://s3.amazonaws.com/elevation-tiles-prod/terrarium/13";

std::shared_ptr<Job> background(std::function<void(Job&)> run)
{
    static dispatch_queue_t queue = dispatch_queue_create("io.github.arazmj.driftglass.world.maps",DISPATCH_QUEUE_SERIAL);
    auto job = std::make_shared<Job>();
    dispatch_async(queue,^{
        @autoreleasepool
        {
            try { job->check(); run(*job); }
            catch (const std::exception& reason) { job->error = reason.what(); }
            job->done = true;
        }
    });
    return job;
}

NSData* fetch(NSString* path, NSUInteger limit, Job& job)
{
    job.check();
    auto request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:path]];
    [request setValue:@"DriftglassGP-WorldDrive/2.0-alpha4 (native macOS; github.com/arazmj/driftglass-gp)"
        forHTTPHeaderField:@"User-Agent"];
    auto config = NSURLSessionConfiguration.ephemeralSessionConfiguration;
    config.HTTPShouldSetCookies = NO;
    config.URLCredentialStorage = nil;
    config.URLCache = nil;
    config.timeoutIntervalForRequest = 9;
    config.timeoutIntervalForResource = 16;
    auto receiver = [DistrictRequest new];
    receiver.data = [NSMutableData data];
    receiver.limit = limit;
    receiver.finished = dispatch_semaphore_create(0);
    NSURLSession* session = [NSURLSession sessionWithConfiguration:config delegate:receiver delegateQueue:nil];
    auto task = [session dataTaskWithRequest:request];
    [task resume];
    while (dispatch_semaphore_wait(receiver.finished,dispatch_time(DISPATCH_TIME_NOW,100*NSEC_PER_MSEC)))
    {
        if (job.cancel) { [session invalidateAndCancel]; job.check(); }
    }
    [session finishTasksAndInvalidate];
    job.check();
    if (receiver.failed || receiver.status != 200 || !receiver.data.length) return nil;
    return receiver.data;
}

NSString* planetTemplate(Job& job)
{
    NSData* bytes = fetch(Planet,262144,job);
    if (!bytes) throw std::runtime_error("OpenFreeMap is unavailable. Check your connection or use Austin offline.");
    id json = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil];
    id tiles = [json isKindOfClass:NSDictionary.class] ? json[@"tiles"] : nil;
    NSString* url = [tiles isKindOfClass:NSArray.class] ? [tiles firstObject] : nil;
    NSString* pattern = @"^https://tiles\\.openfreemap\\.org/planet/[a-zA-Z0-9_-]+/\\{z\\}/\\{x\\}/\\{y\\}\\.pbf$";
    if (![url isKindOfClass:NSString.class] || url.length>256 ||
        [url rangeOfString:pattern options:NSRegularExpressionSearch].location == NSNotFound)
        throw std::runtime_error("Unrecognized map service response. Austin remains available offline.");
    return url;
}

void tile(District& map, NSData* value, int x, int y)
{
    if (![value isKindOfClass:NSData.class] || value.length > MaxTile || !value.length)
        throw std::runtime_error("Street tile missing. Check your connection or choose another location.");
    auto* bytes = static_cast<const uint8_t*>(value.bytes);
    if (value.length > 2 && bytes[0]==0x1f && bytes[1]==0x8b)
    {
        std::vector<uint8_t> buffer(MaxTile);
        z_stream s{};
        s.next_in = const_cast<Bytef*>(bytes);
        s.avail_in = uInt(value.length);
        s.next_out = buffer.data();
        s.avail_out = uInt(buffer.size());
        if (inflateInit2(&s,31)!=Z_OK) throw std::runtime_error("Tile decompression unavailable.");
        int status = inflate(&s,Z_FINISH);
        inflateEnd(&s);
        if (status!=Z_STREAM_END) throw std::runtime_error("Compressed street tile damaged or too large.");
        map.decode({buffer.data(),s.total_out},x,y);
    }
    else map.decode({bytes,value.length},x,y);
}

bool elevation(District& map, NSData* bytes, int x, int y)
{
    if (![bytes isKindOfClass:NSData.class] || bytes.length < 26 || bytes.length > MaxHeight) return false;
    const uint8_t* png = static_cast<const uint8_t*>(bytes.bytes);
    const uint8_t header[]{137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R',0,0,1,0,0,0,1,0,8};
    if (memcmp(png,header,sizeof header)!=0) return false;
    auto source = CGImageSourceCreateWithData((__bridge CFDataRef)bytes,nullptr);
    if (!source) return false;
    CGImageRef image = CGImageSourceCreateImageAtIndex(source,0,nullptr);
    CFRelease(source);
    if (!image) return false;
    std::vector<uint8_t> pixels(256*256*4);
    auto space = CGColorSpaceCreateDeviceRGB();
    auto ctx = CGBitmapContextCreate(pixels.data(),256,256,8,1024,space,
        CGBitmapInfo(kCGBitmapByteOrder32Big)|CGBitmapInfo(kCGImageAlphaNoneSkipLast));
    CGColorSpaceRelease(space);
    if (!ctx) { CGImageRelease(image); return false; }
    CGContextDrawImage(ctx,CGRectMake(0,0,256,256),image);
    CGContextRelease(ctx);
    CGImageRelease(image);
    terrain(map,x,y,pixels.data());
    return true;
}

void paint(District& map)
{
    constexpr auto n = MapPixels;
    map.pixels.resize(n*n*4);
    auto space = CGColorSpaceCreateDeviceRGB();
    auto ctx = CGBitmapContextCreate(map.pixels.data(),n,n,8,n*4,space,
        CGBitmapInfo(kCGBitmapByteOrder32Big)|CGBitmapInfo(kCGImageAlphaPremultipliedLast));
    CGColorSpaceRelease(space);
    if (!ctx) throw std::runtime_error("Cannot draw the area map.");
    auto ink = [&](dg::RGB color) {
        float r = (color>>16)/255.f, g = ((color>>8)&255)/255.f, b = (color&255)/255.f;
        CGContextSetRGBFillColor(ctx,r,g,b,1);
        CGContextSetRGBStrokeColor(ctx,r,g,b,1);
    };
    ink(0x19283a);
    CGContextFillRect(ctx,CGRectMake(0,0,n,n));
    double m = n/(2*map.grid.half);
    CGContextTranslateCTM(ctx,n/2,n/2);
    CGContextScaleCTM(ctx,m,m);
    CGContextSetLineCap(ctx,kCGLineCapRound);
    mapLayers(map,[&](const Polygon& shape,dg::RGB color) {
        ink(color);
        CGContextBeginPath(ctx);
        for (const auto& ring : shape.rings)
        {
            CGContextMoveToPoint(ctx,ring.front().y,ring.front().x);
            for (size_t i=1; i<ring.size(); ++i) CGContextAddLineToPoint(ctx,ring[i].y,ring[i].x);
            CGContextClosePath(ctx);
        }
        CGContextEOFillPath(ctx);
    },[&](const Road& road,dg::RGB color,double width) {
        ink(color);
        CGContextSetLineWidth(ctx,width);
        CGContextMoveToPoint(ctx,road.a.y,road.a.x);
        CGContextAddLineToPoint(ctx,road.b.y,road.b.x);
        CGContextStrokePath(ctx);
    });
    CGContextRelease(ctx);
}

void store(const fs::path& file, NSDictionary* data, District& map)
{
    auto bin = [NSPropertyListSerialization dataWithPropertyList:data format:NSPropertyListBinaryFormat_v1_0
        options:0 error:nil];
    if (!bin || bin.length>MaxCache || !makeCacheSpace(file)) return;
    map.saved = [bin writeToFile:@(file.c_str()) atomically:YES];
}

void prepare(Job& job, Place place, const fs::path& cache, bool network, bool refresh)
{
    auto map = std::make_shared<District>(std::move(place));
    const auto& grid = map->grid;
    const auto offline = resourcePath("World/Austin");
    const auto file = cache/(grid.key()+".wdmap");
    auto sources = [NSMutableDictionary<NSString*,NSData*> dictionary];
    if (grid.austin())
    {
        map->bundled = true;
    }
    else if (!refresh && !cache.empty() && fs::is_regular_file(file))
    {
        if (fs::file_size(file)>MaxCache) throw std::runtime_error("Cached area too large. Reload from the network.");
        NSData* bin = [NSData dataWithContentsOfFile:@(file.c_str())];
        id saved = bin ? [NSPropertyListSerialization propertyListWithData:bin options:0 format:nil error:nil] : nil;
        if (![saved isKindOfClass:NSDictionary.class])
            throw std::runtime_error("Cached area is unreadable. Use Reload online.");
        [sources addEntriesFromDictionary:saved];
        map->cached = true;
    }
    const bool download = !map->bundled && !map->cached;
    if (download && !network) throw std::runtime_error("This area is not saved. Load it online or choose Austin.");
    NSString* url = download ? planetTemplate(job) : nil;
    if (url) sources[@"Source.txt"] = [url dataUsingEncoding:NSUTF8StringEncoding];
    auto source = [&](NSString* key, NSString* path, NSUInteger limit) -> NSData* {
        if (map->bundled) return [NSData dataWithContentsOfFile:@((offline/key.UTF8String).c_str())];
        if (map->cached) return sources[key];
        NSData* data = fetch(path,limit,job);
        if (data) sources[key] = data;
        return data;
    };
    readDistrict(*map,job,[&](int x,int y,int dx,int dy) {
        NSString* name = [NSString stringWithFormat:@"%d-%d.pbf",x,y];
        NSString* path = [url stringByReplacingOccurrencesOfString:@"{z}/{x}/{y}"
            withString:[NSString stringWithFormat:@"14/%d/%d",x,y]];
        tile(*map,source(name,path,MaxTile),dx,dy);
    },[&](int x,int y) {
        NSString* name = [NSString stringWithFormat:@"dem-%d-%d.png",x,y];
        NSString* path = [NSString stringWithFormat:@"%@/%d/%d.png",Terrain,x,y];
        return elevation(*map,source(name,path,MaxHeight),x,y);
    });
    paint(*map);
    job.check();
    if (download && !cache.empty()) store(file,sources,*map);
    job.map = std::move(map);
}
}

std::shared_ptr<Job> load(const Place& place, const fs::path& cache, bool network, bool refresh)
{
    return background([=](Job& job){ prepare(job,place,cache,network,refresh); });
}

std::shared_ptr<Job> build(const std::shared_ptr<District>& map, const std::shared_ptr<Route>& route)
{
    return background([=](Job& job){ scenery(*map,*route,job); });
}
}
