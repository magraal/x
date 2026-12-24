// ue1.cpp: clean-room Unreal Engine 1 (X-COM: Enforcer, package version 69)
// map and texture reader. See ue1.h.
#include "ue1.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>

namespace ue1 {
namespace {

struct Reader {
    const uint8_t* d = nullptr;
    size_t n = 0;
    size_t p = 0;

    Reader() = default;
    Reader(const uint8_t* data, size_t size, size_t pos = 0) : d(data), n(size), p(pos) {}

    bool ok(size_t need) const { return p + need <= n; }
    uint8_t u8() {
        if (!ok(1)) { p = n; return 0; }
        return d[p++];
    }
    uint16_t u16() {
        if (!ok(2)) { p = n; return 0; }
        uint16_t v = uint16_t(d[p]) | (uint16_t(d[p + 1]) << 8);
        p += 2;
        return v;
    }
    int16_t i16() { return int16_t(u16()); }
    uint32_t u32() {
        if (!ok(4)) { p = n; return 0; }
        uint32_t v = uint32_t(d[p]) | (uint32_t(d[p + 1]) << 8) | (uint32_t(d[p + 2]) << 16) |
                     (uint32_t(d[p + 3]) << 24);
        p += 4;
        return v;
    }
    int32_t i32() { return int32_t(u32()); }
    uint64_t u64() {
        uint64_t lo = u32();
        uint64_t hi = u32();
        return lo | (hi << 32);
    }
    float f32() {
        uint32_t v = u32();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    // Compact index: sign+magnitude, variable length (1 to 5 bytes).
    int32_t ci() {
        uint8_t b0 = u8();
        bool neg = (b0 & 0x80) != 0;
        uint32_t val = b0 & 0x3f;
        if (b0 & 0x40) {
            uint8_t b = u8();
            val |= uint32_t(b & 0x7f) << 6;
            if (b & 0x80) {
                b = u8();
                val |= uint32_t(b & 0x7f) << 13;
                if (b & 0x80) {
                    b = u8();
                    val |= uint32_t(b & 0x7f) << 20;
                    if (b & 0x80) {
                        b = u8();
                        val |= uint32_t(b) << 27;
                    }
                }
            }
        }
        int32_t v = int32_t(val);
        return neg ? -v : v;
    }
};

std::string lower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    }
    return s;
}

struct Import {
    int classPkg = 0;
    int className = 0;
    int pkgIdx = 0;
    int objName = 0;
};

struct Export {
    int cls = 0;
    int super = 0;
    int pkg = 0;
    int nameIdx = 0;
    uint32_t flags = 0;
    int size = 0;
    int off = 0;
};

// A parsed package held in memory.
struct Package {
    std::vector<uint8_t> bytes;
    uint32_t version = 0;
    std::vector<std::string> names;
    std::vector<Import> imports;
    std::vector<Export> exports;
    bool ok = false;
    std::string error;

    const std::string& name(int i) const {
        static const std::string none = "None";
        if (i < 0 || i >= int(names.size())) return none;
        return names[i];
    }
    // Object reference: >0 export, <0 import, 0 none.
    std::string objName(int idx) const {
        if (idx > 0 && idx - 1 < int(exports.size())) return name(exports[idx - 1].nameIdx);
        if (idx < 0 && -idx - 1 < int(imports.size())) return name(imports[-idx - 1].objName);
        return "None";
    }
    std::string classNameOf(int exportIdx) const {
        if (exportIdx < 0 || exportIdx >= int(exports.size())) return "None";
        return objName(exports[exportIdx].cls);
    }
    // Import package chain: returns the outermost imported package name
    // that holds the given import entry.
    std::string importPackage(int idx) const {
        if (idx < 0 || idx >= int(imports.size())) return std::string();
        std::string pkg;
        int cur = imports[size_t(idx)].pkgIdx;
        for (int depth = 0; depth < 8 && cur != 0; depth++) {
            if (cur < 0 && -cur - 1 < int(imports.size())) {
                const Import& imp = imports[size_t(-cur - 1)];
                pkg = name(imp.objName);
                cur = imp.pkgIdx;
            } else {
                break;
            }
        }
        return pkg;
    }

