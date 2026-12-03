// EngineCore: what a designed engine looks like. Everything is sized from its performance: the bell
// and chamber follow the inner wall's contour, pumps grow with their power, and the pipes run
// between the ports they join. Part space (metres, z up, the exit at minus half the length),
// counter-clockwise triangles seen from outside, texture coordinates in metres.
#pragma once

#include "Rocket/EngineDesign.h"

#include <cstdint>
#include <vector>

namespace rocket {

// The part materials (MI_Part_<name>).
enum class Finish : int { Nozzle = 0, Metal, Copper, Dark, White, Rubber, Red, Blanket, Count };
ENGINECORE_API const char* Name(Finish finish);

struct MeshVertex {
    float position[3];
    float normal[3];
    float tangent[3];  // along +u
    float uv[2];
    std::uint8_t open = 255;  // ambient occlusion: 0 a crease
    std::uint8_t wear = 0;    // bare metal
    std::uint8_t heat = 0;    // where soot and heat collect
};

struct MeshSection {
    Finish finish = Finish::Metal;
    bool moving = false;  // swings with the gimbal, about (0, 0, pivotZ)
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> triangles;
};

struct EngineMesh {
    std::vector<MeshSection> sections;
    double pivotZ = 0.0;
    ENGINECORE_API size_t TriangleCount() const;
};

// detail: 1 for close up, 0.5 and 0.25 for far away.
ENGINECORE_API EngineMesh BuildEngineMesh(const EngineDesign& design, const EnginePerformance& performance, double detail = 1.0);

}  // namespace rocket
