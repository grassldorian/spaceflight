// CloudLab: draws Shaders/Public/Clouds.ush without Unreal, in seconds.
//
// The game's cloud shaders take 10-20 minutes to compile after every change to the density
// function. This loads the same HLSL, the same baked noise and the weather model's maps,
// marches the clouds the way UE's renderer does (uniform jittered steps, bigger ones through
// empty air, light rays spaced quadratically, scattering octaves) and writes a BMP. The sky,
// the sea and the haze are rough stand-ins: judge shapes, light and grain, not colours.
//
//   cloudlab.exe <clouds.ush> <lab.hlsl> <noise folder> <data folder> [name=value ...]
//
// The noise folder holds shape.raw and detail.raw (RGBA8, x fastest, then y, then z), made
// by cloudlab.py, which is the way to run this.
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
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace {

std::map<std::string, double> options = {
    {"width", 960}, {"height", 540}, {"frames", 16}, {"warmup", 0}, {"fov", 60}, {"lat", 28.6}, {"lon", -80.6}, {"alt", 30}, {"bearing", 90}, {"pitch", 5},
    {"samples", 128}, {"emptystep", 1}, {"distmax", 20}, {"trace", 100}, {"lightsamples", 6}, {"lightkm", 5}, {"stop", 0.02},
    {"hours", 0}, {"extinction", 0.05}, {"ms", 0.5}, {"msocc", 0.25}, {"msecc", 0.5}, {"pixel", 0.0015}, {"detailtile", 2.4}, {"detail", 0.35},
    {"ao", 0}, {"exposure", 1.0}, {"low", -1}, {"depth", -1}, {"mid", -1}, {"high", -1}, {"base", -1}, {"u0", 0}, {"u1", 0}, {"u2", 0}, {"u3", 0},
    {"sunel", -999}, {"sunaz", 200}, {"cyclone", 0}, {"radius", 6371}};

double opt(const char* name) { return options.at(name); }

void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) {
        std::fprintf(stderr, "%s failed: 0x%08lx\n", what, static_cast<unsigned long>(hr));
        std::exit(1);
    }
}

std::string readText(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "cannot read %s\n", path.c_str());
        std::exit(1);
    }
    return {std::istreambuf_iterator<char>(f), {}};
}

struct Constants {
    float camera[4];   // body-fixed km, w: fov scale
    float forward[4];
    float right[4];
    float up[4];
    float sun[4];      // body-fixed direction; w: exposure
    float march[4];    // samples, empty step, distance to full count (km), trace km
    float light[4];    // light samples, light km, stop transmittance, AO on
    float cloud[4];    // extinction, ms contribution, ms occlusion, ms eccentricity
    float noise[4];    // pixel (rad); detail tile and strength (one-stage shader only); time
    float wind[4];     // direction (body-fixed)
    float target[4];   // width, height, frame, first row
    float user[4];
    float cyclone[4];  // the tropical cyclone nearest to the camera, as the game passes it on
};
static_assert(sizeof(Constants) % 16 == 0);

void set(float* out, double x, double y, double z, double w) {
    out[0] = static_cast<float>(x);
    out[1] = static_cast<float>(y);
    out[2] = static_cast<float>(z);
    out[3] = static_cast<float>(w);
}

