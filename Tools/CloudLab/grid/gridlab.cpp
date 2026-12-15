// GridLab: the prototype of the new clouds (docs/CLOUDS.md), outside Unreal.
//
// Runs a set of compute passes from one HLSL file on the weather model's maps:
//   Fill   writes the clouds into nested 3D grids round the camera
//   Near*  store how far every place is from the nearest cloud
//   Light  stores how much sunlight and sky reaches every cell
//   March  traces the view rays through them
// or, with old=1, a single marching pass (CloudLab's lab.hlsl with the game's shaders), so that both
// are drawn, timed and measured in the same way. Writes the frames one after another as RGB8.
//
// maps=1 (with old=1) first makes the map of the clouds' tops round the camera, for above.hlsl's rays from high up.
//
//   gridlab.exe <shader.hlsl> <noise folder> <data folder> out=frames.rgb [name=value ...]
// gridlab.py is the way to run this.
#define NOMINMAX
#include <d3d11.h>
#include <d3dcompiler.h>
#include <windows.h>

#include "Astro/Time.h"
#include "Weather/Climate.h"
#include "Weather/WeatherModel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace {

std::map<std::string, double> options = {
    {"old", 0}, {"maps", 0}, {"width", 960}, {"height", 540}, {"frames", 1}, {"warmup", 4}, {"repeat", 1}, {"fov", 60}, {"lat", 28.6}, {"lon", -80.6}, {"alt", 30}, {"bearing", 90},
    {"pitch", 5}, {"radius", 1274.2}, {"hours", 0}, {"sunel", -999}, {"sunaz", 200}, {"exposure", 1.0},
    {"low", -1}, {"depth", -1}, {"mid", -1}, {"high", -1}, {"base", -1},
    // a frame's movement: metres forward, right and up, degrees of yaw
    {"movef", 0}, {"mover", 0}, {"moveu", 0}, {"yaw", 0},
    // the old marcher
    {"samples", 192}, {"emptystep", 2}, {"distmax", 20}, {"trace", 100}, {"lightsamples", 5}, {"lightkm", 5}, {"stop", 0.01},
    {"extinction", 0.05}, {"ms", 0.75}, {"msocc", 0.22}, {"msecc", 0.5}, {"pixel", 0.0021}, {"detailtile", 1}, {"detail", 0.35}, {"ao", 0},
    {"u0", 0}, {"u1", 0}, {"u2", 0}, {"u3", 0},
    // the grids
    {"mapw", 1024}, {"nx", 256}, {"nz", 96}, {"levels", 4}, {"cell", 0.1}, {"ratio", 2.5}, {"top", 11.5},
    {"k0", 0}, {"k1", 0}, {"k2", 0}, {"k3", 0}, {"k4", 0}, {"k5", 0}, {"k6", 0}, {"k7", 0}, {"k8", 0}, {"k9", 0}, {"k10", 0}, {"k11", 0}};

double opt(const char* name) { return options.at(name); }

[[noreturn]] void fail(const std::string& what) {
    std::fprintf(stderr, "error: %s\n", what.c_str());
    std::exit(1);
}
void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) fail(std::string(what) + " failed");
}
std::string readText(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) fail("cannot read " + path);
    return {std::istreambuf_iterator<char>(f), {}};
}

struct Constants {
    float camera[4], forward[4], right[4], up[4], sun[4], march[4], light[4], cloud[4], noise[4], wind[4], target[4], user[4], cyclone[4];  // as cloudlab.cpp
    float at[4], toSun[4];  // the clouds' own: the camera (km; its height), the Sun
    float grid[4];          // cells a side, cells up, levels, finest cell (km)
    float grid2[4];         // ratio between levels, top (km), planet's radius (km), slots
    float east[6][4], north[6][4], zenith[6][4];  // each level's frame; w: the box's middle, its cells (km)
    float box[6][4];                              // its slot
    float toBody[3][4];
    float pass[4];          // the level being made
    float knobs[3][4];
    int piece[4], ceiling[4];  // above.hlsl: the tile being made, and the ceilings' size
};
static_assert(sizeof(Constants) % 16 == 0);

