// play.cpp: clean-room play simulation over retail X-COM: Enforcer map data.
// See play.h. No game code runs here.
#include "play/play.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace play {
namespace {

const float kGravity = 1300.0f;
const float kMoveSpeed = 430.0f;
const float kJumpSpeed = 560.0f;

bool monsterKind(const std::string& cls, int& kind) {
    if (cls == "Sectoid") { kind = 0; return true; }
    if (cls == "SnakeMan") { kind = 1; return true; }
    static const char* kNames[] = {
        "Cyberdisc", "Reaper", "Chrysalid", "Muton", "ArmoredDrone", "RepairBot",
        "Basilisk", "CyberDiscLarge", "CyberAscidian", "Sectopod", "ReaperBoss",
        "WingedTerror", "Silverback"};
    for (const char* n : kNames) {
        if (cls == n) { kind = 2; return true; }
    }
    return false;
}

float enemyHp(int kind) { return kind == 0 ? 60.0f : kind == 1 ? 100.0f : 70.0f; }

float rand01(World& w) {
    w.rng = w.rng * 1664525u + 1013904223u;
    return float((w.rng >> 8) & 0xffffu) / 65535.0f;
}

void setMessage(World& w, const std::string& text) {
    w.message = text;
    w.msgTime = 2.5f;
}

float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// Closest point on triangle abc to p (Ericson, Real-Time Collision Detection).
void closestOnTri(const float p[3], const float a[3], const float b[3], const float c[3],
                  float out[3]) {
    float ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    float ac[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    float ap[3] = {p[0] - a[0], p[1] - a[1], p[2] - a[2]};
    float d1 = dot3(ab, ap), d2 = dot3(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) {
        for (int k = 0; k < 3; k++) out[k] = a[k];
        return;
    }
    float bp[3] = {p[0] - b[0], p[1] - b[1], p[2] - b[2]};
    float d3 = dot3(ab, bp), d4 = dot3(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) {
        for (int k = 0; k < 3; k++) out[k] = b[k];
        return;
    }
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        float v = d1 / (d1 - d3);
        for (int k = 0; k < 3; k++) out[k] = a[k] + v * ab[k];
        return;
    }
    float cp[3] = {p[0] - c[0], p[1] - c[1], p[2] - c[2]};
    float d5 = dot3(ab, cp), d6 = dot3(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) {
        for (int k = 0; k < 3; k++) out[k] = c[k];
        return;
    }
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        float wgt = d2 / (d2 - d6);
        for (int k = 0; k < 3; k++) out[k] = a[k] + wgt * ac[k];
        return;
    }
    float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
        float wgt = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        for (int k = 0; k < 3; k++) out[k] = b[k] + wgt * (c[k] - b[k]);
        return;
    }
    float denom = 1.0f / (va + vb + vc);
    float v = vb * denom, wgt = vc * denom;
    for (int k = 0; k < 3; k++) out[k] = a[k] + ab[k] * v + ac[k] * wgt;
}

void gatherCandidates(World& w, const float c[3], float r) {
    w.cand.clear();
    w.stamp++;
    const int stamp = w.stamp;
    auto add = [&](int i) {
        if (w.mark[size_t(i)] != stamp) {
            w.mark[size_t(i)] = stamp;
            w.cand.push_back(i);
        }
    };
    for (int i : w.bigTris) add(i);
    int lo[3], hi[3];
    for (int a = 0; a < 3; a++) {
        lo[a] = int(std::floor((c[a] - r - w.gmin[a]) / w.cell));
        hi[a] = int(std::floor((c[a] + r - w.gmin[a]) / w.cell));
    }
    if (hi[0] < 0 || hi[1] < 0 || hi[2] < 0 || lo[0] >= w.gx || lo[1] >= w.gy ||
        lo[2] >= w.gz) {
        return;
    }
    for (int a = 0; a < 3; a++) {
        if (lo[a] < 0) lo[a] = 0;
    }
    if (hi[0] >= w.gx) hi[0] = w.gx - 1;
    if (hi[1] >= w.gy) hi[1] = w.gy - 1;
    if (hi[2] >= w.gz) hi[2] = w.gz - 1;
    for (int z = lo[2]; z <= hi[2]; z++) {
        for (int y = lo[1]; y <= hi[1]; y++) {
            for (int x = lo[0]; x <= hi[0]; x++) {
                int ci = (z * w.gy + y) * w.gx + x;
                for (int k = w.cellStart[size_t(ci)]; k < w.cellStart[size_t(ci + 1)]; k++) {
                    add(w.cellTris[size_t(k)]);
                }
            }
        }
    }
}

