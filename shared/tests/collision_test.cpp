#include "lu/brick/collision.h"
#include "gamebryo/nif/nif_reader.h"
#include "havok/reader/hkx_reader.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <iostream>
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
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