    bool load(const std::string& path) {
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) {
            error = "cannot open " + path;
            return false;
        }
        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (sz <= 36) {
            std::fclose(f);
            error = "file too small: " + path;
            return false;
        }
        bytes.resize(size_t(sz));
        size_t got = std::fread(bytes.data(), 1, size_t(sz), f);
        std::fclose(f);
        if (got != size_t(sz)) {
            error = "short read: " + path;
            return false;
        }
        Reader r(bytes.data(), bytes.size());
        uint32_t sig = r.u32();
        if (sig != 0x9E2A83C1u) {
            error = "bad package signature in " + path;
            return false;
        }
        version = r.u32();
        r.u32();  // package flags
        int nameCount = r.i32();
        int nameOff = r.i32();
        int exportCount = r.i32();
        int exportOff = r.i32();
        int importCount = r.i32();
        int importOff = r.i32();
        if (nameCount < 0 || nameCount > 200000 || exportCount < 0 || exportCount > 200000 ||
            importCount < 0 || importCount > 200000) {
            error = "bad header counts in " + path;
            return false;
        }
        // Name table: u8 length (with null), string, u32 flags.
        names.clear();
        names.reserve(size_t(nameCount));
        r.p = size_t(nameOff);
        for (int i = 0; i < nameCount; i++) {
            uint8_t len = r.u8();
            std::string s;
            s.reserve(len);
            for (int k = 0; k < int(len); k++) {
                uint8_t c = r.u8();
                if (c != 0) s.push_back(char(c));
            }
            r.u32();  // object flags
            names.push_back(s);
        }
        // Import table.
        imports.clear();
        imports.reserve(size_t(importCount));
        r.p = size_t(importOff);
        for (int i = 0; i < importCount; i++) {
            Import imp;
            imp.classPkg = r.ci();
            imp.className = r.ci();
            imp.pkgIdx = r.i32();
            imp.objName = r.ci();
            imports.push_back(imp);
        }
        // Export table.
        exports.clear();
        exports.reserve(size_t(exportCount));
        r.p = size_t(exportOff);
        for (int i = 0; i < exportCount; i++) {
            Export e;
            e.cls = r.ci();
            e.super = r.ci();
            e.pkg = r.i32();
            e.nameIdx = r.ci();
            e.flags = r.u32();
            e.size = r.ci();
            e.off = r.ci();
            exports.push_back(e);
        }
        if (r.p > bytes.size() + 8) {
            error = "table overrun in " + path;
            return false;
        }
        ok = true;
        return true;
    }
};

// One tagged property header.
struct Tag {
    int nameIdx = 0;
    int type = 0;
    int size = 0;
    bool isArray = false;
    bool boolValue = false;
    int strucIdx = 0;
    size_t valPos = 0;
};

// Reads the next tagged property. Returns false at the "None" terminator.
bool nextTag(const Package& pkg, Reader& r, size_t end, Tag& t) {
    t = Tag();
    if (r.p >= end) return false;
    int nameIdx = r.ci();
    if (nameIdx <= 0 || nameIdx >= int(pkg.names.size())) return false;
    if (r.p >= end) return false;
    t.nameIdx = nameIdx;
    uint8_t info = r.u8();
    t.isArray = (info & 0x80) != 0;
    t.type = info & 0x0f;
    int code = (info >> 4) & 7;
    if (t.type == 10) t.strucIdx = r.ci();
    if (code < 5) {
        static const int sizes[5] = {1, 2, 4, 12, 16};
        t.size = sizes[code];
    } else if (code == 5) {
        t.size = r.u8();
    } else if (code == 6) {
        t.size = r.u16();
    } else {
        t.size = r.i32();
    }
    if (t.type == 3) {
        t.boolValue = t.isArray;
    } else if (t.isArray) {
        uint8_t b = r.u8();
        if (b >= 128) {
            uint8_t b2 = r.u8();
            (void)b2;
            if (b & 0x40) {
                r.u8();
                r.u8();
            }
        }
    }
    t.valPos = r.p;
    if (r.p + size_t(t.size) > end || t.size < 0) return false;
    r.p += size_t(t.size);
    return true;
}

// Walks the tagged property list starting at pos. Returns the offset just
// after the "None" terminator, or pos unchanged when the list is not valid.
size_t skipProps(const Package& pkg, size_t pos, size_t end) {
    Reader r(pkg.bytes.data(), pkg.bytes.size(), pos);
    for (int guard = 0; guard < 4096; guard++) {
        if (r.p >= end) return pos;
        size_t save = r.p;
        int nameIdx = r.ci();
        if (nameIdx == 0) return r.p;
        if (nameIdx < 0 || nameIdx >= int(pkg.names.size())) return pos;
        r.p = save;
        Tag t;
        if (!nextTag(pkg, r, end, t)) return pos;
        (void)t;
    }
    return pos;
}