// Pushes a two-sphere capsule (feet position pos) out of the world triangles.
void resolveCapsule(World& w, float pos[3], bool& grounded) {
    static const float kOff[2] = {26.0f, 62.0f};
    for (int iter = 0; iter < 3; iter++) {
        bool moved = false;
        for (int si = 0; si < 2; si++) {
            float c[3] = {pos[0], pos[1], pos[2] + kOff[si]};
            gatherCandidates(w, c, kRadius);
            const int n = int(w.cand.size());
            for (int k = 0; k < n; k++) {
                const float* t = &w.tris[size_t(w.cand[size_t(k)]) * 9];
                float cp[3];
                closestOnTri(c, t, t + 3, t + 6, cp);
                float dx = c[0] - cp[0], dy = c[1] - cp[1], dz = c[2] - cp[2];
                float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 >= kRadius * kRadius) continue;
                float nx, ny, nz, depth;
                if (d2 > 1e-10f) {
                    float d = std::sqrt(d2);
                    nx = dx / d;
                    ny = dy / d;
                    nz = dz / d;
                    depth = kRadius - d;
                } else {
                    float e1[3] = {t[3] - t[0], t[4] - t[1], t[5] - t[2]};
                    float e2[3] = {t[6] - t[0], t[7] - t[1], t[8] - t[2]};
                    nx = e1[1] * e2[2] - e1[2] * e2[1];
                    ny = e1[2] * e2[0] - e1[0] * e2[2];
                    nz = e1[0] * e2[1] - e1[1] * e2[0];
                    float l = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (l < 1e-9f) continue;
                    nx /= l;
                    ny /= l;
                    nz /= l;
                    depth = kRadius;
                }
                c[0] += nx * depth;
                c[1] += ny * depth;
                c[2] += nz * depth;
                pos[0] += nx * depth;
                pos[1] += ny * depth;
                pos[2] += nz * depth;
                if (nz > 0.55f) grounded = true;
                moved = true;
            }
        }
        if (!moved) break;
    }
}

bool raySphere(const float o[3], const float d[3], const float c[3], float r, float& t) {
    float ox = o[0] - c[0], oy = o[1] - c[1], oz = o[2] - c[2];
    float b = ox * d[0] + oy * d[1] + oz * d[2];
    float cc = ox * ox + oy * oy + oz * oz - r * r;
    float disc = b * b - cc;
    if (disc < 0.0f) return false;
    float s = std::sqrt(disc);
    float t0 = -b - s;
    if (t0 < 0.0f) t0 = -b + s;
    if (t0 < 0.0f) return false;
    t = t0;
    return true;
}

void checkClear(World& w) {
    if (w.enemyTotal <= 0 || w.cleared) return;
    if (w.kills >= w.enemyTotal) {
        w.cleared = true;
        w.clearTimer = 0.0f;
        w.score += 500;
        setMessage(w, "LEVEL CLEAR");
    }
}

