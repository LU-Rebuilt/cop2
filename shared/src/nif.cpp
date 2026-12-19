// LU brick NIF conventions cross-checked against DarkflameServer (AGPL-3.0),
// commit 4d2c9071, dUgcServer/Formats/UgcFormats.cpp and Processing/UgcJobs.cpp.
// Serialization uses lu-assets for both the container and independent typed readback.
#include "lu/brick/model.h"
#include "common/binary_writer/binary_writer.h"
#include "gamebryo/nif/nif_reader.h"
#include "gamebryo/nif/nif_writer.h"

#include <algorithm>
#include <chrono>
#include <bit>
#include <cmath>
#include <iterator>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace lu::brick {
namespace {
using Writer = assets::BinaryWriter;
using Ref = std::int32_t;
using Refs = std::vector<Ref>;
constexpr std::size_t limit = std::numeric_limits<std::uint16_t>::max();
static_assert(std::endian::native == std::endian::little);

struct Style {
    Surface surface;
    const char* name;
    float emission;
    float opacity;
};

// Blend flags alone don't put a shape into LU's sorted pass. The material
// must also be slightly translucent. Actual opacity comes from the vertices.
constexpr Style styles[] = {
    {Surface::Plastic, "S01_Opaque_Model", 0, 1},
    {Surface::Metal, "S88_Metal_Model", 0, 1},
    {Surface::Glow, "S72_Glow_Model", 1, 1},
    {Surface::SuperEmissive, "S19_SuperEmissive_Model", 1, 1},
    {Surface::Transparent, "S01_Alpha_Model", 0, 0.9999f},
};

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(std::string("NIF: ") + reason);
}

void write(Writer& w, std::span<const float> values) {
    for (float x : values) {
        require(std::isfinite(x), "nonfinite vertex or bound");
        w.write_f32(x);
    }
}

void refs(Writer& w, const Refs& ids) {
    w.write_u32(static_cast<std::uint32_t>(ids.size()));
    for (Ref id : ids) w.write_s32(id);
}

Writer object(Ref name = -1) {
    Writer w;
    w.write_s32(name);
    w.write_u32(0); // no extra data
    w.write_s32(-1); // controller
    return w;
}

Writer spatial(Ref name, std::uint16_t flags, const Refs& properties) {
    Writer w = object(name);
    w.write_u16(flags);
    w.write_zeros(12); // translation
    for (int i = 0; i != 9; ++i) w.write_f32(i % 4 == 0 ? 1.f : 0.f);
    w.write_f32(1);
    refs(w, properties);
    w.write_s32(-1); // collision
    return w;
}

Writer node(Ref name, const Refs& children, Ref ranges = -1) {
    Writer w = spatial(name, 0x110, {});
    refs(w, children);
    w.write_u32(0); // effects
    if (ranges >= 0) {
        w.write_u16(3); // update active child and controllers
        w.write_u32(0);
        w.write_s32(ranges);
    }
    return w;
}

Writer material(Style style) {
    auto w = object();
    for (float f : {1.f, 1.f, 0.f, style.emission}) write(w, Vec3{f, f, f});
    w.write_f32(4); // glossiness
    w.write_f32(style.opacity);
    return w;
}

struct Batch {
    std::vector<const Vertex*> vertices;
    std::vector<std::uint16_t> indices;
    bool uv = false;
};

Writer geometry(const Batch& batch) {
    auto& vertices = batch.vertices;
    Writer w;
    w.data().reserve(64 + 48 * vertices.size() + 2 * batch.indices.size());
    w.write_s32(0); // group
    w.write_u16(static_cast<std::uint16_t>(vertices.size()));
    w.write_u16(0); // keep and compression
    w.write_bool(true);
    Vec3 lo = vertices.front()->position, hi = lo;
    for (auto* v : vertices) {
        write(w, v->position);
        for (int i = 0; i < 3; ++i) {
            lo[i] = std::min(lo[i], v->position[i]);
            hi[i] = std::max(hi[i], v->position[i]);
        }
    }
    w.write_u16(batch.uv ? 1 : 0);
    w.write_bool(true);
    for (auto* v : vertices) write(w, v->normal);
    Vec3 center;
    for (int i = 0; i < 3; ++i) center[i] = std::midpoint(lo[i], hi[i]);
    double radius2 = 0;
    for (auto* v : vertices) {
        double r2 = 0;
        for (int i = 0; i < 3; ++i) {
            const double delta = static_cast<double>(v->position[i]) - center[i];
            r2 += delta * delta;
        }
        radius2 = std::max(radius2, r2);
    }
    write(w, center);
    float radius = static_cast<float>(std::sqrt(radius2));
    if (double(radius) * radius < radius2) radius = std::nextafter(radius, INFINITY);
    require(std::isfinite(radius), "unrepresentable radius");
    w.write_f32(radius);
    w.write_bool(true);
    for (auto* v : vertices) {
        for (float c : v->color) require(c >= 0 && c <= 1, "invalid vertex color");
        write(w, v->color);
    }
    if (batch.uv) for (auto* v : vertices) write(w, v->uv);
    w.write_u16(0x4000); // static
    w.write_s32(-1); // additional data
    w.write_u16(static_cast<std::uint16_t>(batch.indices.size() / 3));
    w.write_u32(static_cast<std::uint32_t>(batch.indices.size()));
    w.write_bool(true);
    for (auto index : batch.indices) w.write_u16(index);
    w.write_u16(0); // match groups
    return w;
}

