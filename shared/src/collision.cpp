#include "lu/brick/collision.h"
#include "havok/reader/hkx_reader.h"
#include "havok/writer/hkx_writer.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <random>
#include <stdexcept>
#include <system_error>
#ifndef _WIN32
#include <cerrno>
#include <sys/stat.h>
#endif

namespace lu::brick {
namespace {
namespace fs = std::filesystem;

// The upstream writer takes a filename. Atomically claim an isolated
// directory for this job and remove only the file we created.
class Scratch {
public:
    Scratch() {
        std::random_device rng;
        path = fs::temp_directory_path() /
            ("cop2-" + std::to_string(rng()) + "-" + std::to_string(rng())) / "mesh.hkx";
#ifdef _WIN32
        if (!fs::create_directory(path.parent_path()))
            throw std::runtime_error("HKX: temporary directory already in use");
#else
        if (::mkdir(path.parent_path().c_str(), 0700) != 0)
            throw std::system_error(errno, std::generic_category(), "HKX: create temporary directory");
#endif
    }
    Scratch(const Scratch&) = delete;
    ~Scratch() {
        std::error_code ignored;
        fs::remove(path, ignored);
        fs::remove(path.parent_path(), ignored);
    }
    fs::path path;
};

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(std::string("HKX: ") + message);
}

const Hkx::ShapeInfo& verify_body(const Hkx::ParseResult& result) {
    if (!result.success) throw std::runtime_error("HKX readback: " + result.error);
    require(result.pointerSize == 4 && result.fileVersion == 7 &&
            result.havokVersion == "Havok-7.1.0-r1", "unexpected packfile layout");
    require(result.rootContainers.size() == 1 && result.physicsData.size() == 1 &&
            result.physicsData.front().systems.size() == 1,
            "missing physics system");
    const auto& system = result.physicsData.front().systems.front();
    require(system.active && system.rigidBodies.size() == 1, "missing active rigid body");
    const auto& body = system.rigidBodies.front();
    require(body.motion.type == Hkx::MotionType::Fixed && body.mass == 0, "body is not fixed");
    require(body.material.responseType == 1, "invalid contact response");
    return body.shape;
}

void verify(const Model& model, const Hkx::ShapeInfo& shape) {
    require(shape.className == "hkpStorageExtendedMeshShape", "missing triangle mesh");
    std::size_t vertex = 0, triangle = 0;
    for (const auto& part : model.lods.front()) {
        if (part.indices.empty()) continue;
        const auto base = vertex;
        for (const auto& v : part.vertices) {
            const auto& p = shape.planeEquations.at(vertex++);
            require(v.position == Vec3{p.x, p.y, p.z}, "vertex mismatch");
        }
        for (std::size_t i = 0; i < part.indices.size(); i += 3) {
            const auto& tri = shape.triangles.at(triangle++);
            require(base + part.indices[i] == tri.a && base + part.indices[i+1] == tri.b &&
                    base + part.indices[i+2] == tri.c, "triangle mismatch");
        }
    }
    require(vertex == shape.planeEquations.size() && triangle == shape.triangles.size(),
            "unexpected extra geometry");
}

auto& fixed_body(Hkx::ParseResult& physics) {
    auto& system = physics.physicsData.emplace_back().systems.emplace_back();
    auto& body = system.rigidBodies.emplace_back();
    body.motion.type = Hkx::MotionType::Fixed;
    body.material.responseType = 1; // RESPONSE_SIMPLE_CONTACT, as on stock LU static props
    return body;
}

void build(const Model& model, Hkx::ParseResult& physics) {
    auto& body = fixed_body(physics);
    auto& shape = body.shape;
    shape.type = Hkx::ShapeType::ExtendedMesh;
    shape.className = "hkpStorageExtendedMeshShape";
    shape.weldingType = 6; // WELDING_TYPE_NONE, no precomputed edge welding
    std::size_t vertices = 0, triangles = 0;
    for (const auto& mesh : model.lods.front()) {
        if (mesh.indices.empty()) continue;
        vertices += mesh.vertices.size();
        triangles += mesh.indices.size() / 3;
    }
    // The pinned writer uses a single triangle subpart and reserves
    // 12 bits of the shape key for the subpart index.
    require(triangles <= (1u << 20), "too many LOD0 triangles for a single extended mesh subpart");
    require(vertices <= std::numeric_limits<std::int32_t>::max() / sizeof(Hkx::Vector4),
            "vertex data exceeds the packfile offset range");
    shape.planeEquations.reserve(vertices);
    shape.triangles.reserve(triangles);
    auto& radius = body.motion.motionState.objectRadius;
    for (const auto& mesh : model.lods.front()) {
        if (mesh.indices.empty()) continue;
        const auto base = static_cast<std::uint32_t>(shape.planeEquations.size());
        for (const auto& vertex : mesh.vertices) {
            const auto [x,y,z] = vertex.position;
            shape.planeEquations.push_back({x,y,z,0});
            radius = std::max(radius, std::hypot(x,y,z));
        }
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3)
            shape.triangles.push_back({base + mesh.indices[i], base + mesh.indices[i+1],
                                       base + mesh.indices[i+2]});
    }
    require(std::isfinite(radius) && radius <= 1e30f, "geometry exceeds writer bounds");
    shape.numVertices = static_cast<std::int32_t>(vertices);
    shape.numTriangles = static_cast<std::int32_t>(triangles);
}