void fireWeapon(World& w) {
    static const float kRate[3] = {0.15f, 0.55f, 0.07f};
    if (w.weapon != 0 && w.ammo <= 0) w.weapon = 0;
    const int wp = w.weapon;
    if (wp != 0 && w.ammo <= 0) return;
    w.fireCd = kRate[wp];
    w.muzzle = 0.06f;
    if (wp != 0) w.ammo--;

    float eye[3] = {w.pos[0], w.pos[1], w.pos[2] + kEyeHeight};
    float cp = std::cos(w.pitch), sp = std::sin(w.pitch);
    float cy = std::cos(w.yaw), sy = std::sin(w.yaw);
    float fwd[3] = {cp * cy, cp * sy, sp};
    float right[3] = {-sy, cy, 0.0f};
    const int rays = wp == 1 ? 3 : 1;
    const float dmg = wp == 0 ? 20.0f : wp == 1 ? 16.0f : 7.0f;
    const float range = wp == 2 ? 900.0f : 9000.0f;

    for (int k = 0; k < rays; k++) {
        float d[3] = {fwd[0], fwd[1], fwd[2]};
        if (rays > 1) {
            float spread = float(k - 1) * 0.05f;
            d[0] += right[0] * spread;
            d[1] += right[1] * spread;
            float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (l > 1e-6f) {
                d[0] /= l;
                d[1] /= l;
                d[2] /= l;
            }
        }
        float tW = range;
        if (!rayWorld(w, eye, d, range, tW)) tW = range;
        int bestE = -1;
        float bestT = tW;
        for (int ei = 0; ei < int(w.enemies.size()); ei++) {
            const Enemy& e = w.enemies[size_t(ei)];
            if (!e.alive || e.spawn > 0.0f) continue;
            float c[3] = {e.x, e.y, e.z + 44.0f};
            float t;
            if (raySphere(eye, d, c, 44.0f, t) && t < bestT) {
                bestT = t;
                bestE = ei;
            }
        }
        if (bestE >= 0) {
            Enemy& e = w.enemies[size_t(bestE)];
            e.hp -= dmg;
            e.hurt = 0.15f;
            if (e.hp <= 0.0f) {
                e.alive = false;
                w.kills++;
                w.score += e.kind == 1 ? 150 : 100;
                setMessage(w, e.kind == 1 ? "SnakeMan down" : "Alien down");
                checkClear(w);
            }
        }
        Tracer tr;
        tr.x1 = eye[0];
        tr.y1 = eye[1];
        tr.z1 = eye[2];
        tr.x2 = eye[0] + d[0] * bestT;
        tr.y2 = eye[1] + d[1] * bestT;
        tr.z2 = eye[2] + d[2] * bestT;
        tr.life = 0.07f;
        w.tracers.push_back(tr);
        if (w.tracers.size() > 32) w.tracers.erase(w.tracers.begin());
    }
    if (w.weapon != 0 && w.ammo <= 0) w.weapon = 0;
}

void updateBolts(World& w, float dt) {
    const float pr[3] = {w.pos[0], w.pos[1], w.pos[2] + 44.0f};
    for (size_t i = 0; i < w.bolts.size();) {
        Bolt& b = w.bolts[i];
        float ox = b.x, oy = b.y, oz = b.z;
        b.x += b.vx * dt;
        b.y += b.vy * dt;
        b.z += b.vz * dt;
        b.life -= dt;
        bool remove = b.life <= 0.0f || b.z < -3000.0f;
        if (!remove) {
            float dl = std::sqrt(b.vx * b.vx + b.vy * b.vy + b.vz * b.vz);
            if (dl > 1e-6f) {
                float dir[3] = {b.vx / dl, b.vy / dl, b.vz / dl};
                float org[3] = {ox, oy, oz};
                float t = 0.0f;
                if (rayWorld(w, org, dir, dl * dt + 12.0f, t)) remove = true;
            }
        }
        if (!remove) {
            float dx = b.x - pr[0], dy = b.y - pr[1], dz = b.z - pr[2];
            if (dx * dx + dy * dy + dz * dz < 44.0f * 44.0f) {
                remove = true;
                w.hp -= int(b.dmg + 0.5f);
                w.hurtFlash = 0.35f;
                if (w.hp <= 0) {
                    w.hp = 0;
                    w.dead = true;
                    w.deadTimer = 2.2f;
                    setMessage(w, "You died");
                }
            }
        }
        if (remove) {
            w.bolts[i] = w.bolts.back();
            w.bolts.pop_back();
        } else {
            i++;
        }
    }
}