// Adjacent source bricks frequently alternate between UV layouts. Group opaque
// pieces by layout without changing the source model or transparent draw order.
std::vector<const Mesh*> pieces(const Lod& lod, Surface surface) {
    std::vector<const Mesh*> selected;
    for (const auto& mesh : lod)
        if (mesh.surface == surface && !mesh.indices.empty()) selected.push_back(&mesh);
    if (surface != Surface::Transparent)
        std::stable_partition(selected.begin(), selected.end(), [](const Mesh* m){ return m->has_uv; });
    return selected;
}

// Local remaps are scoped to one input mesh. This preserves coincident
// vertices across seams and permits splitting in the middle of a single part.
template<class Emit>
void partition(const Lod& lod, Surface surface, Emit emit) {
    Batch batch;
    auto flush = [&] {
        if (!batch.indices.empty()) emit(batch);
        batch.vertices.clear();
        batch.indices.clear();
    };
    for (auto* piece : pieces(lod, surface)) {
        const auto& mesh = *piece;
        if (mesh.has_uv != batch.uv) flush();
        batch.uv = mesh.has_uv;
        // A serial avoids clearing a potentially huge remap on every split.
        struct Slot { std::size_t serial{}; std::uint16_t index{}; };
        std::vector<Slot> remap(mesh.vertices.size());
        std::size_t serial = 1;
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            const auto* tri = mesh.indices.data() + i;
            std::size_t added = 0;
            for (int j = 0; j < 3; ++j) {
                if (remap[tri[j]].serial != serial &&
                    std::find(tri, tri + j, tri[j]) == tri + j) ++added;
            }
            if (batch.vertices.size() + added > limit || batch.indices.size() == limit * 3) {
                flush();
                ++serial;
            }
            for (int j = 0; j < 3; ++j) {
                Slot& slot = remap[tri[j]];
                if (slot.serial != serial) {
                    slot = {serial, static_cast<std::uint16_t>(batch.vertices.size())};
                    batch.vertices.push_back(&mesh.vertices[tri[j]]);
                }
                batch.indices.push_back(slot.index);
            }
        }
    }
    flush();
}

struct Builder {
    assets::NifFile file;

    Ref name(const std::string& label) {
        auto& names = file.string_table;
        auto it = std::find(names.begin(), names.end(), label);
        if (it != names.end()) return static_cast<Ref>(it - names.begin());
        names.push_back(label);
        file.string_table_max_len = std::max(file.string_table_max_len,
                                              static_cast<std::uint32_t>(label.size()));
        return static_cast<Ref>(names.size() - 1);
    }

    Ref add(const std::string& type, Writer w = {}) {
        auto& types = file.block_types;
        auto index = std::find(types.begin(), types.end(), type) - types.begin();
        if (static_cast<std::size_t>(index) == types.size()) types.push_back(type);
        require(file.block_data.size() < std::numeric_limits<Ref>::max(), "too many blocks");
        file.block_type_indices.push_back(static_cast<std::uint16_t>(index));
        file.block_data.push_back(std::move(w.data()));
        return static_cast<Ref>(file.block_data.size() - 1);
    }

    Ref property(const char* type, std::uint16_t flags, bool threshold = false) {
        Writer w = object();
        w.write_u16(flags);
        if (threshold) w.write_u8(0);
        return add(type, std::move(w));
    }
};

bool used(const Model& model, Style style) {
    for (auto& level : model.lods)
        for (auto& mesh : level)
            if (mesh.surface == style.surface && !mesh.indices.empty()) return true;
    return false;
}

