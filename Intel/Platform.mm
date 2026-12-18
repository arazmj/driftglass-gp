#include "Renderer.h"

#include <algorithm>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>

namespace gp
{
NSString* resource(const std::string& file)
{
    return [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@(file.c_str())];
}

fs::path resourcePath(const std::string& file)
{
    return resource(file).fileSystemRepresentation;
}

void Game::config(bool write)
{
    if (profile.empty()) return;
    NSURL* file = [NSURL fileURLWithPath:@((profile / "Driver.plist").c_str())];
    if (write)
    {
        NSDictionary* values = @{@"name": @(driver[0].name.c_str()), @"model": @(driver[0].model),
            @"paint": @(driver[0].paint), @"model2": @(driver[1].model), @"paint2": @(driver[1].paint),
            @"camera": @(camera[0]), @"camera2": @(camera[1]), @"music": @(music), @"effects": @(effects),
            @"automatic": @(automatic), @"motion": @(motion), @"detail": @(detail)};
        if (![values writeToURL:file error:nil]) notify("Could not save your driver settings.");
        return;
    }
    if (![NSFileManager.defaultManager fileExistsAtPath:file.path]) return;
    NSDictionary* values = [NSDictionary dictionaryWithContentsOfURL:file error:nil];
    if (!values) { notify("Driver settings unreadable. Using defaults."); return; }
    auto option = [&](NSString* name, int initial, int max) {
        id value = values[name];
        return [value isKindOfClass:NSNumber.class] ? std::clamp([value intValue], 0, max) : initial;
    };
    if ([values[@"name"] isKindOfClass:NSString.class])
    {
        driver[0].name = [values[@"name"] UTF8String];
        if (!driver[0].valid()) driver[0].name = "Racer";
    }
    driver[0].model = option(@"model", 0, 2);
    driver[1].model = option(@"model2", 1, 2);
    driver[0].paint = option(@"paint", 0, 7);
    driver[1].paint = option(@"paint2", 1, 7);
    camera[0] = option(@"camera", 0, 2);
    camera[1] = option(@"camera2", 0, 2);
    music = option(@"music", music, 10);
    effects = option(@"effects", effects, 10);
    automatic = option(@"automatic", 0, 1);
    motion = option(@"motion", 1, 1);
    detail = option(@"detail", 0, 2);
}

std::string lanIP()
{
    ifaddrs* list = nullptr;
    std::string ip = "Use the host's LAN IPv4 address";
    if (getifaddrs(&list) < 0) return ip;
    for (auto* adapter = list; adapter; adapter = adapter->ifa_next)
    {
        if (!adapter->ifa_addr || adapter->ifa_addr->sa_family != AF_INET ||
            !(adapter->ifa_flags & IFF_UP) || strncmp(adapter->ifa_name, "en", 2) != 0) continue;
        char text[INET_ADDRSTRLEN];
        auto* addr = reinterpret_cast<sockaddr_in*>(adapter->ifa_addr);
        if (inet_ntop(AF_INET, &addr->sin_addr, text, sizeof text)) { ip = text; break; }
    }
    freeifaddrs(list);
    return ip;
}
}