void updateEnemies(World& w, float dt) {
    const float eyeZ = w.pos[2] + kEyeHeight;
    for (auto& e : w.enemies) {
        if (!e.alive) continue;
        if (e.hurt > 0.0f) e.hurt = std::max(0.0f, e.hurt - dt);
        e.fireCd -= dt;
        if (e.spawn > 0.0f) {
            e.spawn -= dt;
            continue;
        }
        float dx = w.pos[0] - e.x, dy = w.pos[1] - e.y;
        float dz = (w.pos[2] + 44.0f) - (e.z + 44.0f);
        float d2h = dx * dx + dy * dy;
        float dist2 = std::sqrt(d2h);
        float dist3 = std::sqrt(d2h + dz * dz);
        if (dist2 > 1e-3f) e.yaw = std::atan2(dy, dx);

        const float speed = e.kind == 1 ? 190.0f : 150.0f;
        if (dist2 > 220.0f) {
            e.x += dx / dist2 * speed * dt;
            e.y += dy / dist2 * speed * dt;
        }
        // gravity and world collision for the enemy capsule
        e.vz -= kGravity * dt;
        e.z += e.vz * dt;
        float ep[3] = {e.x, e.y, e.z};
        bool grounded = false;
        resolveCapsule(w, ep, grounded);
        e.x = ep[0];
        e.y = ep[1];
        e.z = ep[2];
        if (grounded && e.vz < 0.0f) e.vz = 0.0f;

        if (e.fireCd <= 0.0f && dist3 < 2400.0f) {
            float head[3] = {e.x, e.y, e.z + 56.0f};
            float target[3] = {w.pos[0], w.pos[1], eyeZ};
            float dd[3] = {target[0] - head[0], target[1] - head[1], target[2] - head[2]};
            float len = std::sqrt(dot3(dd, dd));
            if (len > 1.0f) {
                dd[0] /= len;
                dd[1] /= len;
                dd[2] /= len;
                float tw = 0.0f;
                bool blocked = rayWorld(w, head, dd, len - 40.0f, tw);
                if (!blocked) {
                    e.fireCd = 1.2f + 0.8f * rand01(w);
                    Bolt b;
                    b.x = head[0] + dd[0] * 30.0f;
                    b.y = head[1] + dd[1] * 30.0f;
                    b.z = head[2] + dd[2] * 30.0f;
                    const float sp = 900.0f;
                    b.vx = dd[0] * sp;
                    b.vy = dd[1] * sp;
                    b.vz = dd[2] * sp;
                    b.life = 4.0f;
                    b.dmg = e.kind == 1 ? 12.0f : 8.0f;
                    w.bolts.push_back(b);
                } else {
                    e.fireCd = 0.25f;
                }
            }
        }
    }
}