// Walk the actual decoded graph and compare the unindexed stream against
// the original mesh order. No partitioning or builder bookkeeping is reused.
void verify(const Model& model, const assets::NifFile& file) {
    std::vector<const assets::NifNode*> nodes(file.block_data.size());
    std::vector<const assets::NifMesh*> shapes(file.block_data.size());
    for (auto& n : file.nodes) nodes.at(n.block_index) = &n;
    for (auto& m : file.meshes) shapes.at(m.block_index) = &m;
    auto get = [&](Ref index, const char* type) -> const assets::NifNode& {
        auto* n = nodes.at(index);
        require(n && n->type_name == type, "invalid scene graph");
        return *n;
    };
    require(file.roots.size() == 1, "invalid roots");
    const auto& root = get(file.roots.front(), "NiNode");
    std::size_t group = 0, seen = 0;
    for (const auto& style : styles) {
        if (!used(model, style)) continue;
        const auto& sw = get(root.children.at(group), "NiLODNode");
        const auto& bands = file.range_lod_data.at(group++);
        require(sw.name == style.name && sw.children.size() == model.lods.size() &&
                bands.block_index == static_cast<std::uint32_t>(sw.lod_data_ref) &&
                bands.ranges.size() == model.lods.size(), "LOD group mismatch");
        for (std::size_t i = 0; i < model.lods.size(); ++i) {
            require(bands.ranges[i] == std::pair{model.ranges[i], model.ranges[i+1]}, "LOD range mismatch");
            const auto& level = get(sw.children[i], "NiNode");
            const auto lod = pieces(model.lods[i], style.surface);
            std::size_t part = 0, offset = 0;
            auto advance = [&] {
                while (part < lod.size() && offset == lod[part]->indices.size()) {
                    ++part;
                    offset = 0;
                }
            };
            for (Ref id : level.children) {
                const auto& shape = get(id, "NiTriShape");
                auto* data = std::exchange(shapes.at(shape.data_ref), nullptr);
                require(data && data->has_vertex_colors && !data->triangles.empty() &&
                        shape.name == style.name, "invalid or duplicate shape");
                ++seen;
                const auto& mat = file.materials.at(group-1);
                require(shape.properties.size() == 4 &&
                        static_cast<std::uint32_t>(shape.properties[0]) == mat.block_index &&
                        mat.alpha == style.opacity && mat.emissive.x == style.emission,
                        "material mismatch");
                for (auto tri : data->triangles) {
                    advance();
                    require(part < lod.size(), "unexpected triangles");
                    const auto& mesh = *lod[part];
                    require(data->vector_flags == (mesh.has_uv ? 1 : 0), "UV set mismatch");
                    for (auto index : {tri.a, tri.b, tri.c}) {
                        const auto& v = data->vertices.at(index);
                        const auto& src = mesh.vertices.at(mesh.indices.at(offset++));
                        require(src.position == Vec3{v.position.x,v.position.y,v.position.z} &&
                                src.normal == Vec3{v.normal.x,v.normal.y,v.normal.z} &&
                                src.color == Color{v.r,v.g,v.b,v.a} &&
                                (!mesh.has_uv || (src.uv[0] == v.u && src.uv[1] == v.v)),
                                "triangle attribute mismatch");
                    }
                }
            }
            advance();
            require(part == lod.size(), "lost triangles");
        }
    }
    require(group == root.children.size() && seen == file.meshes.size(), "unexpected blocks");
}
} // namespace

NifResult write_nif(const Model& model) {
    validate(model);
    for (auto& lod : model.lods) {
        for (auto& mesh : lod) {
            require(std::any_of(std::begin(styles), std::end(styles),
                                [&](Style style) { return mesh.surface == style.surface; }),
                    "unsupported surface");
        }
    }
    NifResult result;
    Builder b;
    b.file.header_line = "Gamebryo File Format, Version 20.3.0.9\n";
    b.file.version = 0x14030009;
    const Ref root = b.add("NiNode");
    b.file.roots.push_back(root);
    const auto alpha = b.property("NiAlphaProperty", 0xed, true);
    const auto specular = b.property("NiSpecularProperty", 0);
    const auto colors = b.property("NiVertexColorProperty", 0x28);
    Refs groups;
    for (auto style : styles) {
        if (!used(model, style)) continue;
        const auto tag = b.name(style.name);
        const Refs props{b.add("NiMaterialProperty", material(style)), alpha, specular, colors};
        const auto sw = b.add("NiLODNode");
        groups.push_back(sw);
        Writer ranges;
        ranges.write_zeros(12); // LOD center is the common model origin
        ranges.write_u32(static_cast<std::uint32_t>(model.lods.size()));
        Refs levels;
        for (std::size_t i = 0; i < model.lods.size(); ++i) {
            ranges.write_f32(model.ranges[i]);
            ranges.write_f32(model.ranges[i+1]);
            const auto level = b.add("NiNode");
            levels.push_back(level);
            Refs shapes;
            partition(model.lods[i], style.surface, [&](const Batch& batch) {
                Writer shape = spatial(tag, 0x10, props);
                shape.write_s32(b.add("NiTriShapeData", geometry(batch)));
                shape.write_s32(-1); // skin
                shape.write_u32(0); // material names
                shape.write_s32(-1); // active material
                shape.write_bool(false);
                shapes.push_back(b.add("NiTriShape", std::move(shape)));
            });
            result.shapes[i] += shapes.size();
            b.file.block_data[level] = std::move(node(b.name("LOD_" + std::to_string(i)), shapes).data());
        }
        const auto rangeData = b.add("NiRangeLODData", std::move(ranges));
        b.file.block_data[sw] = std::move(node(tag, levels, rangeData).data());
    }
    b.file.block_data[root] = std::move(node(b.name("SceneNode_Model"), groups).data());
    result.bytes = assets::nif_write(b.file);
    b.file = {};
    const auto start=std::chrono::steady_clock::now();
    verify(model, assets::nif_parse(result.bytes));
    result.readback_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    return result;
}

} // namespace lu::brick