void set(float* out, double x, double y, double z, double w) {
    out[0] = static_cast<float>(x), out[1] = static_cast<float>(y), out[2] = static_cast<float>(z), out[3] = static_cast<float>(w);
}
struct V {
    double x, y, z;
    V operator+(V o) const { return {x + o.x, y + o.y, z + o.z}; }
    V operator*(double s) const { return {x * s, y * s, z * s}; }
};
double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) return 1;
    const std::string noiseDir = argv[2], dataDir = argv[3];
    std::string output = "frames.rgb", rawMaps[2];  // rawMaps: weather maps made elsewhere, RGBA8, mapw x mapw / 2
    for (int i = 4; i < argc; ++i) {
        const std::string a = argv[i];
        const size_t eq = a.find('=');
        const std::string key = a.substr(0, eq), value = a.substr(eq + 1);
        if (key == "out") output = value;
        else if (key == "mapa" || key == "mapb") rawMaps[key == "mapb"] = value;
        else if (options.count(key)) options[key] = std::atof(value.c_str());
        else fail("unknown option " + key);
    }
    const bool old = opt("old") > 0.5;

    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "D3D11 device");
    const std::string source = readText(argv[1]);
    auto compile = [&](const char* entry) {
        // Compiling takes many seconds: what is compiled is kept under the source's hash.
        uint64_t hash = 14695981039346656037ull;
        for (const char c : source + entry) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
        char name[32];
        std::snprintf(name, sizeof(name), "/%016llx.cso", static_cast<unsigned long long>(hash));
        const std::string kept = noiseDir + "/grid/shaders" + name;
        ID3DBlob *code = nullptr, *errors = nullptr;
        if (std::ifstream(kept)) {
            const std::string data = readText(kept);
            check(D3DCreateBlob(data.size(), &code), "blob");
            std::memcpy(code->GetBufferPointer(), data.data(), data.size());
        } else {
            const HRESULT hr = D3DCompile(source.data(), source.size(), argv[1], nullptr, nullptr, entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL2, 0, &code, &errors);
            if (FAILED(hr)) fail(errors ? static_cast<const char*>(errors->GetBufferPointer()) : "compile");
            std::ofstream(kept, std::ios::binary).write(static_cast<const char*>(code->GetBufferPointer()), static_cast<std::streamsize>(code->GetBufferSize()));
        }
        ID3D11ComputeShader* shader = nullptr;
        check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "compute shader");
        return shader;
    };

    auto volume = [&](const std::string& path) -> ID3D11ShaderResourceView* {
        if (!std::ifstream(path)) return nullptr;
        const std::string data = readText(path);
        const UINT n = static_cast<UINT>(std::lround(std::cbrt(static_cast<double>(data.size()) / 4.0)));
        D3D11_TEXTURE3D_DESC desc{n, n, n, 0, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0,
            D3D11_RESOURCE_MISC_GENERATE_MIPS};
        ID3D11Texture3D* texture = nullptr;
        check(device->CreateTexture3D(&desc, nullptr, &texture), "3D texture");
        context->UpdateSubresource(texture, 0, nullptr, data.data(), n * 4, n * n * 4);
        ID3D11ShaderResourceView* view = nullptr;
        check(device->CreateShaderResourceView(texture, nullptr, &view), "3D view");
        context->GenerateMips(view);
        return view;
    };
    auto map = [&](const std::vector<uint8_t>& data, UINT w, UINT h) {
        D3D11_TEXTURE2D_DESC desc{w, h, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
        D3D11_SUBRESOURCE_DATA initial{data.data(), w * 4, 0};
        ID3D11Texture2D* texture = nullptr;
        check(device->CreateTexture2D(&desc, &initial, &texture), "2D texture");
        ID3D11ShaderResourceView* view = nullptr;
        check(device->CreateShaderResourceView(texture, nullptr, &view), "2D view");
        return view;
    };

    // The weather where the game starts (2026-12-01 15:00 UT), plus some hours.
    auto climate = std::make_shared<weather::ClimateGrid>();
    if (!climate->Load(dataDir + "/Weather/earth_climate.bin")) fail("no climate grid");
    const weather::WeatherModel model(climate);
    astro::CalendarDate date{};
    date.year = 2026, date.month = 12, date.day = 1, date.hour = 15;
    const double ut = astro::ClockSeconds(astro::SecondsSinceJ2000FromCalendar(date)) + 3600.0 * opt("hours");
    std::vector<uint8_t> mapA, mapB;
    const int mapW = static_cast<int>(opt("mapw")), mapH = mapW / 2;
    if (rawMaps[0].empty()) model.BuildMaps(ut, mapW, mapH, mapA, mapB);
    else
        for (int i = 0; i < 2; ++i) {
            const std::string data = readText(rawMaps[i]);
            (i ? mapB : mapA).assign(data.begin(), data.end());
        }
    if (mapA.size() != static_cast<size_t>(mapW) * mapH * 4 || mapB.size() != mapA.size()) fail("the maps are of another size");
    const std::pair<const char*, int> channels[] = {{"low", 0}, {"depth", 1}, {"mid", 2}, {"high", 3}};
    for (size_t i = 0; i < mapA.size(); i += 4) {
        for (const auto& [name, channel] : channels)
            if (opt(name) >= 0.0) mapA[i + static_cast<size_t>(channel)] = static_cast<uint8_t>(std::lround(opt(name) * 255.0));
        if (opt("base") >= 0.0) mapB[i + 3] = static_cast<uint8_t>(std::lround(opt("base") / 4.0 * 255.0));
    }

    const D3D11_SAMPLER_DESC wrap{D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, 0, 1,
        D3D11_COMPARISON_NEVER, {0, 0, 0, 0}, 0, D3D11_FLOAT32_MAX};
    D3D11_SAMPLER_DESC latLon = wrap, clamp = wrap;
    latLon.AddressV = clamp.AddressU = clamp.AddressV = clamp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    ID3D11SamplerState* samplers[3] = {};
    device->CreateSamplerState(&wrap, &samplers[0]);
    device->CreateSamplerState(&latLon, &samplers[1]);
    device->CreateSamplerState(&clamp, &samplers[2]);
    ID3D11ShaderResourceView* views[6] = {volume(noiseDir + "/shape.raw"), volume(noiseDir + "/detail.raw"), map(mapA, mapW, mapH), map(mapB, mapW, mapH),
        volume(noiseDir + "/patterns.raw"), volume(noiseDir + "/billows.raw")};
    // The high clouds' feathers (Tools/Content/make_cloud_feathers.py), with their mips.
    ID3D11ShaderResourceView* feathers = nullptr;
    if (const std::string data = std::ifstream(noiseDir + "/feathers.raw") ? readText(noiseDir + "/feathers.raw") : ""; !data.empty()) {
        UINT n = 1, mips = 1;
        for (size_t all = 4; all < data.size(); ++mips) n *= 2, all += size_t{4} * n * n;
        D3D11_TEXTURE2D_DESC desc{n, n, mips, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
        std::vector<D3D11_SUBRESOURCE_DATA> initial;
        const char* at = data.data();
        for (UINT size = n; size > 0; size /= 2) initial.push_back({at, size * 4, 0}), at += size_t{4} * size * size;
        ID3D11Texture2D* texture = nullptr;
        check(device->CreateTexture2D(&desc, initial.data(), &texture), "feathers");
        check(device->CreateShaderResourceView(texture, nullptr, &feathers), "feathers' view");
    }

    // The grids: every level in one texture, side by side along y.
    struct Grid {
        ID3D11Texture3D* texture = nullptr;
        ID3D11ShaderResourceView* read = nullptr;
        ID3D11UnorderedAccessView* write = nullptr;
        UINT w = 0, h = 0, d = 0;
    };
    auto makeGrid = [&](UINT w, UINT h, UINT d, DXGI_FORMAT format) {
        Grid g{nullptr, nullptr, nullptr, w, h, d};
        D3D11_TEXTURE3D_DESC desc{w, h, d, 1, format, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
        check(device->CreateTexture3D(&desc, nullptr, &g.texture), "grid");
        check(device->CreateShaderResourceView(g.texture, nullptr, &g.read), "grid view");
        check(device->CreateUnorderedAccessView(g.texture, nullptr, &g.write), "grid write");
        return g;
    };
    const UINT nx = static_cast<UINT>(opt("nx")), nz = static_cast<UINT>(opt("nz")), levels = static_cast<UINT>(opt("levels"));
    Grid clouds, light, gaps[3];  // gaps: of the level at work (two in turn), and of all
    if (!old) {
        clouds = makeGrid(nx, nx * levels, nz, DXGI_FORMAT_R16G16_FLOAT);
        light = makeGrid(nx / 2, nx / 2 * levels, nz / 2, DXGI_FORMAT_R16G16_FLOAT);
        for (int i = 0; i < 3; ++i) gaps[i] = makeGrid(nx / 2, i == 2 ? nx / 2 * levels : nx / 2, nz / 2, DXGI_FORMAT_R16_FLOAT);
    }

    const UINT width = static_cast<UINT>(opt("width")), height = static_cast<UINT>(opt("height"));
    D3D11_TEXTURE2D_DESC targetDesc{width, height, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0};
    ID3D11Texture2D *target = nullptr, *staging = nullptr;
    check(device->CreateTexture2D(&targetDesc, nullptr, &target), "target");
    ID3D11UnorderedAccessView* uav = nullptr;
    check(device->CreateUnorderedAccessView(target, nullptr, &uav), "target view");
    targetDesc.BindFlags = 0, targetDesc.Usage = D3D11_USAGE_STAGING, targetDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(device->CreateTexture2D(&targetDesc, nullptr, &staging), "staging");
    D3D11_BUFFER_DESC bufferDesc{sizeof(Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    ID3D11Buffer* buffer = nullptr;
    check(device->CreateBuffer(&bufferDesc, nullptr, &buffer), "constants");

    const double rad = 0.017453292519943295, planet = opt("radius");
    auto frameAt = [](V radial, V& east, V& north) {
        const double h = std::hypot(radial.x, radial.y);
        east = {-radial.y / h, radial.x / h, 0.0};
        north = {-radial.z * east.y, radial.z * east.x, radial.x * east.y - radial.y * east.x};
    };
    const double lat = opt("lat") * rad, lon = opt("lon") * rad;
    const V zenith{std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
    V east, north;
    frameAt(zenith, east, north);
    auto local = [&](double azimuth, double elevation) {
        return (north * std::cos(azimuth * rad) + east * std::sin(azimuth * rad)) * std::cos(elevation * rad) + zenith * std::sin(elevation * rad);
    };
    double sunLat = 0.0, sunLon = 0.0;
    weather::WeatherModel::Subsolar(ut, sunLat, sunLon);
    V sun{std::cos(sunLat * rad) * std::cos(sunLon * rad), std::cos(sunLat * rad) * std::sin(sunLon * rad), std::sin(sunLat * rad)};
    if (opt("sunel") > -900) sun = local(opt("sunaz"), opt("sunel"));
    const weather::WeatherSample here = model.Sample(opt("lat"), opt("lon"), ut);
    const V wind = east * here.windEast + north * here.windNorth;

    Constants c{};
    set(c.sun, sun.x, sun.y, sun.z, opt("exposure"));
    set(c.march, opt("samples"), opt("emptystep"), opt("distmax"), opt("trace"));
    set(c.light, opt("lightsamples"), opt("lightkm"), opt("stop"), opt("ao"));
    set(c.cloud, opt("extinction"), opt("ms"), opt("msocc"), opt("msecc"));
    set(c.noise, opt("pixel"), opt("detailtile"), opt("detail"), 100.0);
    set(c.wind, wind.x, wind.y, wind.z, planet);
    set(c.user, opt("u0"), opt("u1"), opt("u2"), opt("u3"));
    set(c.cyclone, zenith.x * -1.0, zenith.y * -1.0, zenith.z * -1.0, 0.0);  // none near
    for (int l = 0; l < 6; ++l) {  // here all levels share the tangent plane where the camera started
        set(c.east[l], east.x, east.y, east.z, 0);
        set(c.north[l], north.x, north.y, north.z, 0);
        set(c.zenith[l], zenith.x, zenith.y, zenith.z, opt("cell") * std::pow(opt("ratio"), l));
        set(c.box[l], l, 0, 0, 0);
        if (l < 3) set(c.toBody[l], l == 0, l == 1, l == 2, 0);
    }
    set(c.toSun, sun.x, sun.y, sun.z, 0);
    set(c.grid, nx, nz, levels, opt("cell"));
    set(c.grid2, opt("ratio"), opt("top"), planet, levels);
    for (int i = 0; i < 12; ++i) c.knobs[i / 4][i % 4] = static_cast<float>(opt(("k" + std::to_string(i)).c_str()));
    auto aim = [&](int frame) {
        const double yaw = opt("bearing") + frame * opt("yaw");
        const V f = local(yaw, opt("pitch")), u = local(yaw, opt("pitch") + 90.0);
        const V r{f.y * u.z - f.z * u.y, f.z * u.x - f.x * u.z, f.x * u.y - f.y * u.x};
        const V at = zenith * (planet + opt("alt") / 1000.0) + (local(yaw, 0) * opt("movef") + r * opt("mover") + zenith * opt("moveu")) * (frame / 1000.0);
        set(c.camera, at.x, at.y, at.z, std::tan(0.5 * opt("fov") * rad));
        set(c.forward, f.x, f.y, f.z, std::sqrt(dot(at, at)) - planet);
        set(c.right, r.x, r.y, r.z, 0);
        set(c.up, u.x, u.y, u.z, 0);
        set(c.at, at.x, at.y, at.z, std::sqrt(dot(at, at)) - planet);
        const double along = planet / dot(at, zenith);
        if (opt("maps") > 0.5) {  // the near map (CloudMaps.cpp) stays where the camera began
            set(c.grid, 2048, 1, 1, 0.1);
            c.zenith[0][3] = 0.1f;
            return;
        }
        for (int l = 0; l < 6; ++l) {
            const double snap = opt("cell") * std::pow(opt("ratio"), l) * 8.0;
            c.east[l][3] = static_cast<float>(std::round(dot(at, east) * along / snap) * snap);
            c.north[l][3] = static_cast<float>(std::round(dot(at, north) * along / snap) * snap);
        }
    };

    D3D11_QUERY_DESC disjointDesc{D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, stampDesc{D3D11_QUERY_TIMESTAMP, 0};
    ID3D11Query *disjoint = nullptr, *stamps[5] = {};
    device->CreateQuery(&disjointDesc, &disjoint);
    for (auto& s : stamps) device->CreateQuery(&stampDesc, &s);
    context->CSSetSamplers(0, 3, samplers);
    context->CSSetConstantBuffers(0, 1, &buffer);
    ID3D11UnorderedAccessView* none = nullptr;
    ID3D11ShaderResourceView* noViews[16] = {};
    auto push = [&] { context->UpdateSubresource(buffer, 0, nullptr, &c, 0, 0); };

    ID3D11ComputeShader *fill = nullptr, *lit = nullptr, *march = nullptr, *nearest[4] = {};
    if (!old) {
        fill = compile("Fill"), lit = compile("Light");
        const char* names[4] = {"NearStart", "NearX", "NearY", "NearZ"};
        for (int i = 0; i < 4; ++i) nearest[i] = compile(names[i]);
    }
    march = compile(old ? "Main" : "March");

    auto fillGrids = [&] {
        context->CSSetShader(fill, nullptr, 0);
        context->CSSetShaderResources(0, 9, noViews);
        context->CSSetShaderResources(0, 6, views);
        context->CSSetUnorderedAccessViews(0, 1, &clouds.write, nullptr);
        for (UINT l = 0; l < levels; ++l) {
            set(c.pass, l, 0, 0, 0);
            push();
            context->Dispatch(nx / 8, nx / 8, 1);
        }
        context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
    };
    auto nearGrids = [&] {
        for (UINT l = 0; l < levels; ++l) {
            set(c.pass, l, 0, 0, 0);
            push();
            for (int pass = 0; pass < 4; ++pass) {
                context->CSSetShaderResources(8, 1, noViews);
                context->CSSetUnorderedAccessViews(0, 1, &gaps[pass == 3 ? 2 : pass % 2].write, nullptr);
                if (pass == 0) context->CSSetShaderResources(6, 1, &clouds.read);
                else context->CSSetShaderResources(8, 1, &gaps[1 - pass % 2].read);
                context->CSSetShader(nearest[pass], nullptr, 0);
                context->Dispatch(nx / 16, nx / 16, nz / 8);
                context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
            }
        }
        context->CSSetShaderResources(8, 1, &gaps[2].read);
    };
    auto lightGrids = [&] {
        context->CSSetShader(lit, nullptr, 0);
        context->CSSetShaderResources(6, 1, &clouds.read);
        context->CSSetUnorderedAccessViews(0, 1, &light.write, nullptr);
        for (UINT l = 0; l < levels; ++l) {
            set(c.pass, l, 0, 0, 0);
            push();
            context->Dispatch(nx / 16, nx / 16, nz / 8);
        }
        context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
    };

    // The map of the tops, as CloudMaps.cpp makes it: the clouds and the anvils with two smaller mips each, the ceilings with three.
    struct Map {
        ID3D11ShaderResourceView *read = nullptr, *finest = nullptr;
        ID3D11UnorderedAccessView* write[3] = {};
    } tops[4];
    if (opt("maps") > 0.5) {
        const UINT cells = 2048, tile = 128, sizes[4] = {cells, cells / 2, cells / 4, cells / 4};
        for (int i = 0; i < 4; ++i) {
            const UINT mips = i == 2 ? 1 : 3;  // 2: each block's own ceiling, 3: with those round it
            D3D11_TEXTURE2D_DESC desc{sizes[i], sizes[i], mips, 1, i < 2 ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R16_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT,
                D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
            ID3D11Texture2D* texture = nullptr;
            check(device->CreateTexture2D(&desc, nullptr, &texture), "map");
            check(device->CreateShaderResourceView(texture, nullptr, &tops[i].read), "map view");
            D3D11_SHADER_RESOURCE_VIEW_DESC finest{desc.Format, D3D11_SRV_DIMENSION_TEXTURE2D};
            finest.Texture2D = {0, 1};
            check(device->CreateShaderResourceView(texture, &finest, &tops[i].finest), "map's first mip");
            for (UINT m = 0; m < mips; ++m) {
                D3D11_UNORDERED_ACCESS_VIEW_DESC one{desc.Format, D3D11_UAV_DIMENSION_TEXTURE2D};
                one.Texture2D = {m};
                check(device->CreateUnorderedAccessView(texture, &one, &tops[i].write[m]), "map write");
            }
        }
        aim(0);
        const char* names[5] = {"MapCS", "MapHighCS", "MapMipsCS", "MapCeilingCS", "MapCeilingAroundCS"};
        ID3D11ComputeShader* make[5];
        for (int i = 0; i < 5; ++i) make[i] = compile(names[i]);
        context->CSSetShaderResources(0, 6, views);
        ID3D11UnorderedAccessView* nones[2] = {};
        auto run = [&](int shader, std::vector<ID3D11ShaderResourceView*> in, std::vector<ID3D11UnorderedAccessView*> out, int scale, UINT size, UINT group) {
            context->CSSetShader(make[shader], nullptr, 0);
            context->CSSetShaderResources(6, static_cast<UINT>(in.size()), in.data());
            context->CSSetUnorderedAccessViews(0, static_cast<UINT>(out.size()), out.data(), nullptr);
            for (UINT y = 0; y < size; y += tile)
                for (UINT x = 0; x < size; x += tile) {
                    c.piece[0] = static_cast<int>(x), c.piece[1] = static_cast<int>(y), c.piece[2] = scale;
                    push();
                    context->Dispatch((tile + group - 1) / group, (tile + group - 1) / group, 1);
                    if (x == 0) context->Flush();
                }
            context->CSSetUnorderedAccessViews(0, 2, nones, nullptr);
            context->CSSetShaderResources(6, 3, noViews);
        };
        for (int high = 0; high < 2; ++high) {
            run(high, {}, {tops[high].write[0]}, 1 + high, sizes[high], 8);
            run(2, {tops[high].finest}, {tops[high].write[1], tops[high].write[2]}, 1 + high, sizes[high], 32);
        }
        run(3, {tops[0].finest, tops[1].finest}, {tops[2].write[0]}, 1, cells, 16);
        for (int m = 0; m < 3; ++m) {
            c.ceiling[0] = c.ceiling[1] = static_cast<int>(sizes[2]), c.ceiling[2] = 0, c.ceiling[3] = 1 << m;
            run(4, {nullptr, nullptr, tops[2].finest}, {tops[3].write[m]}, 1, sizes[2] >> m, 8);
        }
    }

    // Frames. Each stage is timed over many runs, the middle one counts (the card changes its clock as it likes).
    std::vector<double> times[4];
    std::ofstream out(output, std::ios::binary);
    const int frames = static_cast<int>(opt("frames")), warmup = static_cast<int>(opt("warmup")), repeat = static_cast<int>(opt("repeat"));
    for (int frame = -warmup; frame < frames; ++frame) {
        aim(std::max(frame, 0));
        for (int run = 0; run < (frame < 0 ? 1 : repeat); ++run) {
            context->Begin(disjoint);
            context->End(stamps[0]);
            if (!old) fillGrids();
            context->End(stamps[1]);
            if (!old) nearGrids();
            context->End(stamps[2]);
            if (!old) lightGrids();
            context->End(stamps[3]);
            context->CSSetShader(march, nullptr, 0);
            context->CSSetShaderResources(0, 6, views);
            context->CSSetShaderResources(15, 1, &feathers);
            if (!old) {
                context->CSSetShaderResources(6, 1, &clouds.read);
                context->CSSetShaderResources(7, 1, &light.read);
            }
            if (opt("maps") > 0.5) {
                ID3D11ShaderResourceView* all[3] = {tops[0].read, tops[1].read, tops[3].read};
                context->CSSetShaderResources(9, 3, all);
            }
            context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
            set(c.target, width, height, std::max(frame, 0), 0);
            constexpr UINT kRows = 136;  // short dispatches: Windows resets a GPU busy for two seconds
            for (UINT row = 0; row < height; row += kRows) {
                c.target[3] = static_cast<float>(row);
                push();
                context->Dispatch((width + 7) / 8, (std::min(kRows, height - row) + 7) / 8, 1);
            }
            context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
            context->CSSetShaderResources(0, 16, noViews);
            context->End(stamps[4]);
            context->End(disjoint);
            context->Flush();
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT f{};
            UINT64 t[5] = {};
            while (context->GetData(disjoint, &f, sizeof(f), 0) == S_FALSE) SwitchToThread();
            for (int i = 0; i < 5; ++i)
                while (context->GetData(stamps[i], &t[i], sizeof(t[i]), 0) == S_FALSE) SwitchToThread();
            if (frame >= 0 && !f.Disjoint)
                for (int i = 0; i < 4; ++i) times[i].push_back(static_cast<double>(t[i + 1] - t[i]) / static_cast<double>(f.Frequency) * 1000.0);
        }
        if (frame < 0) continue;
        context->CopyResource(staging, target);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped), "map");
        std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 3);
        for (UINT y = 0; y < height; ++y) {
            const float* row = reinterpret_cast<const float*>(static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(mapped.RowPitch) * y);
            for (UINT x = 0; x < width; ++x)
                for (UINT k = 0; k < 3; ++k) {  // cloudlab.cpp's film curve
                    const double v = std::clamp(static_cast<double>(row[x * 4 + k]) * 0.6, 0.0, 1e6);
                    const double film = std::clamp(v * (2.51 * v + 0.03) / (v * (2.43 * v + 0.59) + 0.14), 0.0, 1.0);
                    pixels[(static_cast<size_t>(y) * width + x) * 3 + k] = static_cast<uint8_t>(std::lround(std::pow(film, 1.0 / 2.2) * 255.0));
                }
        }
        context->Unmap(staging, 0);
        out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
    }
    auto middle = [](std::vector<double>& v) {
        std::sort(v.begin(), v.end());
        return v.empty() ? -1.0 : v[v.size() / 2];
    };
    std::printf("fill %.2f ms, near %.2f ms, light %.2f ms, march %.2f ms; sun %.0f deg; low %.2f depth %.2f mid %.2f high %.2f base %.1f\n", middle(times[0]), middle(times[1]),
        middle(times[2]), middle(times[3]), std::asin(dot(sun, zenith)) / rad, here.low, here.convective, here.mid, here.high, here.cloudBase);
    return 0;
}