void buildGrid(World& w) {
    const size_t triCount = w.tris.size() / 9;
    float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
    for (size_t i = 0; i < triCount; i++) {
        for (int a = 0; a < 3; a++) {
            float lo = w.triMin[i * 3 + size_t(a)];
            float hi = w.triMax[i * 3 + size_t(a)];
            if (lo < mn[a]) mn[a] = lo;
            if (hi > mx[a]) mx[a] = hi;
        }
    }
    w.gmin[0] = mn[0];
    w.gmin[1] = mn[1];
    w.gmin[2] = mn[2];
    float span = 0.0f;
    for (int a = 0; a < 3; a++) {
        if (mx[a] - mn[a] > span) span = mx[a] - mn[a];
    }
    // Keep the grid at most 64 cells per axis so every map is covered.
    w.cell = std::max(256.0f, span / 60.0f);
    auto dims = [&](int a) {
        int n = int((mx[a] - mn[a]) / w.cell) + 1;
        if (n < 1) n = 1;
        if (n > 64) n = 64;
        return n;
    };
    w.gx = dims(0);
    w.gy = dims(1);
    w.gz = dims(2);
    const size_t cells = size_t(w.gx) * size_t(w.gy) * size_t(w.gz);
    std::vector<int> counts(cells, 0);
    auto cellRange = [&](size_t i, int lo[3], int hi[3]) {
        for (int a = 0; a < 3; a++) {
            float l = (w.triMin[i * 3 + size_t(a)] - w.gmin[a]) / w.cell;
            float h = (w.triMax[i * 3 + size_t(a)] - w.gmin[a]) / w.cell;
            lo[a] = int(std::floor(l));
            hi[a] = int(std::floor(h));
            if (lo[a] < 0) lo[a] = 0;
            if (hi[a] >= (a == 0 ? w.gx : a == 1 ? w.gy : w.gz)) {
                hi[a] = (a == 0 ? w.gx : a == 1 ? w.gy : w.gz) - 1;
            }
        }
    };
    for (size_t i = 0; i < triCount; i++) {
        int lo[3], hi[3];
        cellRange(i, lo, hi);
        bool big = false;
        for (int a = 0; a < 3; a++) {
            if (hi[a] - lo[a] > 2) big = true;
        }
        if (big) {
            w.bigTris.push_back(int(i));
            continue;
        }
        for (int z = lo[2]; z <= hi[2]; z++) {
            for (int y = lo[1]; y <= hi[1]; y++) {
                for (int x = lo[0]; x <= hi[0]; x++) {
                    counts[size_t((z * w.gy + y) * w.gx + x)]++;
                }
            }
        }
    }
    w.cellStart.assign(cells + 1, 0);
    for (size_t i = 0; i < cells; i++) {
        w.cellStart[i + 1] = w.cellStart[i] + counts[i];
    }
    w.cellTris.assign(size_t(w.cellStart[cells]), 0);
    std::vector<int> cursor(w.cellStart.begin(), w.cellStart.end() - 1);
    for (size_t i = 0; i < triCount; i++) {
        int lo[3], hi[3];
        cellRange(i, lo, hi);
        bool big = false;
        for (int a = 0; a < 3; a++) {
            if (hi[a] - lo[a] > 2) big = true;
        }
        if (big) continue;
        for (int z = lo[2]; z <= hi[2]; z++) {
            for (int y = lo[1]; y <= hi[1]; y++) {
                for (int x = lo[0]; x <= hi[0]; x++) {
                    int ci = (z * w.gy + y) * w.gx + x;
                    w.cellTris[size_t(cursor[size_t(ci)]++)] = int(i);
                }
            }
        }
    }
    w.mark.assign(triCount, 0);
    w.stamp = 0;
}

}  // namespace

bool rayWorld(const World& w, const float o[3], const float d[3], float maxDist, float& outT) {
    float best = maxDist;
    bool hit = false;
    const size_t n = w.tris.size() / 9;
    const float* T = w.tris.data();
    const float* MN = w.triMin.data();
    const float* MX = w.triMax.data();
    for (size_t i = 0; i < n; i++) {
        // Slab test against the triangle AABB.
        float t0 = 0.0f, t1 = best;
        bool skip = false;
        for (int a = 0; a < 3; a++) {
            float da = d[a];
            float lo = MN[i * 3 + size_t(a)] - 0.01f;
            float hi = MX[i * 3 + size_t(a)] + 0.01f;
            if (std::fabs(da) < 1e-9f) {
                if (o[a] < lo || o[a] > hi) {
                    skip = true;
                    break;
                }
            } else {
                float inv = 1.0f / da;
                float ta = (lo - o[a]) * inv;
                float tb = (hi - o[a]) * inv;
                if (ta > tb) std::swap(ta, tb);
                if (ta > t0) t0 = ta;
                if (tb < t1) t1 = tb;
                if (t0 > t1) {
                    skip = true;
                    break;
                }
            }
        }
        if (skip) continue;
        const float* a3 = T + i * 9;
        float e1[3] = {a3[3] - a3[0], a3[4] - a3[1], a3[5] - a3[2]};
        float e2[3] = {a3[6] - a3[0], a3[7] - a3[1], a3[8] - a3[2]};
        float pv[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2],
                       d[0] * e2[1] - d[1] * e2[0]};
        float det = e1[0] * pv[0] + e1[1] * pv[1] + e1[2] * pv[2];
        if (std::fabs(det) < 1e-9f) continue;
        float invDet = 1.0f / det;
        float tv[3] = {o[0] - a3[0], o[1] - a3[1], o[2] - a3[2]};
        float u = (tv[0] * pv[0] + tv[1] * pv[1] + tv[2] * pv[2]) * invDet;
        if (u < -1e-4f || u > 1.0001f) continue;
        float qv[3] = {tv[1] * e1[2] - tv[2] * e1[1], tv[2] * e1[0] - tv[0] * e1[2],
                       tv[0] * e1[1] - tv[1] * e1[0]};
        float v = (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]) * invDet;
        if (v < -1e-4f || u + v > 1.0001f) continue;
        float t = (e2[0] * qv[0] + e2[1] * qv[1] + e2[2] * qv[2]) * invDet;
        if (t > 0.01f && t < best) {
            best = t;
            hit = true;
        }
    }
    outT = best;
    return hit;
}