// Actor exports in a map start with a state frame before their properties:
// Node (index), StateNode (index), ProbeMask (u64), LatentAction (i32),
// and a code offset (index) when Node != 0.
size_t actorPropsStart(const Package& pkg, const Export& e) {
    Reader r(pkg.bytes.data(), pkg.bytes.size(), size_t(e.off));
    int node = r.ci();
    r.ci();     // StateNode
    r.u64();    // ProbeMask
    r.i32();    // LatentAction
    if (node != 0) r.ci();  // code offset
    return r.p;
}

}  // namespace

bool loadMap(const std::string& mapPath, Geometry& out, std::string& err) {
    out = Geometry();
    Package pkg;
    if (!pkg.load(mapPath)) {
        err = pkg.error;
        return false;
    }
    // The world BSP is the largest Model export in the map.
    int worldIdx = -1;
    int worldSize = -1;
    for (int i = 0; i < int(pkg.exports.size()); i++) {
        if (pkg.classNameOf(i) == "Model" && pkg.exports[i].size > worldSize) {
            worldSize = pkg.exports[i].size;
            worldIdx = i;
        }
    }
    if (worldIdx < 0) {
        err = "no Model export found (is this an Enforcer .xcm map?)";
        return false;
    }
    const Export& me = pkg.exports[worldIdx];
    const size_t end = size_t(me.off) + size_t(me.size);
    if (end > pkg.bytes.size()) {
        err = "world model export out of range";
        return false;
    }
    // Tagged properties (usually just the "None" terminator).
    size_t pos = skipProps(pkg, size_t(me.off), end);
    Reader r(pkg.bytes.data(), pkg.bytes.size(), pos);

    // Bounds: FBox (two vectors and a validity byte) then a bounding sphere.
    for (int i = 0; i < 6; i++) r.f32();
    r.u8();
    for (int i = 0; i < 3; i++) r.f32();
    r.f32();

    // TArray<FVector> Vectors, Points.
    auto readVectors = [&](std::vector<float>& dst, int& count) {
        count = r.ci();
        if (count < 0 || count > 400000 || !r.ok(size_t(count) * 12)) return false;
        dst.resize(size_t(count) * 3);
        for (int i = 0; i < count * 3; i++) dst[size_t(i)] = r.f32();
        return true;
    };
    std::vector<float> vectors, points;
    int nVectors = 0, nPoints = 0;
    if (!readVectors(vectors, nVectors) || !readVectors(points, nPoints)) {
        err = "bad vector or point table in world model";
        return false;
    }

    struct Node {
        int vp, surf, nv;
        int flags;
    };
    struct Surf {
        int tex;
        uint32_t pf;
        int base, vn, vu, vv;
    };
    struct Vert {
        int vertex;
    };

    int nNodes = r.ci();
    if (nNodes < 0 || nNodes > 200000) {
        err = "bad node count";
        return false;
    }
    std::vector<Node> nodes;
    nodes.reserve(size_t(nNodes));
    for (int i = 0; i < nNodes; i++) {
        for (int k = 0; k < 4; k++) r.f32();  // plane
        r.u64();                               // zone mask
        uint8_t nodeFlags = r.u8();
        int vp = r.ci();
        int surf = r.ci();
        r.ci();  // front
        r.ci();  // back
        r.ci();  // plane
        r.ci();  // collision bound
        r.ci();  // render bound
        r.ci();  // zone 0
        r.ci();  // zone 1
        int nv = r.u8();
        r.i32();  // leaf 0
        r.i32();  // leaf 1
        nodes.push_back(Node{vp, surf, nv, nodeFlags});
    }
    if (!r.ok(0) || r.p > end) {
        err = "node table overrun";
        return false;
    }

    int nSurfs = r.ci();
    if (nSurfs < 0 || nSurfs > 200000) {
        err = "bad surface count";
        return false;
    }
    std::vector<Surf> surfs;
    surfs.reserve(size_t(nSurfs));
    for (int i = 0; i < nSurfs; i++) {
        Surf s;
        s.tex = r.ci();
        s.pf = r.u32();
        s.base = r.ci();
        s.vn = r.ci();
        s.vu = r.ci();
        s.vv = r.ci();
        r.ci();  // light map
        r.ci();  // brush poly
        r.p += 4;  // PanU, PanV
        r.ci();  // actor
        surfs.push_back(s);
    }

    int nVerts = r.ci();
    if (nVerts < 0 || nVerts > 800000) {
        err = "bad vertex pool count";
        return false;
    }
    std::vector<Vert> verts;
    verts.reserve(size_t(nVerts));
    for (int i = 0; i < nVerts; i++) {
        int v = r.ci();
        r.ci();  // side
        verts.push_back(Vert{v});
    }
    if (r.p > end) {
        err = "world model parse overrun";
        return false;
    }
    if (nNodes == 0 || nSurfs == 0 || nPoints == 0) {
        err = "world model has no BSP geometry";
        return false;
    }

    out.nodeCount = nNodes;
    out.surfCount = nSurfs;
    out.vectorCount = nVectors;
    out.pointCount = nPoints;
    out.vertCount = nVerts;

    // Texture key -> index cache. Key is "package\x1fname" in lower case.
    std::map<std::string, int> texIndex;
    auto texSlot = [&](int texRef) -> int {
        if (texRef >= 0) return -1;  // embedded texture object: not handled
        int i = -texRef - 1;
        if (i < 0 || i >= int(pkg.imports.size())) return -1;
        const Import& imp = pkg.imports[size_t(i)];
        std::string texName = pkg.name(imp.objName);
        std::string pkgName = pkg.importPackage(i);
        if (pkgName.empty()) return -1;
        std::string key = lower(pkgName) + "\x1f" + lower(texName);
        auto it = texIndex.find(key);
        if (it != texIndex.end()) return it->second;
        int idx = int(out.textures.size());
        out.textures.push_back(Geometry::TexRef{pkgName, texName});
        texIndex[key] = idx;
        return idx;
    };

    // Fixed light for flat shading.
    const float lx = 0.35f, ly = -0.45f, lz = 0.82f;
    const float ll = std::sqrt(lx * lx + ly * ly + lz * lz);
    const float Lx = lx / ll, Ly = ly / ll, Lz = lz / ll;

    std::vector<float> scratch;   // per-polygon vertex data (6 floats each)
    for (int ni = 0; ni < nNodes; ni++) {
        const Node& nd = nodes[size_t(ni)];
        int nv = nd.nv;
        if (nv < 3 || nv > 64) continue;
        if (nd.surf < 0 || nd.surf >= nSurfs) continue;
        const Surf& s = surfs[size_t(nd.surf)];
        if (s.pf & 0x1u) continue;  // PF_Invisible
        if (s.vn < 0 || s.base < 0 || s.vu < 0 || s.vv < 0 || s.vn >= nVectors ||
            s.base >= nVectors || s.vu >= nVectors || s.vv >= nVectors) {
            continue;
        }
        const float* normal = &vectors[size_t(s.vn) * 3];
        const float* base = &vectors[size_t(s.base) * 3];
        const float* tu = &vectors[size_t(s.vu) * 3];
        const float* tv = &vectors[size_t(s.vv) * 3];
        float d = normal[0] * Lx + normal[1] * Ly + normal[2] * Lz;
        float shade = 0.55f + 0.45f * std::fabs(d);
        if (s.pf & 0x00400000u) shade = 1.0f;  // PF_Unlit

        scratch.clear();
        for (int k = 0; k < nv; k++) {
            int pool = nd.vp + k;
            if (pool < 0 || pool >= nVerts) break;
            int vi = verts[size_t(pool)].vertex;
            if (vi < 0 || vi >= nPoints) break;
            const float* P = &points[size_t(vi) * 3];
            float dx = P[0] - base[0], dy = P[1] - base[1], dz = P[2] - base[2];
            float u = dx * tu[0] + dy * tu[1] + dz * tu[2];
            float v = dx * tv[0] + dy * tv[1] + dz * tv[2];
            scratch.push_back(P[0]);
            scratch.push_back(P[1]);
            scratch.push_back(P[2]);
            scratch.push_back(u);
            scratch.push_back(-v);
            scratch.push_back(shade);
        }
        int vcount = int(scratch.size() / 6);
        if (vcount < 3) continue;

        int tex = texSlot(s.tex);
        // Continue the previous batch when it has the same texture.
        uint32_t first = uint32_t(out.vertices.size() / 6);
        if (!out.batches.empty() && out.batches.back().tex == tex &&
            out.batches.back().first + out.batches.back().count == first) {
            // extend
        } else {
            out.batches.push_back(Geometry::Batch{tex, first, 0});
        }
        // Fan triangulation.
        for (int k = 1; k + 1 < vcount; k++) {
            const float* a = &scratch[0];
            const float* b = &scratch[size_t(k) * 6];
            const float* c = &scratch[size_t(k + 1) * 6];
            out.vertices.insert(out.vertices.end(), a, a + 6);
            out.vertices.insert(out.vertices.end(), b, b + 6);
            out.vertices.insert(out.vertices.end(), c, c + 6);
            out.triCount++;
            out.batches.back().count += 3;
        }
        out.polyCount++;
    }

    // Drop empty batches.
    out.batches.erase(std::remove_if(out.batches.begin(), out.batches.end(),
                                     [](const Geometry::Batch& b) { return b.count == 0; }),
                      out.batches.end());

    // Player start: first PlayerStart export with Location and Rotation.
    for (int i = 0; i < int(pkg.exports.size()) && !out.hasStart; i++) {
        if (pkg.classNameOf(i) != "PlayerStart") continue;
        const Export& e = pkg.exports[i];
        size_t eEnd = size_t(e.off) + size_t(e.size);
        if (eEnd > pkg.bytes.size()) continue;
        size_t propsPos = actorPropsStart(pkg, e);
        Reader pr(pkg.bytes.data(), pkg.bytes.size(), propsPos);
        float loc[3] = {0, 0, 0};
        int32_t rot[3] = {0, 0, 0};
        bool haveLoc = false, haveRot = false;
        for (int guard = 0; guard < 512; guard++) {
            Tag t;
            if (!nextTag(pkg, pr, eEnd, t)) break;
            const std::string& name = pkg.name(t.nameIdx);
            if (name == "Location" && t.size == 12) {
                Reader vr(pkg.bytes.data(), pkg.bytes.size(), t.valPos);
                for (int k = 0; k < 3; k++) loc[k] = vr.f32();
                haveLoc = true;
            } else if (name == "Rotation" && t.size == 12) {
                Reader vr(pkg.bytes.data(), pkg.bytes.size(), t.valPos);
                for (int k = 0; k < 3; k++) rot[k] = vr.i32();
                haveRot = true;
            }
        }
        if (haveLoc && haveRot) {
            out.hasStart = true;
            const float kDeg = 2.0f * 3.14159265358979f / 65536.0f;
            out.startPos[0] = loc[0];
            out.startPos[1] = loc[1];
            out.startPos[2] = loc[2] + 64.0f;  // eye height above the marker
            out.startPitch = float(rot[0]) * kDeg;
            out.startYaw = float(rot[1]) * kDeg;
        }
    }

    // Gameplay actors and level title. Only the classes the play mode uses
    // are parsed; every other export stays untouched.
    auto isMonster = [](const std::string& c) {
        static const char* kNames[] = {
            "Sectoid", "SnakeMan", "Cyberdisc", "Reaper", "Chrysalid", "Muton",
            "ArmoredDrone", "RepairBot", "Basilisk", "CyberDiscLarge", "CyberAscidian",
            "Sectopod", "ReaperBoss", "WingedTerror", "Silverback"};
        for (const char* n : kNames) {
            if (c == n) return true;
        }
        return false;
    };
    for (int i = 0; i < int(pkg.exports.size()); i++) {
        const std::string cls = pkg.classNameOf(i);
        const bool monster = isMonster(cls);
        const bool spawner = cls == "ItemSpawner";
        const bool generator = cls == "AlienGenerator";
        const bool info = cls == "LevelInfo";
        if (!monster && !spawner && !generator && !info) continue;
        const Export& e = pkg.exports[i];
        size_t eEnd = size_t(e.off) + size_t(e.size);
        if (eEnd > pkg.bytes.size()) continue;
        size_t propsPos = actorPropsStart(pkg, e);
        Reader pr(pkg.bytes.data(), pkg.bytes.size(), propsPos);
        float loc[3] = {0, 0, 0};
        int32_t rot[3] = {0, 0, 0};
        bool haveLoc = false, haveRot = false;
        int itemRef = 0;
        bool haveItem = false;
        int extraRef = 0;
        bool haveExtra = false;
        std::string title;
        for (int guard = 0; guard < 512; guard++) {
            Tag t;
            if (!nextTag(pkg, pr, eEnd, t)) break;
            const std::string& name = pkg.name(t.nameIdx);
            if (name == "Location" && t.size == 12) {
                Reader vr(pkg.bytes.data(), pkg.bytes.size(), t.valPos);
                for (int k = 0; k < 3; k++) loc[k] = vr.f32();
                haveLoc = true;
            } else if (name == "Rotation" && t.size == 12) {
                Reader vr(pkg.bytes.data(), pkg.bytes.size(), t.valPos);
                for (int k = 0; k < 3; k++) rot[k] = vr.i32();
                haveRot = true;
            } else if (t.type == 5 &&
                       (name == "ItemName" || name == "prototype" || name == "ExtraTypes")) {
                // Object reference stored as a compact index (positive export,
                // negative import). ExtraTypes is an array of object references;
                // its first element is read.
                Reader vr(pkg.bytes.data(), pkg.bytes.size(), t.valPos);
                int ref = vr.ci();
                if (name == "ItemName") {
                    itemRef = ref;
                    haveItem = true;
                } else if (name == "prototype") {
                    if (!haveItem) {
                        itemRef = ref;
                        haveItem = true;
                    }
                } else if (!haveExtra) {
                    extraRef = ref;
                    haveExtra = true;
                }
            } else if (info && name == "Title" && t.type == 13) {
                // FString: compact-index length, then characters (null padded).
                Reader vr(pkg.bytes.data(), pkg.bytes.size(), t.valPos);
                int len = vr.ci();
                if (len > 0 && len < 512 && vr.ok(size_t(len))) {
                    title.clear();
                    for (int k = 0; k < len; k++) {
                        char c = char(vr.u8());
                        if (c != 0) title.push_back(c);
                    }
                }
            }
        }
        if (info) {
            if (!title.empty()) out.levelTitle = title;
            continue;
        }
        if (!haveLoc) continue;
        if (generator && !haveItem && haveExtra) {
            // Many generators leave prototype empty and list types in ExtraTypes.
            itemRef = extraRef;
            haveItem = true;
        }
        Geometry::Actor a;
        a.cls = cls;
        a.name = pkg.name(e.nameIdx);
        a.item = haveItem ? pkg.objName(itemRef) : std::string();
        a.x = loc[0];
        a.y = loc[1];
        a.z = loc[2];
        if (haveRot) {
            const float kDeg = 2.0f * 3.14159265358979f / 65536.0f;
            a.yaw = float(rot[1]) * kDeg;
        }
        out.actors.push_back(a);
    }

    err.clear();
    return true;
}

