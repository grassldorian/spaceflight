// TerrainCore: quadtree level of detail and chunk meshes.
//
// Each cube face is a quadtree. A chunk splits into four while the camera is
// closer than splitFactor times its edge length, down to the level where vertices
// are about finestFeature apart; chunks beyond the horizon stay coarse. A chunk is
// a 32 x 32 quad grid (positions relative to its centre, so floats stay precise)
// with a skirt hanging down its edges to hide cracks against coarser neighbours.
#pragma once

#include "Terrain/Terrain.h"
#include "Terrain/TerrainApi.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace terrain {

inline constexpr int kChunkQuads = 32;

struct ChunkKey {
    int face = 0;
    int level = 0;
    int x = 0;  // [0, 2^level)
    int y = 0;

    bool operator==(const ChunkKey& o) const { return face == o.face && level == o.level && x == o.x && y == o.y; }
    ChunkKey Child(int index) const { return {face, level + 1, x * 2 + (index & 1), y * 2 + (index >> 1)}; }
    ChunkKey Parent() const { return {face, level - 1, x >> 1, y >> 1}; }
    uint64_t Packed() const {
        return (static_cast<uint64_t>(face) << 61) | (static_cast<uint64_t>(level) << 52) | (static_cast<uint64_t>(x) << 26) |
               static_cast<uint64_t>(y);
    }
};

struct ChunkKeyHash {
    size_t operator()(const ChunkKey& k) const { return std::hash<uint64_t>()(k.Packed()); }
};

struct ChunkBounds {
    astro::Vec3d centre;  // body-fixed, m
    double radius = 0.0;  // bounding sphere, m
    double edgeLength = 0.0;  // m along the surface
    double u0 = 0.0, v0 = 0.0, size = 0.0;  // face rectangle
};

TERRAINCORE_API ChunkBounds ComputeChunkBounds(const ChunkKey& key, double radius, double minHeight, double maxHeight);

struct LodSettings {
    double splitFactor = 1.6;
    int maxLevel = 16;
    // At least this fine within minLevelReach (m) of the body's centre. Flat quads cut under the
    // sphere they stand for: 3.8 km in the middle of Earth's coarsest ones, 0.24 km two levels on.
    int minLevel = 0;
    double minLevelReach = 0.0;
};

// Deepest useful level: vertices about finestFeature apart.
TERRAINCORE_API int MaxUsefulLevel(double radius, double finestFeature);

// Surface height range of a chunk (m), if known (from its built mesh). Chunks
// without one inherit their parent's.
using ChunkRangeLookup = std::function<bool(const ChunkKey& key, double& minHeight, double& maxHeight)>;

// Estimates a chunk's surface height range from 3 x 3 samples, plus a margin.
TERRAINCORE_API void EstimateChunkRange(const TerrainModel& terrain, const ChunkKey& key, double& minHeight, double& maxHeight);

// The chunks to draw for a camera at a body-fixed position (m). Without a lookup,
// ranges are estimated (slower; for tests and tools).
TERRAINCORE_API void SelectChunks(const TerrainModel& terrain, const astro::Vec3d& camera, const LodSettings& lod,
                                  std::vector<ChunkKey>& out, const ChunkRangeLookup& lookup = nullptr);

// Ground detail textures repeat every 4096 m or a power-of-two fraction of it.
constexpr double kDetailPeriod = 4096.0;

// The body-fixed point a chunk's detail coordinates are measured from: its origin
// snapped to the detail period, so chunks agree on the texture phase everywhere.
// The terrain shader adds (origin - DetailOrigin(origin)) to each pixel's position
// relative to the chunk, which keeps the coordinates small enough for floats.
TERRAINCORE_API astro::Vec3d DetailOrigin(const astro::Vec3d& chunkOrigin);

struct ChunkMesh {
    astro::Vec3d origin;               // body-fixed, m: positions are relative to this
    std::vector<float> positions;      // x, y, z per vertex, m
    std::vector<float> normals;        // x, y, z per vertex, unit, body-fixed
    std::vector<float> uvs;            // face texture u, v per vertex
    std::vector<float> heights;        // terrain height per vertex (m, below zero under water)
    // Per vertex RGBA: R water (one half at the shore, 0 to 1 across shoreWidth), B brightness
    // variation (0.5 = none), G the same as the parent chunk has it here, A whether R draws the
    // waterline (1) or the colour map does (0).
    std::vector<uint8_t> colors;
    // How the parent chunk, half as fine, shades each vertex' place: its normal (x, y, z). Beside a
    // coarser chunk (CoarserNeighbours) the shader fades to it, so that the two meet without an edge.
    std::vector<float> parentNormals;
    // How much finer than the height data this chunk is, and its parent (1: the vertices, not the
    // textures, decide the shading).
    double nearWeight = 1.0;
    double parentNearWeight = 1.0;
    // Per vertex: the gullies there (GullyDetail), for the shader's finer octaves: the slope they
    // follow next (x, y, z, body-fixed) and their strength.
    std::vector<float> gullies;
    std::vector<uint32_t> indices;     // counter-clockwise seen from outside (right-handed axes)
    int surfaceVertexCount = 0;        // the rest are skirt vertices
    double shoreWidth = 0.0;           // m, see colors
    double vertexSpacing = 0.0;        // m, the feature size the heights were taken at
    double minHeight = 0.0;            // surface height range of the chunk, m
    double maxHeight = 0.0;
};

TERRAINCORE_API void BuildChunkMesh(const TerrainModel& terrain, const ChunkKey& key, ChunkMesh& out);

// Which neighbours of a chunk are coarser than it, among the chunks on display: bits 0-3 the sides
// towards lower u, higher u, lower v, higher v; bits 4-7 the corners (low u, low v), (high, low),
// (low, high), (high, high). A side's two corners count with it.
TERRAINCORE_API uint32_t CoarserNeighbours(const ChunkKey& key, const std::function<bool(const ChunkKey&)>& displayed);

// Vertex spacing of a chunk, m (also the feature size its heights are filtered to).
TERRAINCORE_API double ChunkVertexSpacing(const ChunkKey& key, double radius);

}  // namespace terrain
