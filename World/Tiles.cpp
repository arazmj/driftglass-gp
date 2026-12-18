#include "District.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace gp::world
{
namespace
{
constexpr double pi = dg::Tau/2;
double column(double lon) { return (lon+180)*Tiles/360; }
double row(double lat) { return (1-std::asinh(std::tan(lat*pi/180))/pi)*Tiles*0.5; }
double latitude(double y) { return std::atan(std::sinh(pi*(1-2*y/Tiles)))*180/pi; }
std::string folded(std::string text)
{
    std::string result;
    for (unsigned char c : text)
    {
        if (std::isalnum(c)) result += char(std::tolower(c));
        else if (!result.empty() && result.back() != ' ') result += ' ';
    }
    if (!result.empty() && result.back() == ' ') result.pop_back();
    return result;
}
using Bytes = std::span<const uint8_t>;
[[noreturn]] void invalid() { throw std::runtime_error("Unreadable map tile. Choose another area or retry."); }

// Read only the protobuf wire types used by MVT 2.1. Every nested length
// is bounded by its parent; paths, tags and coordinates have separate limits.
struct Reader
{
    Bytes rest;
    uint64_t number()
    {
        uint64_t n = 0;
        for (int i = 0; i <= 63; i += 7)
        {
            if (rest.empty()) invalid();
            const uint8_t b = rest[0];
            rest = rest.subspan(1);
            if (i == 63 && b > 1) invalid();
            n |= uint64_t(b&127)<<i;
            if (!(b&128)) return n;
        }
        invalid();
    }
    int64_t delta()
    {
        uint64_t v = number();
        return int64_t(v>>1) ^ -int64_t(v&1);
    }
    Bytes take(size_t n)
    {
        if (n > rest.size()) invalid();
        auto value = rest.first(n);
        rest = rest.subspan(n);
        return value;
    }
    Bytes blob() { return take(number()); }
    std::string text()
    {
        auto value = blob();
        return std::string(reinterpret_cast<const char*>(value.data()),value.size());
    }
    void skip(unsigned wire)
    {
        switch (wire&7)
        {
            case 0: number(); break;
            case 1: take(8); break;
            case 2: blob(); break;
            case 5: take(4); break;
            default: invalid();
        }
    }
    template<class T> double real()
    {
        T v;
        memcpy(&v,take(sizeof v).data(),sizeof v);
        if (!std::isfinite(v)) invalid();
        return v;
    }
    std::string value()
    {
        if (rest.empty()) return {};
        switch (number())
        {
            case 10: return text();
            case 21: return std::to_string(real<float>());
            case 25: return std::to_string(real<double>());
            case 32: case 40: case 56: return std::to_string(int64_t(number()));
            case 48: return std::to_string(delta());
            default: return {};
        }
    }
};

struct Tags
{
    std::vector<std::pair<std::string_view,std::string_view>> items;
    std::string_view get(std::string_view key) const
    {
        for (auto [k,v] : items) if (k == key) return v;
        return {};
    }
    double number(std::string_view key, double fallback = 0) const
    {
        auto value = get(key);
        if (value.empty()) return fallback;
        char* end = nullptr;
        double v = std::strtod(value.data(),&end);
        return end != value.data() && std::isfinite(v) ? v : fallback;
    }
    std::string name() const
    {
        for (auto key : {"name:en","name:latin","name_en","name","ref"})
        {
            auto s = get(key);
            if (!s.empty() && s.size() <= 320)
            {
                auto label = latin(s);
                if (!label.empty()) return label.substr(0,64);
            }
        }
        return {};
    }
};

bool oneOf(std::string_view item, std::initializer_list<std::string_view> choices)
{
    return std::find(choices.begin(),choices.end(),item) != choices.end();
}

double area(const Path& ring)
{
    double result = 0;
    auto last = ring.back();
    for (auto p : ring) { result += last.cross(p).z; last = p; }
    return result*0.5;
}

struct Tile
{
    District& map;
    int x, y;
    double extent = 4096;
    Point project(double u, double v) const
    {
        return {(1-y-v/extent)*map.grid.half,(x+u/extent-1)*map.grid.half,0};
    }

    // Discard the overlap buffer of each tile. Clip linework at a common
    // boundary so crossing a tile edge never joins parallel carriageways.
    bool clip(Point& a, Point& b) const
    {
        for (const auto& [axis,limit] : bounds())
        {
            double u = a.dot(axis)-limit, v = b.dot(axis)-limit;
            if (u > 0 && v > 0) return false;
            if (u > 0) a = a.lerp(b,u/(u-v));
            else if (v > 0) b = a.lerp(b,u/(u-v));
        }
        return (a-b).length() > 0.15;
    }
    std::array<std::pair<Point,double>,4> bounds() const
    {
        const auto nw = project(0,0), se = project(extent,extent);
        return {{{dg::Forward,nw.x},{dg::Forward*(-1),-se.x},{dg::Right,se.y},{dg::Right*(-1),-nw.y}}};
    }
    Path trim(Path ring) const
    {
        for (auto [axis,limit] : bounds())
        {
            if (ring.size() < 3) return {};
            Path next;
            auto a = ring.back();
            for (auto b : ring)
            {
                double u = a.dot(axis)-limit, v = b.dot(axis)-limit;
                if ((u > 0) != (v > 0)) next.push_back(a.lerp(b,u/(u-v)));
                if (v <= 0) next.push_back(b);
                a = b;
            }
            ring = std::move(next);
        }
        return ring;
    }
    std::vector<Path> geometry(Reader data) const
    {
        std::vector<Path> paths;
        int64_t a = 0, b = 0;
        while (!data.rest.empty())
        {
            auto op = data.number(), count = op>>3;
            if (!count || count > 65536) invalid();
            if ((op&7) == 7) continue;
            if ((op&7) != 1 && (op&7) != 2) invalid();
            for (uint64_t i = 0; i < count; ++i)
            {
                if ((op&7) == 1) paths.emplace_back();
                if (paths.empty() || paths.size() > 24000 || paths.back().size() > 65536) invalid();
                const auto dx = data.delta(), dy = data.delta();
                if (dx < -1000000 || dx > 1000000 || dy < -1000000 || dy > 1000000) invalid();
                a += dx; b += dy;
                if (std::abs(a) > 4*extent || std::abs(b) > 4*extent) invalid();
                paths.back().push_back(project(a,b));
            }
        }
        return paths;
    }

    void feature(std::string_view layer, const Tags& tags, unsigned type, Bytes bytes)
    {
        const auto cls = tags.get("class");
        if (type == 2 && (layer == "transportation" || layer == "transportation_name"))
        {
            constexpr std::string_view kinds[]{"minor","tertiary","secondary","primary","trunk","service","motorway"};
            auto it = std::find(std::begin(kinds),std::end(kinds),cls);
            auto bridge = tags.get("brunnel");
            if (it == std::end(kinds) || tags.number("indoor") || bridge == "tunnel") return;
            Kind kind = Kind(it-kinds);
            bool name = layer == "transportation_name";
            bool deck = bridge == "bridge";
            int height = int(std::clamp(tags.number("layer",deck ? 1 : 0),-9.,9.));
            auto access = tags.get("access");
            bool allowed = kind <= Kind::Trunk && height >= 0 && (height == 0 || deck) &&
                           (bridge.empty() || deck) && tags.get("surface") != "unpaved" &&
                           (access.empty() || access == "yes" || access == "1") &&
                           !tags.number("ramp") && !tags.number("expressway") && !tags.number("toll");
            auto title = name ? tags.name() : std::string{};
            if (name && title.empty()) return;
            auto& output = name ? map.names : map.lines;
            const auto direction = tags.number("oneway");
            for (auto& path : geometry({bytes}))
            {
                if (direction < 0) std::reverse(path.begin(),path.end());
                for (size_t i = 1; i < path.size(); ++i)
                {
                    auto a = path[i-1], b = path[i];
                    if (!clip(a,b)) continue;
                    if (output.size() >= 150000) throw std::runtime_error("Dense street network. Select a smaller city area.");
                    output.push_back({a,b,kind,direction != 0,deck,allowed,height,
                                      i == 1 && (a-path[i-1]).length() < 0.1,
                                      i+1 == path.size() && (b-path[i]).length() < 0.1,title});
                }
            }
            return;
        }
        if (type == 1 && (layer == "poi" || layer == "place" || layer == "water_name"))
        {
            if (layer == "poi" && !oneOf(cls,{"museum","attraction","monument","stadium","park","university",
                                               "town_hall","library","theatre","castle","place_of_worship"})) return;
            const auto label = tags.name();
            if (label.empty() || map.labels.size() >= 2000) return;
            auto paths = geometry({bytes});
            if (!paths.empty() && map.grid.contains(paths.front().front()))
                map.labels.push_back({paths.front().front(),label,layer == "water_name" ? 0 : layer == "place" ? 2 : 1});
            return;
        }
        if (type != 3) return;
        Cover cover;
        if (layer == "building" && tags.number("hide_3d") == 0) cover = Cover::Building;
        else if (layer == "water" && cls != "swimming_pool" && tags.get("brunnel") != "tunnel") cover = Cover::Water;
        else if (layer == "landcover" && oneOf(cls,{"wood","grass","wetland","sand","farmland"}))
            cover = cls == "wood" ? Cover::Trees : cls == "sand" ? Cover::Sand : Cover::Lawn;
        else if (layer == "park" || (layer == "landuse" && oneOf(cls,{"pitch","cemetery","playground","recreation_ground"})))
            cover = Cover::Lawn;
        else if (layer == "landuse" && oneOf(cls,{"school","hospital","university","college","stadium"})) cover = Cover::Civic;
        else if (layer == "transportation" && oneOf(cls,{"path","pedestrian"})) cover = Cover::Paving;
        else return;
        double bottom = std::clamp(tags.number("render_min_height"),0.,900.);
        double top = std::clamp(tags.number("render_height",6),bottom+0.5,950.);
        dg::RGB color = 0;
        auto hex = tags.get("colour");
        if (hex.size() == 7 && hex[0]=='#') std::from_chars(hex.data()+1,hex.data()+7,color,16);
        Polygon* outer = nullptr;
        for (auto& path : geometry({bytes}))
        {
            if (path.size() < 3) continue;
            const bool exterior = area(path) > 0;
            if (exterior) outer = nullptr;
            Path ring = trim(std::move(path));
            if (ring.size() < 3 || std::abs(area(ring)) < 0.45) continue;
            if (exterior)
            {
                if (map.polygons.size() >= 100000) throw std::runtime_error("This map is too dense. Try another location.");
                auto lo = ring.front(), hi = lo;
                for (auto p : ring)
                {
                    lo.x = std::min(p.x,lo.x); lo.y = std::min(p.y,lo.y);
                    hi.x = std::max(p.x,hi.x); hi.y = std::max(p.y,hi.y);
                }
                map.polygons.push_back({cover,{},lo,hi,bottom,top,color});
                outer = &map.polygons.back();
            }
            if (outer) outer->rings.push_back(std::move(ring));
        }
    }
    void layer(Reader input)
    {
        std::string name;
        std::vector<Bytes> features;
        std::vector<std::string> keys, values;
        extent = 4096;
        while (!input.rest.empty())
        {
            if (features.size()+values.size()+keys.size() > 150000) invalid();
            auto tag = input.number();
            switch (tag)
            {
                case 10: name = input.text(); break;
                case 18: features.push_back(input.blob()); break;
                case 26: keys.push_back(input.text()); break;
                case 34: values.push_back(Reader{input.blob()}.value()); break;
                case 40: extent = input.number(); break;
                case 120: if (input.number() > 2) invalid(); break;
                default: input.skip(tag);
            }
        }
        if (extent < 256 || extent > 65536 || name.empty()) invalid();
        if (!oneOf(name,{"transportation","transportation_name","building","park","landcover","landuse",
                         "water","water_name","place","poi"})) return;
        Tags props;
        for (auto f : features)
        {
            Reader record{f};
            unsigned type = 0;
            Bytes data;
            props.items.clear();
            while (!record.rest.empty())
            {
                auto tag = record.number();
                switch (tag)
                {
                    case 18:
                    {
                        Reader entries{record.blob()};
                        while (!entries.rest.empty())
                        {
                            auto k = entries.number(), v = entries.number();
                            if (k >= keys.size() || v >= values.size() || props.items.size() >= 512) invalid();
                            props.items.emplace_back(keys[k],values[v]);
                        }
                        break;
                    }
                    case 24: type = unsigned(record.number()); break;
                    case 34: data = record.blob(); break;
                    default: record.skip(tag);
                }
            }
            feature(name,props,type,data);
        }
    }
};
}

Grid::Grid(const Place& p)
{
    if (!std::isfinite(p.lat) || !std::isfinite(p.lon) || std::abs(p.lat)>85 || std::abs(p.lon)>180)
        throw std::runtime_error("Use latitude -85 to 85 and longitude -180 to 180.");
    x = int(std::round(column(p.lon)))-1;
    y = std::clamp(int(std::round(row(p.lat)))-1,0,Tiles-2);
    half = 40075016.68558/Tiles * std::cos(latitude(y+1)*pi/180);
}
Point Grid::project(double lat, double lon) const
{
    return {(y+1-row(lat))*half,std::remainder(column(lon)-x-1,double(Tiles))*half,0};
}
Place Grid::coordinates(Point p) const
{
    return {"Coordinates","",latitude(y+1-p.x/half),std::remainder((x+1+p.y/half)*360/Tiles-180,360.)};
}
std::string Grid::key() const { return std::to_string(x)+"-"+std::to_string(y); }

std::string meters(double distance)
{
    if (distance < 1000) return std::to_string(int(std::round(std::max(0.,distance))))+" m";
    char text[32];
    snprintf(text,sizeof text,"%.2f km",distance/1000);
    return text;
}

std::vector<Place> cities(const fs::path& file)
{
    std::ifstream stream(file);
    std::vector<Place> result;
    std::string row;
    while (std::getline(stream,row))
    {
        Place item;
        std::istringstream line(row);
        if (!std::getline(line,item.city,'\t') || !std::getline(line,item.region,'\t') ||
            !(line >> item.lat >> item.lon) || item.city.empty() || !std::isfinite(item.lat) ||
            !std::isfinite(item.lon) || std::abs(item.lat)>85 || std::abs(item.lon)>180)
            throw std::runtime_error("Invalid offline city index.");
        std::getline(line,item.aliases);
        result.push_back(std::move(item));
    }
    if (result.empty()) throw std::runtime_error("Missing offline city index.");
    return result;
}

std::vector<Place> search(const std::vector<Place>& index, std::string query)
{
    auto pos = query.find_first_not_of(' ');
    if (pos == std::string::npos) return {};
    if (std::isdigit((unsigned char)query[pos]) || query[pos]=='-' || query[pos]=='+' || query[pos]=='.')
    {
        Place place{"Coordinates",""};
        std::istringstream in(query);
        char delim;
        if (!(in>>place.lat>>delim>>place.lon) || delim!=',' || !(in>>std::ws).eof() ||
            std::abs(place.lat)>85 || std::abs(place.lon)>180) return {};
        return {place};
    }
    query = folded(query);
    if (query.empty()) return {};
    std::vector<Place> found, prefixes;
    for (auto& place : index)
    {
        if (std::tolower((unsigned char)place.city[0]) != query.front()) continue;
        const auto city = folded(place.city);
        if (city == query) found.push_back(place);
        else if (query.starts_with(city+" "))
        {
            std::string suffix=" "+folded(place.region+" "+place.aliases)+" ";
            std::istringstream words(query.substr(city.size()+1));
            bool match=true;
            for(std::string word;words>>word;)
                if(suffix.find(" "+word)==std::string::npos) { match=false; break; }
            if (match) found.push_back(place);
        }
        else if (prefixes.size()<8 && city.starts_with(query)) prefixes.push_back(place);
        if (found.size() >= 8) break;
    }
    found.insert(found.end(),prefixes.begin(),prefixes.end());
    if (found.size() > 8) found.resize(8);
    return found;
}

void District::decode(Bytes bytes, int tileX, int tileY)
{
    if (bytes.empty() || bytes.size() > 4000000 || tileX < 0 || tileX > 1 || tileY < 0 || tileY > 1) invalid();
    Tile tile{*this,tileX,tileY};
    Reader data{bytes};
    bool seen = false;
    while (!data.rest.empty())
    {
        auto tag = data.number();
        if (tag == 26) { tile.layer({data.blob()}); seen = true; }
        else data.skip(tag);
    }
    if (!seen) invalid();
}

double District::elevation(Point p) const
{
    if (dem.empty()) return 0;
    double x = std::clamp(127.5+128*p.y/grid.half,0.,254.999);
    double y = std::clamp(127.5-128*p.x/grid.half,0.,254.999);
    int k = int(x)+int(y)*256;
    return std::lerp(std::lerp(dem[k],dem[k+1],x-int(x)),std::lerp(dem[k+256],dem[k+257],x-int(x)),y-int(y));
}

bool Polygon::contains(Point p) const
{
    if (p.x < low.x || p.y < low.y || p.x > high.x || p.y > high.y) return false;
    bool inside = false;
    for (const auto& ring : rings)
    {
        Point a = ring.back();
        for (auto b : ring)
        {
            if ((b.y>p.y) != (a.y>p.y) && p.x < (a.x-b.x)*(p.y-b.y)/(a.y-b.y)+b.x) inside = !inside;
            a = b;
        }
    }
    return inside;
}
}
