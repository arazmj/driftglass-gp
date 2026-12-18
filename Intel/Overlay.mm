#include "Overlay.h"

#import <CoreText/CoreText.h>
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace gp
{
namespace
{
constexpr dg::RGB Ink = 0x070e1f, Card = 0x152039, Ice = 0xf6f9ff, Muted = 0xb2c4db;
constexpr dg::RGB Mint = 0x55f2de, Lime = 0xe1ff53, Orange = 0xff926d;
constexpr float sizes[]{42,108};
constexpr float rowHeight(float size) { return size*1.3f+8; }

unsigned rgba(dg::RGB color, float alpha = 1)
{
    return color | (unsigned(std::clamp(alpha,0.f,1.f)*255+0.5f)<<24);
}

std::string upper(std::string text)
{
    for (auto& c : text) c = char(std::toupper(static_cast<unsigned char>(c)));
    return text;
}
}

std::vector<uint8_t> Overlay::buildAtlas()
{
    std::vector<uint8_t> pixels(atlasSize*atlasSize);
    auto space = CGColorSpaceCreateDeviceGray();
    auto ctx = CGBitmapContextCreate(pixels.data(),atlasSize,atlasSize,8,atlasSize,space,kCGImageAlphaNone);
    CGColorSpaceRelease(space);
    if (!ctx) throw std::runtime_error("Could not prepare the HUD font atlas");
    CGContextSetGrayFillColor(ctx,1,1);
    CGContextSetShouldSmoothFonts(ctx,false);
    CGContextSetShouldAntialias(ctx,true);
    int x = 0, y = 0;
    for (int face = 0; face < 2; ++face)
    {
        const float size = sizes[face];
        auto font = CTFontCreateUIFontForLanguage(kCTFontUIFontEmphasizedSystem,size,nullptr);
        if (!font) { CGContextRelease(ctx); throw std::runtime_error("System font unavailable"); }
        for (UniChar code = 32; code <= 126; ++code)
        {
            CGGlyph glyph = 0;
            CTFontGetGlyphsForCharacters(font,&code,&glyph,1);
            CGSize advance;
            CTFontGetAdvancesForGlyphs(font,kCTFontOrientationHorizontal,&glyph,&advance,1);
            int width = int(std::ceil(advance.width))+14;
            if (x+width > atlasSize) { x = 0; y += int(std::ceil(rowHeight(size))); }
            if (y+rowHeight(size) > atlasSize || !glyph)
            {
                CFRelease(font);
                CGContextRelease(ctx);
                throw std::runtime_error("Incomplete system font atlas");
            }
            CGPoint origin = CGPointMake(x+7,atlasSize-y-size);
            CTFontDrawGlyphs(font,&glyph,&origin,1,ctx);
            glyphs[face][code-32] = {float(x),float(y),float(width),float(advance.width)};
            x += width;
        }
        CFRelease(font);
        x = 0;
        y += int(std::ceil(rowHeight(size)));
    }
    CGContextRelease(ctx);
    return pixels;
}

void Overlay::quad(float2 a, float2 b, float2 c, float2 d, unsigned color, unsigned image, float2 uv, float2 size)
{
    auto corner = [&](float2 p, float u, float v) {
        return gpu::OverlayVertex{float2{(p.x+origin)*2/screenWidth-1,1-p.y*2/h},
                                  uv + float2{u,v}*size,color,image};
    };
    const auto p = corner(a,0,0), q = corner(b,1,0), r = corner(c,1,1), s = corner(d,0,1);
    vertices.insert(vertices.end(),{p,q,r,p,r,s});
}

void Overlay::box(float x, float y, float width, float height, dg::RGB color, float opacity)
{
    quad({x,y},{x+width,y},{x+width,y+height},{x,y+height},rgba(color,opacity));
}

void Overlay::slant(float x, float y, float width, float height, dg::RGB color, float opacity)
{
    const float delta = height*0.17f;
    quad({x+delta,y},{x+width,y},{x+width-delta,y+height},{x,y+height},rgba(color,opacity));
}

void Overlay::line(float2 a, float2 b, float thickness, dg::RGB color, float opacity)
{
    const auto delta = b-a;
    const float length = simd_length(delta);
    if (length < 0.001f) return;
    float2 half = float2{delta.y,-delta.x} * (thickness*0.5f/length);
    quad(a+half,b+half,b-half,a-half,rgba(color,opacity));
}

void Overlay::text(std::string value, float x, float y, float size, dg::RGB color, float limit, float alignment, bool italic)
{
    int face = size >= 38;
    const float base = sizes[face];
    auto glyph = [&](unsigned char c) { return glyphs[face][(c >= 32 && c <= 126 ? c : '?')-32]; };
    float width = 0;
    for (char c : value) width += glyph(c).advance;
    float scale = size/base;
    if (limit > 0 && width*scale > limit) scale = limit/width;
    x -= width*scale*alignment;
    const float top = y-base*scale*0.64f, bottom = top+rowHeight(base)*scale;
    const float skew = italic ? size*0.11f : 0;
    for (char c : value)
    {
        auto g = glyph(c);
        if (c != ' ')
        {
            float l = x-7*scale, r = l+g.width*scale;
            quad({l+skew,top},{r+skew,top},{r-skew,bottom},{l-skew,bottom},rgba(color),1,
                 float2{g.u,g.v}/atlasSize,float2{g.width,rowHeight(base)}/atlasSize);
        }
        x += scale*g.advance;
    }
}

void Overlay::map(const dg::Track& track, float x, float y, float size, const dg::Race* race, int seat)
{
    const auto mid = (track.low+track.high)*0.5, span = track.high-track.low;
    const double scale = size/std::max(span.x,span.y);
    auto project = [&](dg::Point p) { return float2{float(x+(p.y-mid.y)*scale),float(y-(p.x-mid.x)*scale)}; };
    auto prev = project(track.line.front());
    for (size_t i = 10; i <= track.line.size()+10; i+=10)
    {
        const auto next = project(track.line[i%track.line.size()]);
        line(prev,next,3.8,Muted);
        prev = next;
    }
    const auto start = project(track.line.front());
    box(start.x-7,start.y-2,14,4,Ice);
    if (!race) return;
    for (const auto& car : race->cars)
    {
        if (car.retired || car.slot == seat) continue;
        auto p = project(track.frame(car.distance).center);
        box(p.x-4,p.y-4,8,8,dg::Paints[car.driver.paint]);
    }
    const auto& me = race->cars[seat];
    auto p = project(track.frame(me.distance).center);
    box(p.x-8,p.y-8,16,16,Ice);
    box(p.x-5,p.y-5,10,10,dg::Paints[me.driver.paint]);
}

Hit Overlay::hit(float x, float y) const
{
    x *= screenWidth;
    y *= h;
    for (int i = 0; i < int(targets.size()); ++i)
    {
        auto row = targets[i];
        if (x < row.x || y < row.y || x > row.x+row.w || y > row.y+row.h) continue;
        return {i,row.adjustable && x-row.x > row.w*0.41 && x-row.x < row.w*0.56 ? -1 : 0};
    }
    return {};
}

void Overlay::menu(const Game& game)
{
    using B = Button;
    const auto page = game.page;
    const bool results = page == Page::Results;
    const bool guide = page == Page::Guide;
    const bool paused = page == Page::Pause;
    const bool home = page == Page::Home;
    const float top = (h-810)/2;
    float x = 62, y = top + 188, width = 510;
    auto wordmark = [&](float left, float height, float length) {
        const float bottom = height+length*128/1310;
        quad({left,height},{left+length,height},{left+length,bottom},{left,bottom},rgba(Ice),2);
    };
    if (guide || paused || results)
    {
        box(0,0,w,h,Ink,paused ? 0.73 : 0.92);
        wordmark(68,top+45,242);
    }
    if (guide)
    {
        text("DRIVING GUIDE",67,top+126,48,Ice,0,0,true);
        const char* rows[][4] = {
            {"CONTROL","DRIVER 1","DRIVER 2","GAMEPAD"},
            {"Steer","A / D","Left / Right","Left stick"},
            {"Accelerate / brake","W / S","Up / Down","RT / LT"},
            {"Drift","Space","Comma","A"}, {"Boost","Shift","Period","X"},
            {"Change camera","C","M","Y"}, {"Recover","R","Slash","B"},
            {"Pause","Esc or P","Esc or P","Menu"}
        };
        for (int i = 0; i < 8; ++i)
        {
            float lineY = top+191+i*47;
            if (i%2) box(64,lineY-23,w-128,46,Card);
            for (int j = 0; j < 4; ++j) text(rows[i][j],85+j*(w-128)/4,lineY,20,i ? Ice : Mint);
        }
        text("Steer and hold drift for half a second. Release to launch out of the corner.",68,top+591,21,Lime);
        text("Draft behind rivals or hit cyan pads to charge boost. Enter skips the intro.",68,top+633,19,Ice);
        text("LAN races keep running while the race menu is open.",68,top+680,18,Muted);
        x = w-366; y = top+658; width = 302;
    }
    else if (results)
    {
        const auto& race = *game.race();
        auto order = race.standings();
        const bool record = game.mode == dg::Mode::Trial && game.ghost.improved;
        text(record ? "NEW RECORD" : "FINISH",68,top+133,65,Lime,0,0,true);
        text(upper(dg::CourseNames[race.track.id]),w-69,top+118,34,Ice,429,1,true);
        text("POS     DRIVER",82,top+201,17,Mint);
        text("BEST LAP",483,top+201,17,Mint);
        text("RACE TIME",698,top+201,17,Mint);
        int rank = 0;
        for (int id : order)
        {
            const auto& car = race.cars[id];
            const bool player = id == game.seat() || (game.mode == dg::Mode::Split && !car.bot);
            const auto fg = player ? Ink : Ice;
            const float cy = top+250+60*rank;
            box(67,cy-26,803,52,player ? Lime : Card,0.98);
            text("0"+std::to_string(++rank),82,cy,23,fg);
            box(146,cy-11,20,22,dg::Paints[car.driver.paint]);
            text(car.driver.name,193,cy,22,fg,240);
            text(timecode(car.best ? car.best : -1),483,cy,20,fg);
            const auto gap = std::max(1L,std::lround(race.track.length*race.setup.laps-car.distance));
            const auto remaining = car.retired || race.grace == 0 ? "DNF" : "+"+std::to_string(gap)+" m";
            text(car.finish ? timecode(car.finish) : remaining,698,cy,20,fg);
        }
        if (game.mode == dg::Mode::Trial)
        {
            text("PERSONAL BEST",72,top+380,21,Muted);
            text(timecode(game.ghost.best),69,top+449,66,Mint,0,0,true);
            text("Your quickest lap becomes the ghost for your next run.",72,top+537,21,Ice);
        }
        text("FIRST ACROSS THE LINE",963,top+213,17,Muted);
        text(upper(race.cars[order.front()].driver.name),960,top+267,46,Mint,390,0,true);
        x = 957; y = top+345; width = 410;
    }
    else if (paused)
    {
        const bool network = game.mode == dg::Mode::Lan;
        text(network ? "RACE MENU" : "PAUSED",66,top+193,67,Ice,0,0,true);
        text(network ? "The other drivers are still racing." : "The clock is stopped.",68,top+262,22,Mint);
        y = top+324;
    }
    else
    {
        box(0,0,588,h,Ink,0.935);
        for (int j = 0; j < 52; ++j) box(588+4*j,0,4,h,Ink,0.935f*(52-j)/52);
        for (int i = 0; i < 3; ++i) slant(65+i*12,top+45,10,18,Lime);
        text(home ? "GRAND PRIX   /   MOTORSPORT" : "DRIFTGLASS   /   GP",119,top+54,15,Muted);
        if (home) wordmark(64,top+95,506);
        else
        {
            const char* title = page == Page::Garage ? "GARAGE" : page == Page::Network ? "LAN MULTIPLAYER" :
                page == Page::Connecting ? "CONNECTING" : page == Page::Lobby ? "PADDOCK" :
                page == Page::Settings ? "SETTINGS" : caption(static_cast<B>(game.mode));
            text(upper(title),65,top+122,53,Ice,504,0,true);
        }
        if (page == Page::Network || page == Page::Connecting)
        {
            text(page == Page::Connecting ? "Joining "+game.address : "DIRECT IPv4   /   2 TO 8 DRIVERS   /   UDP 28472",
                 68,top+550,19,Mint,496);
            text("Use the same version on a trusted local network.",68,top+602,19,Ice,495);
            text("Allow local network access, then retry if prompted.",68,top+641,18,Muted,493);
        }
        if (page == Page::Lobby)
        {
            text(game.lan.hosting ? "HOST   /   "+game.localIP : "CONNECTED   /   "+game.address,67,top+547,22,Mint,486);
            text(game.lan.hosting ? "Share your LAN address with the other drivers." : "Waiting for the host to start.",
                 67,top+603,19,Ice,490);
            float left = w-662;
            box(left,top+80,600,596,Ink,0.9);
            text("STARTING GRID",left+33,top+133,34,Lime,0,0,true);
            for (int i = 0; i < int(game.lan.roster.size()); ++i)
            {
                const auto& person = game.lan.roster[i];
                float cy = top+205+50*i;
                box(left+27,cy-21,544,43,Card);
                box(left+44,cy-11,22,22,dg::Paints[person.paint]);
                text(person.name,left+87,cy,21,Ice,209);
                text(dg::ModelNames[person.model],left+327,cy,19,Muted);
                if (!i || i == game.lan.seat) text(i ? "YOU" : "HOST",left+544,cy,16,Mint,0,1);
            }
            text(upper(dg::CourseNames[game.options.course])+"  /  "+upper(dg::WeatherNames[game.options.weather])+
                 "  /  "+std::to_string(game.options.laps)+" LAPS",left+34,top+631,18,Mint,535);
        }
        else
        {
            const auto& car = game.previewDriver();
            const auto paint = dg::Paints[car.paint];
            slant(w-395,top+671,331,52,Ink,0.93);
            slant(w-395,top+671,16,52,paint);
            text(upper(dg::ModelNames[car.model])+"   /   "+upper(dg::PaintNames[car.paint]),w-222,top+697,19,paint,266,0.5);
            if (page == Page::Setup)
            {
                box(w-648,top+43,586,160,Ink,0.9);
                map(game.track(),w-546,top+123,121,nullptr,0);
                text(upper(dg::CourseNames[game.options.course]),w-430,top+87,30,Ice,329,0,true);
                text(std::to_string(int(game.track().length))+" M    /    6 SECTORS",w-427,top+132,17,Mint);
                double best = game.records[game.options.course];
                text("BEST LAP   "+timecode(best ? best : -1),w-427,top+168,16,Muted);
            }
            else
            {
                slant(w-349,top+42,286,44,Ink,0.89);
                text(upper(game.driver[0].name),w-206,top+64,19,Lime,239,0.5);
            }
        }
        if (page == Page::Garage)
        {
            for (int i = 0; i < 8; ++i)
            {
                if (game.driver[0].paint == i) slant(60+i*64,top+476,68,55,Ice);
                slant(65+i*64,top+481,58,45,dg::Paints[i]);
            }
            text("TOP SPEED",68,top+590,17,Muted);
            text("HANDLING",341,top+590,17,Muted);
            int model = game.driver[0].model;
            text(std::to_string(int(std::round(3.6*dg::TopSpeed[model])))+" KM/H",68,top+635,33,Ice,210,0,true);
            text(std::array{"NEUTRAL","STABLE","NIMBLE"}[model],341,top+635,33,Ice,212,0,true);
        }
        if (home)
        {
            constexpr const char* hints[]{"Race seven rivals across six timing sectors.","Beat your personal best and race your ghost.",
                "Two local drivers. Six computer rivals.","Host a private race or join by IP address.",
                "Choose your car, paint and callsign.","Adjust graphics, driving assists and audio.",
                "Keyboard, gamepad and race techniques.","Close Driftglass GP."};
            text(hints[game.cursor],67,top+722,18,Muted,511);
        }
        if (page == Page::Setup) text("Hold a drift for half a second, then release for boost.",67,top+722,18,Muted,509);
        if (page == Page::Settings && game.rows[game.cursor] == B::Detail)
            text(std::array{"Scales the scene to suit your display and GPU.","Full resolution. Higher GPU load.",
                            "Lighter on older GPUs. Text stays sharp."}[game.detail],67,top+722,18,Muted,509);
    }
    for (int i = 0; i < int(game.rows.size()); ++i)
    {
        Button action = game.rows[i];
        bool active = i == game.cursor;
        auto val = game.value(action);
        const bool adjustable = !val.empty() && action != B::Name && action != B::IP;
        targets.push_back({x,y,width,54,adjustable});
        auto fg = active ? Ink : Ice;
        box(x,y,width,54,active ? Lime : Card,active ? 1 : 0.95);
        if (active) box(x-10,y,5,54,Lime);
        std::string title = paused && action == B::Restart ? "Restart race" :
                            page == Page::Connecting ? "Cancel" : caption(action);
        if (home) text("0"+std::to_string(i+1),x+22,y+27,16,active ? Ink : Muted);
        text(upper(title),x+(home ? 73 : 22),y+27,22,fg,val.empty() ? width-139 : 183);
        if (adjustable)
        {
            text("<",x+width*0.47f,y+27,21,fg);
            text(">",x+width-34,y+27,21,fg);
        }
        if (!val.empty()) text(val,x+width*0.708f,y+27,20,active ? Ink : Mint,201,0.5);
        else if (active) text(">>",x+width-31,y+27,18,fg,0,0.5);
        y += 63;
    }
    box(0,h-54,w,54,Ink,0.98);
    text(game.editing() ? "TYPE   EDIT      /      RETURN   APPLY      /      ESC   CANCEL      /      BACKSPACE   DELETE" :
         "ARROWS   NAVIGATE      /      RETURN   SELECT      /      ESC   BACK      /      F11   FULLSCREEN",
         64,h-26,15,Mint,w-380);
    text("INTEL MAC    /    METAL",w-63,h-26,14,Muted,231,1);
}

void Overlay::hud(const Game& game, int player, const std::vector<dg::Car>& cars, const gpu::Frame& frame)
{
    const auto& race = *game.race();
    const auto& car = cars[game.seat(player)];
    const auto accent = player ? Mint : Lime;
    if (game.motion && game.options.weather == 1)
    {
        for (int i = 0; i < int(w*0.18f); ++i)
        {
            const auto phase = std::fmod(i*0.618,1.0);
            float x = std::fmod(i*658.36-game.time*56+w*std::ceil(game.time),double(w));
            float y = std::fmod(game.time*(0.84+phase*1.19)+i*0.423,1.0)*(h+44)-22;
            line({x,y},{x-1.6f+(x-w*0.5f)*frame.speed*0.0003f,y+float(8+phase*21)},0.91,Ice,0.13);
        }
    }
    if (game.page == Page::Replay)
    {
        box(0,0,w,58,Ink); box(0,h-68,w,68,Ink);
        text("REPLAY   /   "+upper(cars[game.follow].driver.name),40,29,22,Lime);
        std::string status = game.replayPaused ? "PAUSED" : game.playbackRate == 1 ? "1x" : "0.5x";
        text(status+"     "+timecode(game.playhead),w-38,29,20,Ice,0,1);
        box(0,h-72,w*game.playhead/game.tape.duration(),4,Mint);
        text("SPACE   PAUSE       LEFT / RIGHT   SEEK       UP / DOWN   DRIVER       C   SPEED       ESC   RESULTS",
             w/2,h-35,17,Ice,w-94,0.5);
        return;
    }
    if (race.intro > 0 || game.lan.phase == dg::Phase::Staging)
    {
        box(0,0,w,66,Ink); box(0,h-74,w,74,Ink);
        text(upper(dg::CourseNames[race.track.id]),41,33,26,Ice,w-81,0,true);
        text(upper(dg::WeatherNames[race.setup.weather]),41,h-38,18,Mint);
        text(game.skipIntro || game.lan.phase == dg::Phase::Staging ? "WAITING FOR THE GRID" : "RETURN / A    SKIP INTRO",
             w-41,h-38,18,Ice,309,1);
        return;
    }
    if (race.mode == dg::Mode::Lan)
    {
        std::vector<float2> used;
        for (const auto& other : cars)
        {
            if (other.slot == car.slot || other.retired) continue;
            const auto p = race.track.frame(other.distance).at(0,other.offset,2.19);
            const auto clip = frame.projection * float4{float(p.x),float(p.y),float(p.z),1};
            if (clip.w < 1 || clip.w > 53) continue;
            float x = (1+clip.x/clip.w)*w*0.5f, y = (1-clip.y/clip.w)*h*0.5f-15;
            while (std::any_of(used.begin(),used.end(),[=](float2 pos) {
                return std::abs(pos.x-x)<141 && std::abs(pos.y-y)<31;
            })) y -= 32;
            if (x < 72 || x > w-72 || y < 180 || y > h-132) continue;
            used.push_back(float2{x,y});
            box(x-67,y-13,134,26,Ink,0.91);
            box(x-67,y-13,5,26,dg::Paints[other.driver.paint]);
            text(other.driver.name,x+3,y,15,Ice,115,0.5);
        }
    }
    const auto order = race.standings();
    int rank = 1+int(std::find(order.begin(),order.end(),car.slot)-order.begin());
    const bool trial = race.mode == dg::Mode::Trial;
    slant(25,25,147,61,accent);
    text(trial ? "TRIAL" : std::to_string(rank)+" / "+std::to_string(order.size()),98,55,32,Ink,116,0.5,true);
    slant(170,25,161,61,Ink,0.92);
    text("LAP  "+std::to_string(std::min(race.setup.laps,car.lapsDone()+1))+" / "+std::to_string(race.setup.laps),
         250,55,21,Ice,132,0.5);
    auto tag = [&](float x, float y, float span, std::string label, dg::RGB tint) {
        slant(x,y,span,41,Ink,0.91);
        slant(x,y,11,41,tint);
        text(label,x+span/2+2,y+21,18,tint,span-28,0.5);
    };
    tag(25,93,205,timecode(std::max(0.0,race.clock-car.lapStart)),Ice);
    if (trial) tag(25,141,246,"BEST    "+timecode(game.ghost.best ? game.ghost.best : -1),Mint);
    const float diameter = game.split() ? 95 : 130;
    const float mx = w-55-diameter/2;
    box(w-diameter-82,25,diameter+56,diameter+66,Ink,0.86);
    map(race.track,mx,44+diameter/2,diameter,&race,car.slot);
    text("SECTOR  "+std::to_string((car.nextGate-1)%6+1)+" / 6",mx,diameter+70,14,Muted,117,0.5);
    slant(w-288,h-154,260,125,Ink,0.92);
    char kmh[16];
    snprintf(kmh,sizeof kmh,"%03d",int(std::round(car.speed*3.6)));
    text(kmh,w-247,h-107,64,Ice,138,0,true);
    text("KM/H",w-107,h-93,16,Muted);
    text("BOOST",w-257,h-59,15,car.boosting ? Mint : accent);
    for (int i = 0; i < 10; ++i)
        slant(w-192+14*i,h-67,13,16,car.boost*10 > i ? (car.boosting ? Mint : accent) : 0x37475f);
    tag(26,h-79,game.split() ? 94 : 260,game.split() ? "P"+std::to_string(player+1) :
        upper(dg::CourseNames[race.track.id]),accent);
    if (race.clock < 0.75)
    {
        bool go = race.clock >= 0;
        slant(w/2-81,220,162,105,go ? accent : Ink,0.94);
        text(go ? "GO" : std::to_string(std::min(3,int(std::ceil(-race.clock)))),w/2,271,76,go ? Ink : Ice,124,0.5,true);
        if (!go) tag(w/2-222,341,444,player ? "ARROWS   /   , DRIFT   /   . BOOST" : "WASD   /   SPACE DRIFT   /   SHIFT BOOST",Ice);
        return;
    }
    std::string hint;
    if (car.finish) hint = "FINISH    "+timecode(car.finish);
    else if (car.impact > 0) hint = "RAIL HIT";
    else if (car.drift > 0.1) hint = car.drift >= 0.48 ? "DRIFT   /   RELEASE" : "DRIFT";
    else if (car.flash > 0) hint = "CHARGE PAD";
    else if (car.boosting) hint = "OVERDRIVE";
    else if (car.drafting) hint = "SLIPSTREAM";
    else if (car.lastLap > 0 && race.clock-car.lapStart < 2.3) hint = "LAP    "+timecode(car.lastLap);
    if (!hint.empty()) tag(w/2-120,154,240,hint,car.impact > 0 ? Orange : car.boosting ? Mint : Ice);
    if (race.grace >= 0) tag(w/2-96,100,192,"FINISH    "+std::to_string(int(std::ceil(race.grace)))+" S",Orange);
}

void Overlay::draw(const Game& game, int width, int height, const std::vector<dg::Car>& cars,
                   const gpu::Frame views[2])
{
    vertices.clear();
    targets.clear();
    float scale = std::min(width/1440.f,height/810.f);
    screenWidth = width/scale;
    h = height/scale;
    origin = 0;
    w = screenWidth;
    if (game.driving())
    {
        if (game.split()) w *= 0.5;
        hud(game,0,cars,views[0]);
        if (game.split())
        {
            origin = w;
            hud(game,1,cars,views[1]);
            box(-2,0,4,h,Ink);
            origin = 0;
            w = screenWidth;
        }
    }
    else menu(game);
    if (game.noticeTime > 0)
    {
        slant(w/2-329,12,658,44,Ink,0.97);
        text(game.notice,w/2,34,18,Orange,604,0.5);
    }
}
}