std::vector<std::uint8_t> serialize(Hkx::ParseResult& physics) {
    const Scratch scratch;
    Hkx::HkxWriter writer;
    if (!writer.Write(scratch.path, physics)) throw std::runtime_error("HKX: " + writer.GetError());
    std::ifstream in(scratch.path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(in.tellg());
    require(size > 0 && size <= std::numeric_limits<std::int32_t>::max(), "invalid output length");
    std::vector<std::uint8_t> output(static_cast<std::size_t>(size));
    require(bool(in.seekg(0).read(reinterpret_cast<char*>(output.data()), size)), "incomplete output");
    return output;
}

Hkx::Vector4 vector4(Vec3 value) { return {value[0],value[1],value[2],0}; }
Vec3 xyz(Hkx::Vector4 value) { return {value.x,value.y,value.z}; }
} // namespace

std::vector<std::uint8_t> write_collision(const Model& model) {
    validate(model);
    Hkx::ParseResult physics;
    build(model, physics);
    auto output = serialize(physics);
    verify(model, verify_body(Hkx::HkxFile{}.Parse(output.data(), output.size())));
    return output;
}

std::vector<std::uint8_t> write_boxes(std::span<const CollisionBox> boxes) {
    // hkpListShape has eight 32-bit words of enabled children.
    require(!boxes.empty() && boxes.size() <= 256, "expected 1 to 256 boxes");
    Hkx::ParseResult physics;
    auto& body = fixed_body(physics);
    auto& list = body.shape;
    list.type = Hkx::ShapeType::List;
    Vec3 lo{1e30f,1e30f,1e30f}, hi{-1e30f,-1e30f,-1e30f};
    for (const auto& [center, half] : boxes) {
        for (int i = 0; i < 3; ++i) {
            const auto a = center[i] - half[i], b = center[i] + half[i];
            require(half[i] > 0 && a < b && a >= -1e30f && b <= 1e30f,
                    "invalid or unrepresentable box bounds");
            lo[i] = std::min(lo[i], a);
            hi[i] = std::max(hi[i], b);
        }
        auto& wrapper = list.children.emplace_back();
        wrapper.type = Hkx::ShapeType::ConvexTranslate;
        wrapper.translation = vector4(center);
        auto& box = wrapper.children.emplace_back();
        box.type = Hkx::ShapeType::Box;
        box.halfExtents = vector4(half);
    }
    Vec3 center{}, half{}, far{};
    for (int i = 0; i < 3; ++i) {
        center[i] = (lo[i]+hi[i]) * 0.5f;
        half[i] = std::max(hi[i]-center[i], center[i]-lo[i]);
        if (center[i]-half[i] > lo[i] || center[i]+half[i] < hi[i])
            half[i] = std::nextafter(half[i], std::numeric_limits<float>::infinity());
        far[i] = std::max(std::abs(lo[i]), std::abs(hi[i]));
    }
    list.listAabbCenter = vector4(center);
    list.listAabbHalfExtents = vector4(half);
    body.motion.motionState.objectRadius = std::hypot(far[0], far[1], far[2]);
    auto output = serialize(physics);
    const auto result = Hkx::HkxFile{}.Parse(output.data(), output.size());
    const auto& shape = verify_body(result);
    require(shape.type == Hkx::ShapeType::List && shape.children.size() == boxes.size() &&
            shape.numDisabledChildren == 0, "invalid compound children");
    require(xyz(shape.listAabbCenter) == center && xyz(shape.listAabbHalfExtents) == half,
            "compound bounds mismatch");
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const auto& child = shape.children[i];
        require(child.type == Hkx::ShapeType::ConvexTranslate &&
                xyz(child.translation) == boxes[i].center && child.children.size() == 1,
                "compound translation mismatch");
        const auto& box = child.children.front();
        require(box.type == Hkx::ShapeType::Box && xyz(box.halfExtents) == boxes[i].half_extents,
                "compound box mismatch");
    }
    return output;
}
} // namespace lu::brick
