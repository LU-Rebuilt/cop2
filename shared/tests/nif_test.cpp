#include "lu/brick/model.h"
#include "gamebryo/nif/nif_reader.h"
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace lu::brick;
namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Mesh triangles(std::size_t vertices, std::size_t triangles) {
    Mesh mesh;
    mesh.has_uv = true;
    for (std::size_t i = 0; i < vertices; ++i) {
        Vertex v;
        v.position = {float(i),float(i % 2),0};
        v.normal = {0,0,1};
        v.uv = {float(i % 5),float(i % 3)};
        v.color = {0.5f,float(i % 2),0.25f,1};
        mesh.vertices.push_back(v);
    }
    for (std::size_t i = 0; i < triangles * 3; ++i)
        mesh.indices.push_back(static_cast<std::uint32_t>(i % vertices));
    return mesh;
}

void reject(const Model& model) {
    try { write_nif(model); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("accepted invalid model");
}

void boundaries() {
    for (unsigned count : {65534u, 65535u, 65536u}) {
        Model model;
        model.lods[0].push_back(triangles(count, (count+2)/3));
        model.lods[1].push_back(triangles(3, count));
        model.lods[2].push_back(triangles(3,1));
        model.lods[2].push_back(triangles(3,1));
        auto result = write_nif(model);
        std::size_t pieces = count > 65535 ? 2 : 1;
        check(result.shapes == std::array<std::size_t,3>{pieces,pieces,1}, "split boundary");
        auto file = lu::assets::nif_parse(result.bytes);
        check(file.meshes[0].vertices.size() == (count > 65535 ? 65535 : count), "vertex count");
        check(file.meshes[pieces].triangles.size() == (count > 65535 ? 65535 : count), "triangle count");
        check(file.meshes.back().vertices.size() == 6, "subparts should not weld");
    }
}

void surfaces() {
    Model model;
    model.ranges = {0, 17, 42, 500};
    for (auto surface : {Surface::Plastic, Surface::Transparent, Surface::SuperEmissive,
                         Surface::Metal, Surface::Glow}) {
        Mesh m = triangles(3,1);
        m.surface = surface;
        m.vertices[1].color[3] = 0.25f;
        model.lods[0].push_back(m);
    }
    auto plain = triangles(3,1);
    plain.has_uv = false;
    for (auto& lod : model.lods) lod.push_back(plain);
    model.lods[0].push_back(triangles(3,1)); // alternating UV layouts share a batch
    const auto result = write_nif(model);
    check(result.shapes == std::array<std::size_t,3>{6,1,1}, "UV and material partition");
    check(result.bytes == write_nif(model).bytes, "unstable NIF");
    const auto f = lu::assets::nif_parse(result.bytes);
    check(f.nodes.at(0).name == "SceneNode_Model" && f.range_lod_data.size() == 5, "LOD groups");
    check(f.alpha_properties.at(0).flags == 0xed, "alpha blending");
    check(f.vertex_color_properties.at(0).flags == 0x28, "lit vertex colors");
    check(f.materials.back().alpha == 0.9999f, "transparent draw routing");
    check(f.materials.at(3).emissive.x == 1, "emission control");
    check(f.meshes[0].bound_center.x == 1 && f.meshes[0].bound_radius >= 1.11803f, "sphere");
}

void invalid() {
    Model model;
    reject(model);
    model.lods[1].push_back(triangles(3,1));
    model.lods[2].push_back(triangles(3,1));
    reject(model);
    auto& m = model.lods[0].emplace_back(triangles(3,1));
    m.indices.push_back(1);
    reject(model);
    m.indices.pop_back();
    m.indices[1] = 3;
    reject(model);
    m.indices[1] = 1;
    model.ranges[2] = model.ranges[1];
    reject(model);
    model.ranges[2] = 100;
    m.vertices[0].position[0] = std::numeric_limits<float>::quiet_NaN();
    reject(model);
}
}

int main() {
    try {
        surfaces();
        boundaries();
        invalid();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