void init(World& w, const ue1::Geometry& g) {
    w = World();
    w.title = g.levelTitle;

    // Collision triangles from the world BSP render geometry (positions only).
    const size_t triCount = g.vertices.size() / 18;
    w.tris.resize(triCount * 9);
    w.triMin.resize(triCount * 3);
    w.triMax.resize(triCount * 3);
    for (size_t i = 0; i < triCount; i++) {
        const float* v = &g.vertices[i * 18];
        for (int k = 0; k < 3; k++) {
            w.tris[i * 9 + size_t(k)] = v[k];
            w.tris[i * 9 + 3 + size_t(k)] = v[6 + k];
            w.tris[i * 9 + 6 + size_t(k)] = v[12 + k];
        }
        for (int a = 0; a < 3; a++) {
            float lo = w.tris[i * 9 + size_t(a)];
            float hi = lo;
            float b = w.tris[i * 9 + 3 + size_t(a)];
            float c = w.tris[i * 9 + 6 + size_t(a)];
            if (b < lo) lo = b;
            if (c < lo) lo = c;
            if (b > hi) hi = b;
            if (c > hi) hi = c;
            w.triMin[i * 3 + size_t(a)] = lo;
            w.triMax[i * 3 + size_t(a)] = hi;
        }
    }
    buildGrid(w);

    w.startPos[0] = g.startPos[0];
    w.startPos[1] = g.startPos[1];
    w.startPos[2] = g.startPos[2] - kEyeHeight;
    w.startYaw = g.startYaw;
    w.startPitch = g.startPitch;

    for (const auto& a : g.actors) {
        if (a.cls == "ItemSpawner") {
            Pickup p;
            p.x = a.x;
            p.y = a.y;
            p.z = a.z;
            p.name = a.item.empty() ? "Item" : a.item;
            if (p.name == "HealthPowerUp") p.kind = 0;
            else if (p.name == "FlameThrower") p.kind = 2;
            else if (p.name == "ShotGun" || p.name == "RocketLauncher" || p.name == "LightningGun" ||
                     p.name == "FreezeGun" || p.name == "Nuker") p.kind = 1;
            else p.kind = 3;
            w.pickups.push_back(p);
            continue;
        }
        int kind = -1;
        const bool isGen = a.cls == "AlienGenerator";
        if (isGen) {
            if (!monsterKind(a.item, kind)) continue;
        } else {
            if (!monsterKind(a.cls, kind)) continue;
        }
        Enemy e;
        e.kind = kind;
        e.hx = a.x;
        e.hy = a.y;
        e.hz = a.z - 40.0f;
        e.hp = e.maxHp = enemyHp(kind);
        w.enemies.push_back(e);
    }
    w.enemyTotal = int(w.enemies.size());
    restart(w);
}