// Reads one texture export from an already parsed utx package.
namespace {

struct DecodedTex {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
};

bool decodeTextureInPackage(const Package& pkg, const std::string& texName, DecodedTex& out) {
    std::string want = lower(texName);
    for (int i = 0; i < int(pkg.exports.size()); i++) {
        const std::string cls = pkg.classNameOf(i);
        bool isTex = cls == "Texture" || cls == "FireTexture" || cls == "WaterTexture" ||
                     cls == "WaveTexture" || cls == "IceTexture" || cls == "FractalTexture" ||
                     cls == "ScriptedTexture";
        if (!isTex) continue;
        if (lower(pkg.name(pkg.exports[i].nameIdx)) != want) continue;
        const Export& e = pkg.exports[i];
        size_t end = size_t(e.off) + size_t(e.size);
        if (end > pkg.bytes.size()) return false;

        // Tagged properties.
        Reader r(pkg.bytes.data(), pkg.bytes.size(), size_t(e.off));
        int format = 0;  // 0 = TEXF_P8 (default when the tag is absent)
        bool masked = false;
        int paletteRef = 0;
        bool havePalette = false;
        for (int guard = 0; guard < 512; guard++) {
            Tag t;
            if (!nextTag(pkg, r, end, t)) break;
            const std::string& name = pkg.name(t.nameIdx);
            Reader vr(pkg.bytes.data(), pkg.bytes.size(), t.valPos);
            if (name == "Format" && t.size == 1) {
                format = vr.u8();
            } else if (name == "bMasked") {
                masked = t.boolValue;
            } else if (name == "Palette") {
                paletteRef = vr.ci();
                havePalette = true;
            }
        }
        if (format != 0) return false;  // only P8 textures are decoded

        // Mip table. Observed layout: a 14-byte prelude (byte 0 = 0x22, last
        // byte = mip count) then per mip: SeekPos(i32), Count(index),
        // Data[Count], USize(i32), VSize(i32), UBits, VBits.
        // Some packages use a 1-byte prelude instead.
        int mw = 0, mh = 0;
        const uint8_t* mdata = nullptr;
        int mcount = 0;
        for (int pre : {14, 1}) {
            size_t p = r.p + size_t(pre);
            if (p >= end) continue;
            Reader mr(pkg.bytes.data(), pkg.bytes.size(), p);
            bool good = true;
            int mips = 0;
            int firstW = 0, firstH = 0, firstCount = 0;
            const uint8_t* firstData = nullptr;
            while (mr.p < end) {
                if (end - mr.p < 4) { good = false; break; }
                mr.i32();  // SeekPos: absolute file offset of data end
                int cnt = mr.ci();
                if (cnt < 0 || size_t(cnt) > end - mr.p) { good = false; break; }
                const uint8_t* data = pkg.bytes.data() + mr.p;
                mr.p += size_t(cnt);
                if (end - mr.p < 10) { good = false; break; }
                int us = mr.i32();
                int vs = mr.i32();
                uint8_t ub = mr.u8();
                uint8_t vb = mr.u8();
                (void)vb;
                if (us < 1 || vs < 1 || us > 4096 || vs > 4096 || (1 << ub) != us) {
                    good = false;
                    break;
                }
                if (mips == 0) {
                    firstW = us;
                    firstH = vs;
                    firstCount = cnt;
                    firstData = data;
                }
                mips++;
            }
            if (good && mr.p == end && mips > 0) {
                mw = firstW;
                mh = firstH;
                mdata = firstData;
                mcount = firstCount;
                break;
            }
        }
        if (!mdata || mw <= 0 || mh <= 0 || mcount < mw * mh) return false;

        // Palette: 256 colors in B, G, R, A order.
        uint8_t pal[256][4];
        for (int k = 0; k < 256; k++) {
            pal[k][0] = pal[k][1] = pal[k][2] = uint8_t(k);
            pal[k][3] = 255;
        }
        if (havePalette && paletteRef > 0 && paletteRef - 1 < int(pkg.exports.size())) {
            const Export& pe = pkg.exports[size_t(paletteRef - 1)];
            size_t peEnd = size_t(pe.off) + size_t(pe.size);
            if (peEnd <= pkg.bytes.size()) {
                Reader pr(pkg.bytes.data(), pkg.bytes.size(), size_t(pe.off));
                pr.ci();  // header value (observed: 2)
                int n = pr.ci();
                if (n > 0 && n <= 256 && pr.p + size_t(n) * 4 <= peEnd) {
                    for (int k = 0; k < n; k++) {
                        uint8_t b = pr.u8();
                        uint8_t g = pr.u8();
                        uint8_t r = pr.u8();
                        uint8_t a = pr.u8();
                        pal[k][0] = r;
                        pal[k][1] = g;
                        pal[k][2] = b;
                        pal[k][3] = a;
                    }
                }
            }
        }

        out.w = mw;
        out.h = mh;
        out.rgba.resize(size_t(mw) * size_t(mh) * 4);
        const size_t px = size_t(mw) * size_t(mh);
        for (size_t k = 0; k < px; k++) {
            uint8_t idx = mdata[k];
            uint8_t r8 = pal[idx][0], g8 = pal[idx][1], b8 = pal[idx][2], a8 = pal[idx][3];
            if (masked && idx == 0) {
                r8 = g8 = b8 = 0;
                a8 = 0;
            }
            out.rgba[k * 4 + 0] = r8;
            out.rgba[k * 4 + 1] = g8;
            out.rgba[k * 4 + 2] = b8;
            out.rgba[k * 4 + 3] = a8;
        }
        return true;
    }
    return false;
}

}  // namespace

bool decodeTexture(const std::string& utxPath, const std::string& texName,
                   std::vector<uint8_t>& rgba, int& w, int& h, std::string& err) {
    Package pkg;
    if (!pkg.load(utxPath)) {
        err = pkg.error;
        return false;
    }
    DecodedTex t;
    if (!decodeTextureInPackage(pkg, texName, t)) {
        err = "texture not decoded: " + texName;
        return false;
    }
    rgba.swap(t.rgba);
    w = t.w;
    h = t.h;
    return true;
}

}  // namespace ue1