struct V {
    double x, y, z;
    V operator+(V o) const { return {x + o.x, y + o.y, z + o.z}; }
    V operator*(double s) const { return {x * s, y * s, z * s}; }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 5) {
        return 1;
    }
    const std::string noiseDir = argv[3], dataDir = argv[4];
    std::string output = "cloudlab.bmp", mapFile;
    for (int i = 5; i < argc; ++i) {
        const std::string a = argv[i];
        const size_t eq = a.find('=');
        const std::string key = a.substr(0, eq), value = a.substr(eq + 1);
        if (key == "out") {
            output = value;
        } else if (key == "map") {  // also write the first weather map (RGBA8, 1024 x 512)
            mapFile = value;
        } else if (options.count(key)) {
            options[key] = std::atof(value.c_str());
        } else {
            std::fprintf(stderr, "unknown option %s\n", key.c_str());
            return 1;
        }
    }

    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "D3D11 device");

    // The shader: lab.hlsl with the game's cloud code in place of @CLOUDS@ (one file, or several separated by ';').
    std::string source = readText(argv[2]), clouds;
    for (std::string files = argv[1]; !files.empty();) {
        const size_t semicolon = files.find(';');
        clouds += readText(files.substr(0, semicolon)) + "\n";
        files = semicolon == std::string::npos ? std::string() : files.substr(semicolon + 1);
    }
    const std::string marker = "@CLOUDS@";
    source.replace(source.find(marker), marker.size(), clouds);
    ID3DBlob *code = nullptr, *errors = nullptr;
    const ULONGLONG compileStart = GetTickCount64();
    const HRESULT hr = D3DCompile(source.data(), source.size(), "lab.hlsl", nullptr, nullptr, "Main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL2, 0, &code, &errors);
    if (FAILED(hr)) {
        std::fprintf(stderr, "%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "compile failed");
        return 1;
    }
    const double compileSeconds = static_cast<double>(GetTickCount64() - compileStart) / 1000.0;
    ID3D11ComputeShader* shader = nullptr;
    check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "compute shader");

    auto volume = [&](const std::string& path, UINT n) {
        const std::string data = readText(path);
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
    if (!climate->Load(dataDir + "/Weather/earth_climate.bin")) {
        std::fprintf(stderr, "no climate grid\n");
        return 1;
    }
    const weather::WeatherModel model(climate);
    astro::CalendarDate date{};
    date.year = 2026;
    date.month = 12;
    date.day = 1;
    date.hour = 15;
    const double ut = astro::ClockSeconds(astro::SecondsSinceJ2000FromCalendar(date)) + 3600.0 * opt("hours");
    std::vector<uint8_t> mapA, mapB;
    model.BuildMaps(ut, 1024, 512, mapA, mapB);
    if (!mapFile.empty()) {
        std::ofstream(mapFile, std::ios::binary).write(reinterpret_cast<const char*>(mapA.data()), static_cast<std::streamsize>(mapA.size()));
    }
    const std::pair<const char*, int> channels[] = {{"low", 0}, {"depth", 1}, {"mid", 2}, {"high", 3}};
    for (size_t i = 0; i < mapA.size(); i += 4) {  // the same weather everywhere, where asked for
        for (const auto& [name, channel] : channels) {
            if (opt(name) >= 0.0) {
                mapA[i + static_cast<size_t>(channel)] = static_cast<uint8_t>(std::lround(opt(name) * 255.0));
            }
        }
        if (opt("base") >= 0.0) {
            mapB[i + 3] = static_cast<uint8_t>(std::lround(opt("base") / 4.0 * 255.0));
        }
    }

    const D3D11_SAMPLER_DESC wrap{D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, 0, 1,
        D3D11_COMPARISON_NEVER, {0, 0, 0, 0}, 0, D3D11_FLOAT32_MAX};
    D3D11_SAMPLER_DESC latLon = wrap;
    latLon.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    ID3D11SamplerState* samplers[2] = {};
    device->CreateSamplerState(&wrap, &samplers[0]);
    device->CreateSamplerState(&latLon, &samplers[1]);
    // The cloud layer's patterns (128^3) and the planet's colours (equirectangular, 4096 x 2048, with mips), where cloudlab.py made them.
    auto exists = [](const std::string& path) { return static_cast<bool>(std::ifstream(path)); };
    auto mipped = [&](const std::string& path, UINT w, UINT h) {
        const std::string data = readText(path);
        D3D11_TEXTURE2D_DESC desc{w, h, 0, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0,
            D3D11_RESOURCE_MISC_GENERATE_MIPS};
        ID3D11Texture2D* texture = nullptr;
        check(device->CreateTexture2D(&desc, nullptr, &texture), "2D texture");
        context->UpdateSubresource(texture, 0, nullptr, data.data(), w * 4, 0);
        ID3D11ShaderResourceView* view = nullptr;
        check(device->CreateShaderResourceView(texture, nullptr, &view), "2D view");
        context->GenerateMips(view);
        return view;
    };
    ID3D11ShaderResourceView* views[6] = {volume(noiseDir + "/shape.raw", 128), volume(noiseDir + "/detail.raw", static_cast<UINT>(std::lround(std::cbrt(
        static_cast<double>(readText(noiseDir + "/detail.raw").size()) / 4.0)))), map(mapA, 1024, 512), map(mapB, 1024, 512),
        exists(noiseDir + "/patterns.raw") ? volume(noiseDir + "/patterns.raw", 128) : nullptr,
        exists(noiseDir + "/ground.raw") ? mipped(noiseDir + "/ground.raw", 4096, 2048) : nullptr};

    const UINT width = static_cast<UINT>(opt("width")), height = static_cast<UINT>(opt("height"));
    D3D11_TEXTURE2D_DESC targetDesc{width, height, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0};
    ID3D11Texture2D *target = nullptr, *staging = nullptr;
    check(device->CreateTexture2D(&targetDesc, nullptr, &target), "target");
    ID3D11UnorderedAccessView* uav = nullptr;
    check(device->CreateUnorderedAccessView(target, nullptr, &uav), "target view");
    targetDesc.BindFlags = 0;
    targetDesc.Usage = D3D11_USAGE_STAGING;
    targetDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(device->CreateTexture2D(&targetDesc, nullptr, &staging), "staging");
    D3D11_BUFFER_DESC bufferDesc{sizeof(Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    ID3D11Buffer* buffer = nullptr;
    check(device->CreateBuffer(&bufferDesc, nullptr, &buffer), "constants");

    // The tropical cyclone nearest to the camera. cyclone=1: lat and lon count from the strongest one's centre.
    auto toward = [](double latitudeDeg, double longitudeDeg) {
        const double a = latitudeDeg * 0.017453292519943295, o = longitudeDeg * 0.017453292519943295;
        return V{std::cos(a) * std::cos(o), std::cos(a) * std::sin(o), std::sin(a)};
    };
    weather::Storm cyclone;
    cyclone.intensity = 0.0;
    double best = 0.0;
    const bool strongest = opt("cyclone") > 0.0;
    for (const weather::Storm& storm : model.StormsAt(ut)) {
        if (storm.kind == weather::StormKind::Tropical) {
            const V at = toward(storm.latitude, storm.longitude), from = toward(opt("lat"), opt("lon"));
            const double score = strongest ? storm.intensity : 2.0 + at.x * from.x + at.y * from.y + at.z * from.z;
            if (score > best) {
                best = score;
                cyclone = storm;
            }
        }
    }
    if (strongest) {
        options["lat"] += cyclone.latitude;
        options["lon"] += cyclone.longitude;
        std::printf("cyclone %.1f %.1f intensity %.2f radius %.0f  ", cyclone.latitude, cyclone.longitude, cyclone.intensity, cyclone.radius);
    }
    const weather::CycloneCore core = weather::CoreOf(cyclone);

    // The camera, and the Sun over the Earth at that time (or sunel, sunaz: where it stands here).
    const double rad = 0.017453292519943295;
    const double lat = opt("lat") * rad, lon = opt("lon") * rad;
    const V radial{std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
    const V east{-std::sin(lon), std::cos(lon), 0.0};
    const V north{-std::sin(lat) * std::cos(lon), -std::sin(lat) * std::sin(lon), std::cos(lat)};
    auto local = [&](double azimuth, double elevation) {
        const double a = azimuth * rad, e = elevation * rad;
        return (north * std::cos(a) + east * std::sin(a)) * std::cos(e) + radial * std::sin(e);
    };
    double sunLat = 0.0, sunLon = 0.0;
    weather::WeatherModel::Subsolar(ut, sunLat, sunLon);
    V sun{std::cos(sunLat * rad) * std::cos(sunLon * rad), std::cos(sunLat * rad) * std::sin(sunLon * rad), std::sin(sunLat * rad)};
    if (opt("sunel") > -900) {
        sun = local(opt("sunaz"), opt("sunel"));
    }
    const V forward = local(opt("bearing"), opt("pitch"));
    const V up = local(opt("bearing"), opt("pitch") + 90.0);
    const V right{forward.y * up.z - forward.z * up.y, forward.z * up.x - forward.x * up.z, forward.x * up.y - forward.y * up.x};
    const weather::WeatherSample here = model.Sample(opt("lat"), opt("lon"), ut);
    const V wind = east * here.windEast + north * here.windNorth;
    const double radius = opt("radius") + opt("alt") / 1000.0;

    Constants c{};
    set(c.camera, radial.x * radius, radial.y * radius, radial.z * radius, std::tan(0.5 * opt("fov") * rad));
    set(c.forward, forward.x, forward.y, forward.z, opt("alt") / 1000.0);
    set(c.right, right.x, right.y, right.z, 0);
    set(c.up, up.x, up.y, up.z, 0);
    set(c.sun, sun.x, sun.y, sun.z, opt("exposure"));
    set(c.march, opt("samples"), opt("emptystep"), opt("distmax"), opt("trace"));
    set(c.light, opt("lightsamples"), opt("lightkm"), opt("stop"), opt("ao"));
    set(c.cloud, opt("extinction"), opt("ms"), opt("msocc"), opt("msecc"));
    set(c.noise, opt("pixel"), opt("detailtile"), opt("detail"), 100.0);
    set(c.wind, wind.x, wind.y, wind.z, opt("radius"));
    set(c.user, opt("u0"), opt("u1"), opt("u2"), opt("u3"));
    const V centre = toward(cyclone.latitude, cyclone.longitude);
    set(c.cyclone, centre.x * core.reach, centre.y * core.reach, centre.z * core.reach, core.eye);

    D3D11_QUERY_DESC disjointDesc{D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, stampDesc{D3D11_QUERY_TIMESTAMP, 0};
    ID3D11Query *disjoint = nullptr, *begin = nullptr, *end = nullptr;
    device->CreateQuery(&disjointDesc, &disjoint);
    device->CreateQuery(&stampDesc, &begin);
    device->CreateQuery(&stampDesc, &end);
    context->CSSetShader(shader, nullptr, 0);
    context->CSSetShaderResources(0, 6, views);
    context->CSSetSamplers(0, 2, samplers);
    context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
    context->CSSetConstantBuffers(0, 1, &buffer);
    const int frames = static_cast<int>(opt("frames"));
    constexpr UINT kRows = 64;  // short dispatches: Windows resets a GPU busy for two seconds
    const int warmup = static_cast<int>(opt("warmup"));
    for (int frame = -warmup; frame < frames; ++frame) {  // the first frames only wake the GPU up, for steady timing
        if (frame == 0) {
            context->Begin(disjoint);
            context->End(begin);
        }
        for (UINT row = 0; row < height; row += kRows) {
            set(c.target, width, height, std::max(frame, 0), row);
            context->UpdateSubresource(buffer, 0, nullptr, &c, 0, 0);
            context->Dispatch((width + 7) / 8, (std::min(kRows, height - row) + 7) / 8, 1);
            context->Flush();
        }
    }
    context->End(end);
    context->End(disjoint);
    context->CopyResource(staging, target);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped), "map");
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT frequency{};
    UINT64 t0 = 0, t1 = 0;
    while (context->GetData(disjoint, &frequency, sizeof(frequency), 0) == S_FALSE) Sleep(1);
    while (context->GetData(begin, &t0, sizeof(t0), 0) == S_FALSE) Sleep(1);
    while (context->GetData(end, &t1, sizeof(t1), 0) == S_FALSE) Sleep(1);

    // BMP, 24 bits, bottom row first.
    const UINT stride = (width * 3 + 3) & ~3u;
    std::vector<uint8_t> pixels(static_cast<size_t>(stride) * height);
    for (UINT y = 0; y < height; ++y) {
        const float* row = reinterpret_cast<const float*>(static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(mapped.RowPitch) * (height - 1 - y));
        for (UINT x = 0; x < width; ++x) {
            for (int k = 0; k < 3; ++k) {
                const double v = std::clamp(static_cast<double>(row[x * 4 + 2 - k]) / frames * 0.6, 0.0, 1e6);
                const double film = std::clamp(v * (2.51 * v + 0.03) / (v * (2.43 * v + 0.59) + 0.14), 0.0, 1.0);
                pixels[static_cast<size_t>(y) * stride + x * 3 + k] = static_cast<uint8_t>(std::lround(std::pow(film, 1.0 / 2.2) * 255.0));
            }
        }
    }
    BITMAPFILEHEADER file{0x4D42, static_cast<DWORD>(54 + pixels.size()), 0, 0, 54};
    BITMAPINFOHEADER info{40, static_cast<LONG>(width), static_cast<LONG>(height), 1, 24, BI_RGB, static_cast<DWORD>(pixels.size()), 0, 0, 0, 0};
    std::ofstream out(output, std::ios::binary);
    out.write(reinterpret_cast<const char*>(&file), sizeof(file));
    out.write(reinterpret_cast<const char*>(&info), sizeof(info));
    out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
    const double sunElevation = std::asin(sun.x * radial.x + sun.y * radial.y + sun.z * radial.z) / rad;
    std::printf("GPU %.1f ms a frame; compiled in %.1f s; sun %.0f deg up; here low %.2f depth %.2f mid %.2f high %.2f base %.1f km\n",
        static_cast<double>(t1 - t0) / static_cast<double>(frequency.Frequency) * 1000.0 / frames, compileSeconds, sunElevation, here.low, here.convective, here.mid,
        here.high, here.cloudBase);
    return 0;
}