void restart(World& w) {
    for (int k = 0; k < 3; k++) {
        w.pos[k] = w.startPos[k];
        w.vel[k] = 0.0f;
    }
    w.yaw = w.startYaw;
    w.pitch = w.startPitch;
    w.grounded = false;
    w.jumpHeld = false;
    w.hp = w.maxHp;
    w.ammo = 0;
    w.weapon = 0;
    w.score = 0;
    w.kills = 0;
    w.dead = false;
    w.cleared = false;
    w.deadTimer = 0.0f;
    w.clearTimer = 0.0f;
    w.fireCd = 0.0f;
    w.muzzle = 0.0f;
    w.hurtFlash = 0.0f;
    w.bob = 0.0f;
    w.message.clear();
    w.msgTime = 0.0f;
    w.rng = 0x12345u;
    w.bolts.clear();
    w.tracers.clear();
    for (auto& e : w.enemies) {
        e.x = e.hx;
        e.y = e.hy;
        e.z = e.hz;
        e.vz = 0.0f;
        e.hp = e.maxHp;
        e.alive = true;
        e.hurt = 0.0f;
        e.spawn = 0.0f;
        e.fireCd = 1.2f + 0.8f * rand01(w);
    }
    for (auto& p : w.pickups) p.taken = false;
}

void step(World& w, const Input& in, float dt) {
    if (dt > 0.05f) dt = 0.05f;
    if (dt <= 0.0f) return;

    w.muzzle = std::max(0.0f, w.muzzle - dt);
    w.hurtFlash = std::max(0.0f, w.hurtFlash - dt);
    w.fireCd = std::max(0.0f, w.fireCd - dt);
    if (w.msgTime > 0.0f) w.msgTime = std::max(0.0f, w.msgTime - dt);
    for (size_t i = 0; i < w.tracers.size();) {
        w.tracers[i].life -= dt;
        if (w.tracers[i].life <= 0.0f) {
            w.tracers[i] = w.tracers.back();
            w.tracers.pop_back();
        } else {
            i++;
        }
    }

    const bool altEdge = in.alt && !w.altHeld;
    w.altHeld = in.alt;
    if (altEdge) {
        restart(w);
        return;
    }

    w.yaw += in.lookX * 1.1f;
    w.pitch -= in.lookY * 1.1f;
    if (w.pitch > 1.45f) w.pitch = 1.45f;
    if (w.pitch < -1.45f) w.pitch = -1.45f;

    if (w.dead) {
        updateBolts(w, dt);
        w.deadTimer -= dt;
        if (w.deadTimer <= 0.0f) restart(w);
        return;
    }
    if (w.cleared) {
        w.clearTimer += dt;
        updateBolts(w, dt);
        if (in.fire && w.clearTimer > 0.6f) restart(w);
        return;
    }

    if (in.jump && !w.jumpHeld && w.grounded) {
        w.vel[2] = kJumpSpeed;
        w.grounded = false;
    }
    w.jumpHeld = in.jump;

    // Horizontal wish velocity from the stick, relative to yaw.
    const float cy = std::cos(w.yaw), sy = std::sin(w.yaw);
    const float fwdAmt = -in.moveY, strafeAmt = in.moveX;
    float wishX = cy * fwdAmt - sy * strafeAmt;
    float wishY = sy * fwdAmt + cy * strafeAmt;
    float wl = std::sqrt(wishX * wishX + wishY * wishY);
    if (wl > 1.0f) {
        wishX /= wl;
        wishY /= wl;
        wl = 1.0f;
    }
    w.vel[0] = wishX * kMoveSpeed;
    w.vel[1] = wishY * kMoveSpeed;
    if (wl > 0.1f && w.grounded) w.bob += dt * 9.0f;

    int steps = int(std::ceil(dt / 0.011f));
    if (steps < 1) steps = 1;
    if (steps > 8) steps = 8;
    const float sdt = dt / float(steps);
    for (int s = 0; s < steps; s++) {
        if (w.grounded && w.vel[2] <= 0.0f) w.vel[2] = 0.0f;
        w.vel[2] -= kGravity * sdt;
        if (w.vel[2] < -2500.0f) w.vel[2] = -2500.0f;
        w.pos[0] += w.vel[0] * sdt;
        w.pos[1] += w.vel[1] * sdt;
        w.pos[2] += w.vel[2] * sdt;
        bool grounded = false;
        resolveCapsule(w, w.pos, grounded);
        if (grounded) {
            w.grounded = true;
            if (w.vel[2] < 0.0f) w.vel[2] = 0.0f;
        } else {
            w.grounded = false;
        }
    }
    if (!w.grounded) {
        // Ground probe: path straight down from just above the feet. This
        // keeps the player grounded on slopes and small step edges.
        float o[3] = {w.pos[0], w.pos[1], w.pos[2] + 8.0f};
        float down[3] = {0.0f, 0.0f, -1.0f};
        float t = 0.0f;
        if (rayWorld(w, o, down, 14.0f, t)) {
            w.grounded = true;
            if (w.vel[2] < 0.0f) w.vel[2] = 0.0f;
        }
    }
    if (w.pos[2] < -4000.0f) {
        // Fell out of the map: back to the start.
        w.pos[0] = w.startPos[0];
        w.pos[1] = w.startPos[1];
        w.pos[2] = w.startPos[2];
        w.vel[2] = 0.0f;
    }

    if (in.fire && w.fireCd <= 0.0f) fireWeapon(w);

    const float pc[3] = {w.pos[0], w.pos[1], w.pos[2] + 44.0f};
    for (auto& p : w.pickups) {
        if (p.taken) continue;
        float dx = p.x - pc[0], dy = p.y - pc[1], dz = p.z - pc[2];
        if (dx * dx + dy * dy + dz * dz < 105.0f * 105.0f) {
            p.taken = true;
            if (p.kind == 0) {
                w.hp = std::min(w.maxHp, w.hp + 25);
                w.score += 10;
                setMessage(w, "Picked up Health");
            } else if (p.kind == 1) {
                w.weapon = 1;
                w.ammo += 30;
                w.score += 20;
                setMessage(w, "Picked up " + p.name);
            } else if (p.kind == 2) {
                w.weapon = 2;
                w.ammo += 60;
                w.score += 25;
                setMessage(w, "Picked up " + p.name);
            } else {
                w.score += 50;
                setMessage(w, "Picked up " + p.name);
            }
        }
    }

    updateEnemies(w, dt);
    updateBolts(w, dt);
}

