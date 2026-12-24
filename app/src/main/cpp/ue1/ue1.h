// ue1.h: read-only reader for Unreal Engine 1 packages (.xcm maps, .utx textures)
// as shipped with X-COM: Enforcer (package version 69).
//
// This code is a clean-room parser written from observed file layouts.
// It never executes game code and never writes to game files.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ue1 {

struct Geometry {
    // One draw batch: a run of triangles that share one texture.
    struct Batch {
        int tex;          // index into textures, -1 = untextured
        uint32_t first;   // first vertex index
        uint32_t count;   // vertex count (multiple of 3)
    };
    struct TexRef {
        std::string pkg;   // package name, e.g. "LabFull"
        std::string name;  // texture object name, e.g. "metallab28"
    };

    // Interleaved vertex: x, y, z, u, v, shade (6 floats).
    std::vector<float> vertices;
    std::vector<Batch> batches;
    std::vector<TexRef> textures;

    // Gameplay actors read from the map: monsters, item spawners, alien
    // generators (item = prototype class name for generators, item class
    // name for spawners), plus any other actor class with a Location.
    struct Actor {
        std::string cls;    // actor class name, e.g. "Sectoid"
        std::string name;   // export name, e.g. "Sectoid2"
        std::string item;   // ItemSpawner: item object name; AlienGenerator: prototype
        float x = 0, y = 0, z = 0;
        float yaw = 0;      // radians
    };
    std::vector<Actor> actors;
    std::string levelTitle;  // LevelInfo Title (FString), empty when absent

    bool hasStart = false;
    float startPos[3] = {0, 0, 0};
    float startYaw = 0;    // radians
    float startPitch = 0;  // radians

    int nodeCount = 0;
    int surfCount = 0;
    int vectorCount = 0;
    int pointCount = 0;
    int vertCount = 0;
    int polyCount = 0;
    int triCount = 0;
};

// Parses a .xcm map. Returns false and sets err when the file is not a
// readable version 69 map or has no usable world model.
bool loadMap(const std::string& mapPath, Geometry& out, std::string& err);

// Decodes the largest mip of one texture from a .utx package to RGBA8.
// Only palettized (P8) textures are decoded; other formats return false.
bool decodeTexture(const std::string& utxPath, const std::string& texName,
                   std::vector<uint8_t>& rgba, int& w, int& h, std::string& err);

}  // namespace ue1
