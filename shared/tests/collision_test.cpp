#include "lu/brick/collision.h"
#include "gamebryo/nif/nif_reader.h"
#include "havok/reader/hkx_reader.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace lu::brick;

namespace {
void check(bool ok, const char* problem) {
    if (!ok) throw std::runtime_error(problem);
}

Mesh panel(float left, float right) {
    Mesh mesh;
    for (float x : {left, right})
        for (float y : {-1.f, 1.f})
            mesh.vertices.push_back(Vertex{{x,y,0}});
    mesh.indices = {0,2,3, 0,3,1};
    return mesh;
}

// Intersect a line through (x,0) parallel to Z against the decoded wall.
bool blocked(const Hkx::ShapeInfo& shape, float x) {
    const auto& vertices = shape.planeEquations;
    const auto sign = [&](unsigned i, unsigned j) {
        const auto& a = vertices.at(i);
        const auto& b = vertices.at(j);
        return (x-a.x)*b.y - (x-b.x)*a.y;
    };
    for (auto tri : shape.triangles) {
        if (sign(tri.a,tri.b) <= 0 && sign(tri.b,tri.c) <= 0 && sign(tri.c,tri.a) <= 0)
            return true;
    }
    return false;
}

void aperture(bool closed) {
    Model model;
    model.lods[0] = {panel(-3,-1), panel(1,3)};
    if (closed) model.lods[0].push_back(panel(-1,1));
    model.lods[1] = model.lods[2] = {panel(-3,3)};
    const auto bytes = write_collision(model);
    check(bytes == write_collision(model), "unstable HKX");
    const auto hk = Hkx::HkxFile{}.Parse(bytes.data(), bytes.size());
    check(hk.success && hk.rootContainers.size() == 1 && hk.rigidBodies.size() == 1, "packfile layout");
    const auto& shape = hk.rigidBodies.front().shape;
    check(shape.triangles.size() == (closed ? 6 : 4), "LOD duplication");
    check(blocked(shape,-2.5f) && blocked(shape,2.5f), "lost wall");
    check(blocked(shape,0.25f) == closed, "opening mismatch");
}

// Check the 32-bit Havok 7.1 layout directly. The reader walks child
// references but doesn't expose the enabled bitmap.
void check_list_layout(const std::vector<std::uint8_t>& bytes, const Hkx::ShapeInfo& list) {
    const auto word = [&](std::size_t offset) {
        std::uint32_t value = 0;
        for (unsigned i = 0; i < 4; ++i)
            value |= std::uint32_t(bytes.at(offset+i)) << (8*i);
        return value;
    };
    check(word(24) == 2 && word(32) == 0, "invalid root section");
    constexpr auto header = 64 + 2*48;
    const std::size_t data = word(header+20);
    const auto local = word(header+24), global = word(header+28), virt = word(header+32);
    check(word(28) < local && local < global && global < virt && data+virt < bytes.size(),
          "invalid packfile fixup ranges");
    const auto fixup = [&](std::uint32_t field, bool cross) {
        const unsigned stride = cross ? 12 : 8;
        const auto end = cross ? virt : global;
        for (std::size_t pos = cross ? global : local; pos+stride <= end; pos+=stride) {
            if (word(data+pos) != field) continue;
            if (cross) check(word(data+pos+4) == 2, "child outside data section");
            return word(data+pos+stride-4);
        }
        throw std::runtime_error("missing list fixup");
    };
    for (unsigned i = 0; i < 8; ++i)
        check(word(data+list.dataOffset+80+i*4) == 0xffffffffu, "disabled list child");
    const auto entries = fixup(list.dataOffset+24, false);
    for (unsigned i = 0; i < list.children.size(); ++i) {
        const auto& wrapper = list.children[i];
        check(fixup(entries+16*i, true) == wrapper.dataOffset, "bad list entry fixup");
        check(fixup(wrapper.dataOffset+24, true) == wrapper.children.at(0).dataOffset,
              "bad box fixup");
    }
}

void box_aperture(bool closed) {
    std::vector<CollisionBox> boxes{
        {{-2,1,3},{1,2,0.5f}}, {{2,1,3},{1,2,0.5f}}, {{0,2.5f,3},{1,0.5f,0.5f}}
    };
    if (closed) boxes.push_back({{0,0.5f,3},{1,1.5f,0.5f}});
    const auto bytes = write_boxes(boxes);
    check(bytes == write_boxes(boxes), "unstable compound");
    const auto hk = Hkx::HkxFile{}.Parse(bytes.data(), bytes.size());
    check(hk.success && hk.rigidBodies.size() == 1, "compound body");
    const auto& body = hk.rigidBodies.front();
    const auto& list = body.shape;
    check_list_layout(bytes, list);
    const auto c = list.listAabbCenter, h = list.listAabbHalfExtents;
    check(c.x == 0 && c.y == 1 && c.z == 3 && h.x == 3 && h.y == 2 && h.z == 0.5f,
          "compound AABB");
    check(body.motion.motionState.objectRadius >= std::sqrt(30.25f), "compound radius");
    check(list.childCollisionFilterInfos == std::vector<std::uint32_t>(boxes.size(), 0),
          "compound filter");
    const auto hits = [&](float x, float y) {
        for (const auto& child : list.children) {
            const auto center = child.translation;
            const auto half = child.children.at(0).halfExtents;
            if (std::abs(x-center.x) <= half.x && std::abs(y-center.y) <= half.y &&
                center.z+half.z >= 0 && center.z-half.z <= 6) return true;
        }
        return false;
    };
    check(hits(-2,0) && hits(2,0) && hits(0,2.5f), "lost jamb or lintel");
    check(hits(0,0) == closed && !hits(4,0) && !hits(0,4), "compound opening mismatch");
}

void box_limits() {
    const CollisionBox valid{{0,0,0},{1,2,3}};
    const auto reject = [](std::vector<CollisionBox> boxes) {
        try { write_boxes(boxes); }
        catch (const std::runtime_error&) { return; }
        throw std::runtime_error("accepted invalid boxes");
    };
    reject({});
    reject(std::vector<CollisionBox>(257,valid));
    for (float h : {0.f,-1.f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()})
        reject({{{0,0,0},{1,h,1}}});
    reject({{{1e20f,0,0},{1,1,1}}});
    reject({{{0,0,std::numeric_limits<float>::quiet_NaN()},{1,1,1}}});
    write_boxes(std::span(&valid,1));
    write_boxes(std::vector<CollisionBox>(256,valid));
}

// Optional local diagnostic for a known matching pair. These are raw
// vertex bounds, before body or node transforms, not a gameplay test.
struct Bounds {
    Vec3 lo{1e30f,1e30f,1e30f}, hi{-1e30f,-1e30f,-1e30f};
    void grow(Vec3 v) {
        for (int i=0; i<3; ++i) {
            lo[i] = std::min(lo[i],v[i]);
            hi[i] = std::max(hi[i],v[i]);
        }
    }
    void show() const {
        for (int i=0; i<3; ++i) std::cout << " [" << lo[i] << "," << hi[i] << "]";
        std::cout << '\n';
    }
};
void probe(const char* nif, const char* hkx) {
    std::ifstream in(nif, std::ios::binary);
    check(bool(in), "missing NIF");
    std::vector<std::uint8_t> buf(std::istreambuf_iterator<char>(in), {});
    const auto scene = lu::assets::nif_parse(buf);
    Bounds visual;
    for (auto& mesh : scene.meshes)
        for (auto& v : mesh.vertices) visual.grow({v.position.x,v.position.y,v.position.z});
    std::cout << "NIF";
    visual.show();
    const auto hk = Hkx::HkxFile{}.Parse(hkx);
    check(hk.success, "unreadable HKX");
    std::cout << hk.havokVersion << " bodies " << hk.rigidBodies.size() << '\n';
    for (auto& rb : hk.rigidBodies) {
        std::cout << rb.shape.className << " response " << int(rb.material.responseType)
                  << " filter " << rb.collisionFilterInfo << " quality " << int(rb.qualityType)
                  << " motion " << int(rb.motion.type) << " radius " << rb.motion.motionState.objectRadius
                  << " origin " << rb.position.x << " " << rb.position.y << " " << rb.position.z << '\n';
    }
    for (auto& shape : hk.shapes) {
        if (shape.triangles.empty()) continue;
        Bounds physical;
        for (auto& v : shape.planeEquations) physical.grow({v.x,v.y,v.z});
        std::cout << shape.className << " radius " << shape.meshRadius << " weld " << int(shape.weldingType);
        physical.show();
    }
}

void roundtrip(const char* source, const char* client) {
    std::ifstream in(source, std::ios::binary);
    check(bool(in), "missing source");
    std::vector<std::uint8_t> buf(std::istreambuf_iterator<char>(in), {});
    const auto model = assemble(read_xml(buf),client);
    const auto bytes = write_collision(model);
    const auto hk = Hkx::HkxFile{}.Parse(bytes.data(), bytes.size());
    const auto& shape = hk.rigidBodies.at(0).shape;
    Bounds bounds;
    for (auto& v : shape.planeEquations) bounds.grow({v.x,v.y,v.z});
    std::cout << "COP2 " << bytes.size() << " bytes, " << shape.numVertices
              << " vertices, " << shape.numTriangles << " triangles";
    bounds.show();
}
}

int main(int argc, char** argv) {
    try {
        if (argc == 3 || argc == 5) probe(argv[1],argv[2]);
        if (argc == 5) roundtrip(argv[3],argv[4]);
        aperture(false);
        aperture(true);
        box_aperture(false);
        box_aperture(true);
        box_limits();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