std::string hudLine(const World& w) {
    char buf[320];
    const char* wn = w.weapon == 0 ? "Blaster" : w.weapon == 1 ? "ShotGun" : "FlameThrower";
    const char* title = w.title.empty() ? "MAP" : w.title.c_str();
    if (w.dead) {
        snprintf(buf, sizeof(buf), "YOU DIED  HP 0/%d  KILLS %d/%d  SCORE %d  |  %s", w.maxHp,
                 w.kills, w.enemyTotal, w.score, title);
    } else if (w.cleared) {
        snprintf(buf, sizeof(buf),
                 "LEVEL CLEAR  SCORE %d  KILLS %d/%d  HP %d/%d  |  tap FIRE to restart",
                 w.score, w.kills, w.enemyTotal, w.hp, w.maxHp);
    } else {
        char weapon[48];
        if (w.weapon == 0) snprintf(weapon, sizeof(weapon), "%s inf", wn);
        else snprintf(weapon, sizeof(weapon), "%s %d", wn, w.ammo);
        int n = snprintf(buf, sizeof(buf), "HP %d/%d  %s  KILLS %d/%d  SCORE %d  |  %s",
                         w.hp, w.maxHp, weapon, w.kills, w.enemyTotal, w.score, title);
        if (w.msgTime > 0.0f && !w.message.empty() && n > 0 && n < int(sizeof(buf)) - 8) {
            snprintf(buf + n, sizeof(buf) - size_t(n), "  |  %s", w.message.c_str());
        }
    }
    return buf;
}

}  // namespace play
