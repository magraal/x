// play.h: clean-room play mode for the Enforcer Shell port.
//
// It runs a small first-person game over the retail map data that ue1 reads:
// the player walks with gravity and world collision, fires a hitscan weapon at
// the aliens placed in the map, picks up the map's items, and takes damage from
// enemy bolts. It executes no game code and uses no Android or GL headers, so
// the same simulation can be tested on a desktop.
#pragma once

#include <string>
#include <vector>

#include "ue1/ue1.h"

namespace play {

constexpr float kEyeHeight = 64.0f;  // eye above the feet
constexpr float kRadius = 26.0f;     // collision sphere radius

struct Input {
    float moveX = 0.0f, moveY = 0.0f;  // strafe, forward (-1 = forward), same as explorer
    float lookX = 0.0f, lookY = 0.0f;
    bool fire = false, jump = false, alt = false;
};

struct Enemy {
    float hx = 0, hy = 0, hz = 0;  // home feet position (restart target)
    float x = 0, y = 0, z = 0;     // feet
    float vz = 0;
    float yaw = 0.0f;
    float hp = 60.0f, maxHp = 60.0f;
    int kind = 0;                  // 0 sectoid, 1 snakeman, 2 other
    bool alive = true;
    float hurt = 0.0f;
    float fireCd = 1.0f;
    float spawn = 0.0f;
};

struct Pickup {
    float x = 0, y = 0, z = 0;
    int kind = 0;  // 0 health, 1 shotgun, 2 flamethrower, 3 score item
    std::string name;
    bool taken = false;
};

struct Bolt {
    float x = 0, y = 0, z = 0;
    float vx = 0, vy = 0, vz = 0;
    float life = 4.0f;
    float dmg = 8.0f;
};

struct Tracer {
    float x1 = 0, y1 = 0, z1 = 0;
    float x2 = 0, y2 = 0, z2 = 0;
    float life = 0.07f;
};

struct World {
    // Collision triangles: 9 floats each (a, b, c), with per-triangle AABB.
    std::vector<float> tris;
    std::vector<float> triMin, triMax;
    // Uniform grid over the triangles. Large triangles go to bigTris.
    std::vector<int> bigTris;
    std::vector<int> cellStart;  // size gx*gy*gz + 1
    std::vector<int> cellTris;
    int gx = 1, gy = 1, gz = 1;
    float gmin[3] = {0, 0, 0};
    float cell = 256.0f;
    std::vector<int> mark;
    int stamp = 0;
    std::vector<int> cand;  // candidate triangle buffer

    std::vector<Enemy> enemies;
    std::vector<Pickup> pickups;
    std::string title;

    // Player state. pos is the feet position.
    float startPos[3] = {0, 0, 0};
    float startYaw = 0.0f, startPitch = 0.0f;
    float pos[3] = {0, 0, 0};
    float vel[3] = {0, 0, 0};
    float yaw = 0.0f, pitch = 0.0f;
    bool grounded = false;
    bool jumpHeld = false;
    bool altHeld = false;

    int hp = 100, maxHp = 100;
    int ammo = 0;
    int weapon = 0;  // 0 blaster (no ammo use), 1 shotgun, 2 flamethrower
    int score = 0;
    int kills = 0;
    int enemyTotal = 0;
    bool dead = false, cleared = false;
    float deadTimer = 0.0f, clearTimer = 0.0f;
    float fireCd = 0.0f, muzzle = 0.0f, hurtFlash = 0.0f;
    float bob = 0.0f;
    std::string message;
    float msgTime = 0.0f;
    unsigned rng = 0x12345u;

    std::vector<Bolt> bolts;
    std::vector<Tracer> tracers;
};

// Builds the collision grid and spawns actors from parsed map data.
void init(World& w, const ue1::Geometry& g);
// Resets health, positions and pickups for a new try on the same map.
void restart(World& w);
// Advances the simulation by dt seconds.
void step(World& w, const Input& in, float dt);
// One-line HUD text.
std::string hudLine(const World& w);
// Distance to the first world triangle along the ray, or false.
bool rayWorld(const World& w, const float origin[3], const float dir[3], float maxDist,
              float& outT);

}  // namespace play
