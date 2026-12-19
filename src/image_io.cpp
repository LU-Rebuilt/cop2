#include "cop2/image_io.h"
#include "gamebryo/nif/nif_reader.h"
#include "math3.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace cop2 {
namespace {
using namespace lu::brick;
using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

void require(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}

unsigned dimensions(unsigned w, unsigned h, View rgba) {
    // Match the UGC add-on's soft maximum, keeping the single IDAT chunk
    // and zlib's 32-bit input/output counts representable.
    require(w && h && w <= 8192 && h <= 8192 && rgba.size() == 4ull*w*h,
            "Expected 1..8192 pixels per side and four bytes per pixel");
    return 4*w;
}

void be32(Bytes& out, std::uint32_t n) {
    for (int k : {24,16,8,0}) out.push_back(static_cast<std::uint8_t>(n >> k));
}
void le(Bytes& out, std::uint64_t n, unsigned count) {
    for (unsigned k=0; k<count; ++k) out.push_back(static_cast<std::uint8_t>(n >> (8*k)));
}
void chunk(Bytes& out, std::string_view tag, View payload) {
    be32(out, static_cast<std::uint32_t>(payload.size()));
    const auto offset = out.size();
    out.insert(out.end(), tag.begin(), tag.end());
    if (!payload.empty()) out.insert(out.end(), payload.begin(), payload.end());
    be32(out, static_cast<std::uint32_t>(crc32(0, out.data()+offset, static_cast<uInt>(payload.size()+4))));
}

// Straight-alpha BC3. Choose the most separated visible RGB pair so fully
// transparent texels cannot darken the edge colors. Quantize to actual 565
// endpoints before picking palette indices.
using RGB = std::array<int,3>;
int distance(RGB a, RGB b) {
    int d = 0;
    for (int i=0; i<3; ++i) d += (a[i]-b[i])*(a[i]-b[i]);
    return d;
}
unsigned rgb565(RGB c) {
    return (((31*c[0]+127)/255)<<11) | (((63*c[1]+127)/255)<<5) | ((31*c[2]+127)/255);
}
RGB expand(unsigned packed) {
    int r = packed>>11, g = (packed>>5)&63, b = packed&31;
    return {(r<<3)|(r>>2), (g<<2)|(g>>4), (b<<3)|(b>>2)};
}
void block(Bytes& out, View rgba, unsigned w, unsigned h, unsigned x, unsigned y) {
    std::array<RGB,16> color{};
    std::array<int,16> alpha{};
    int furthest = -1;
    unsigned first = 0, last = 0;
    for (unsigned i=0; i<16; ++i) {
        unsigned px = std::min(w-1,x+i%4), py = std::min(h-1,y+i/4);
        const auto* c = rgba.data()+4*(py*w+px);
        color[i] = {c[0],c[1],c[2]};
        alpha[i] = c[3];
        if (!alpha[i]) continue;
        for (unsigned j=0; j<=i; ++j) {
            if (!alpha[j]) continue;
            const int diff = distance(color[i],color[j]);
            if (diff > furthest) {
                furthest = diff;
                first = rgb565(color[i]);
                last = rgb565(color[j]);
            }
        }
    }

    auto [lo,hi] = std::minmax_element(alpha.begin(),alpha.end());
    std::array<int,8> levels{*hi,*lo};
    for (int i=1; i<7; ++i) levels[i+1] = ((7-i)*(*hi)+i*(*lo))/7;
    std::uint64_t selectors = 0;
    for (int i=0; i<16; ++i) {
        unsigned best = 0;
        for (unsigned j=1; j<8; ++j)
            if (std::abs(alpha[i]-levels[j]) < std::abs(alpha[i]-levels[best])) best = j;
        selectors |= std::uint64_t(best) << (3*i);
    }
    le(out,*hi,1);
    le(out,*lo,1);
    le(out,selectors,6);

    if (first < last) std::swap(first,last);
    std::array<RGB,4> palette{expand(first),expand(last)};
    for (int k=0; k<3; ++k) {
        palette[2][k] = (2*palette[0][k]+palette[1][k])/3;
        palette[3][k] = (palette[0][k]+2*palette[1][k])/3;
    }
    std::uint32_t indices = 0;
    for (unsigned i=0; i<16; ++i) {
        unsigned best = 0;
        for (unsigned j=1; j<4; ++j)
            if (distance(color[i],palette[j]) < distance(color[i],palette[best])) best = j;
        indices |= best << (2*i);
    }
    le(out,first,2);
    le(out,last,2);
    le(out,indices,4);
}

Vec3 normal_direction(Vec3 p) {
    const float length = std::hypot(p[0],p[1],p[2]);
    require(length > 0 && std::isfinite(length), "NIF: invalid or absent vertex normal");
    for (float& v : p) v /= length;
    return p;
}

struct Pose {
    std::array<Vec3,3> basis{{{1,0,0},{0,1,0},{0,0,1}}};
    Vec3 origin{};
    float scale = 1;
    Vec3 rotate(Vec3 v) const {
        Vec3 p{};
        for (int i=0; i<3; ++i)
            for (int j=0; j<3; ++j) p[i] += basis[j][i]*v[j];
        return p;
    }
    Vec3 point(lu::assets::Vec3 v) const {
        Vec3 p = rotate({v.x,v.y,v.z});
        for (int i=0; i<3; ++i) {
            p[i] = origin[i] + scale*p[i];
            require(std::isfinite(p[i]), "NIF: invalid transformed vertex");
        }
        return p;
    }
    Pose child(const lu::assets::NifNode& n, bool placement) const {
        Pose result = *this;
        result.scale *= n.scale;
        require(std::isfinite(result.scale) && result.scale != 0, "NIF: invalid scale");
        if (placement) return result; // LU replaces object root pose, retaining its scale
        result.origin = point(n.translation);
        auto [x,y,z,w] = n.rotation;
        const float len = std::sqrt(x*x+y*y+z*z+w*w);
        require(std::isfinite(len) && len > 0, "NIF: invalid rotation");
        x/=len; y/=len; z/=len; w/=len;
        result.basis = {
            rotate({1-2*(y*y+z*z), 2*(x*y+w*z), 2*(x*z-w*y)}),
            rotate({2*(x*y-w*z), 1-2*(x*x+z*z), 2*(y*z+w*x)}),
            rotate({2*(x*z+w*y), 2*(y*z-w*x), 1-2*(x*x+y*y)})};
        return result;
    }
};

struct Entry {
    std::int32_t id;
    Pose parent;
    const lu::assets::NifMaterial* material = nullptr;
    Surface surface = Surface::Plastic;
};

Surface surface_of(const std::string& name, Surface fallback) {
    if (name.starts_with("S01_Alpha")) return Surface::Transparent;
    if (name.starts_with("S01_")) return Surface::Plastic;
    if (name.starts_with("S72_")) return Surface::Glow;
    if (name.starts_with("S19_")) return Surface::SuperEmissive;
    if (name.starts_with("S88_")) return Surface::Metal;
    return fallback;
}

} // namespace

Bytes encode_png(unsigned width, unsigned height, View rgba) {
    const unsigned stride = dimensions(width,height,rgba);
    Bytes raw((stride+1)*height);
    for (unsigned y=0; y<height; ++y)
        std::copy_n(rgba.data()+stride*y,stride,raw.data()+(stride+1)*y+1);
    auto size = compressBound(static_cast<uLong>(raw.size()));
    Bytes compressed(size);
    require(compress2(compressed.data(),&size,raw.data(),static_cast<uLong>(raw.size()),Z_DEFAULT_COMPRESSION)==Z_OK,
            "PNG: compression failed");
    compressed.resize(size);
    Bytes png{137,80,78,71,13,10,26,10};
    Bytes header;
    be32(header,width);
    be32(header,height);
    header.insert(header.end(),{8,6,0,0,0});
    chunk(png,"IHDR",header);
    chunk(png,"IDAT",compressed);
    chunk(png,"IEND",{});
    return png;
}

Bytes encode_dds(unsigned width, unsigned height, View rgba) {
    dimensions(width,height,rgba);
    // Match DarkflameServer dUgcServer/Formats/UgcFormats.cpp at 4d2c9071:
    // legacy DDS, DXT5, one level with the final row/column replicated.
    std::array<unsigned,31> header{};
    header[0]=124;
    header[1]=0x81007;
    header[2]=height;
    header[3]=width;
    header[4]=((width+3)/4)*((height+3)/4)*16;
    header[18]=32;
    header[19]=4;
    header[20]=0x35545844;
    header[26]=0x1000;
    Bytes dds{'D','D','S',' '};
    dds.reserve(128+header[4]);
    for (auto i : header) le(dds,i,4);
    for (unsigned y=0; y<height; y+=4)
        for (unsigned x=0; x<width; x+=4) block(dds,rgba,width,height,x,y);
    return dds;
}

// Iterate from LU's first stream root. At each range node child zero
// represents highest detail, including intentionally empty material groups.
using Anchors = std::map<std::string,Vec3>;
static Lod read_lod(View data, std::vector<std::string>& warnings, const Limits& budget, Anchors* anchors) {
    require(!data.empty() && data.size() <= budget.max_input_bytes, "NIF: input exceeds size budget or is empty");
    const auto file = lu::assets::nif_parse(data);
    require(!file.roots.empty(), "NIF: missing object root");
    const auto root = file.roots.front();
    std::vector<const lu::assets::NifNode*> nodes(file.num_blocks);
    std::vector<const lu::assets::NifMesh*> geometry(file.num_blocks);
    std::vector<const lu::assets::NifMaterial*> materials(file.num_blocks);
    bool has_parent = false;
    for (auto& n : file.nodes) {
        nodes.at(n.block_index) = &n;
        if (std::find(n.children.begin(),n.children.end(),root) != n.children.end()) has_parent = true;
    }
    for (auto& m : file.meshes) geometry.at(m.block_index) = &m;
    for (auto& m : file.materials) materials.at(m.block_index) = &m;
    std::vector<Entry> stack{{root,{}}};
    std::vector<bool> seen(file.num_blocks);
    Lod lod;
    std::size_t vertices = 0, triangles = 0;
    bool glow = false, plain_color = false;
    while (!stack.empty()) {
        auto entry = stack.back();
        stack.pop_back();
        const auto id = entry.id;
        require(id >= 0 && static_cast<std::size_t>(id) < nodes.size() && nodes[id], "NIF: invalid scene node");
        require(!seen[id], "NIF: cyclic or shared child node");
        seen[id] = true;
        const auto& n = *nodes[id];
        if ((n.flags & 1) && !anchors) continue;
        const bool level = n.type_name == "NiLODNode";
        const bool placement = id == root && !has_parent && (level || n.type_name == "NiNode");
        const auto local = entry.parent.child(n,placement);
        if (anchors && !n.name.empty()) anchors->try_emplace(n.name,local.origin);
        if (n.flags & 1) continue;
        for (auto i : n.properties) {
            if (i >= 0 && materials.at(i)) entry.material = materials.at(i);
        }
        entry.surface = surface_of(n.name,entry.surface);
        require(!level || !n.children.empty(), "NIF: empty LOD selector");
        for (auto j = level ? 1u : n.children.size(); j > 0; --j) {
            const auto child = n.children[j-1];
            if (child != -1) stack.push_back({child,local,entry.material,entry.surface});
        }
        if (n.data_ref < 0) continue;
        require(n.skin_instance_ref < 0, "NIF: skinned geometry is unsupported");
        auto* src = geometry.at(n.data_ref);
        require(src, "NIF: missing geometry");
        if (src->triangles.empty()) continue;
        vertices += src->vertices.size();
        triangles += src->triangles.size();
        require(vertices <= budget.max_vertices && triangles <= budget.max_triangles,
                "NIF: LOD0 exceeds geometry budget");
        auto& mesh = lod.emplace_back();
        mesh.surface = entry.surface;
        if (entry.material && entry.material->alpha < .99999f) mesh.surface = Surface::Transparent;
        mesh.has_uv = (src->vector_flags & 63) != 0;
        mesh.vertices.reserve(src->vertices.size());
        for (auto& v : src->vertices) {
            auto& dst = mesh.vertices.emplace_back();
            dst.position = local.point(v.position);
            dst.normal = normal_direction(local.rotate({v.normal.x,v.normal.y,v.normal.z}));
            if (local.scale < 0) for (auto& x : dst.normal) x = -x;
            dst.uv = {v.u,v.v};
            dst.color = {v.r,v.g,v.b,v.a};
            if (!src->has_vertex_colors) {
                plain_color = true;
                if (auto* m = entry.material) dst.color = {m->diffuse.x,m->diffuse.y,m->diffuse.z,m->alpha};
            }
            for (float c : dst.color) require(std::isfinite(c), "NIF: invalid color");
            for (float t : dst.uv) require(std::isfinite(t), "NIF: invalid UV");
            if (mesh.surface == Surface::Glow || mesh.surface == Surface::SuperEmissive) {
                glow = true;
                const float weight = mesh.surface == Surface::Glow ? 1.f : std::clamp(dst.color[3],0.f,1.f);
                for (int k=0; k<3; ++k)
                    dst.glow[k] = weight * linear(std::clamp(dst.color[k],0.f,1.f));
            }
        }
        mesh.indices.reserve(src->triangles.size()*3);
        for (auto face : src->triangles) {
            require(std::max({face.a,face.b,face.c}) < mesh.vertices.size(), "NIF: invalid face index");
            if (local.scale < 0) std::swap(face.b,face.c);
            mesh.indices.insert(mesh.indices.end(),{face.a,face.b,face.c});
        }
    }
    require(!lod.empty(), "NIF: no visible LOD0 geometry");
    warnings.emplace_back(glow ? "NIF: approximated missing Glow layer from shader tags and baked vertex colors"
                               : "NIF: source Glow layer unavailable, using baked colors only");
    if (plain_color) warnings.emplace_back("NIF: no vertex colors on some meshes, using material or white fallback");
    if (!file.texturing_properties.empty()) warnings.emplace_back("NIF: texture layers ignored by vertex-color rendering");
    return lod;
}

Lod read_nif_lod(View data, std::vector<std::string>& warnings) {
    return read_lod(data,warnings,{},nullptr);
}

Lod assemble_modules(std::span<const Module> parts, std::array<float,4> rotation,
                     const Limits& limits, std::vector<std::string>& warnings) {
    require(parts.size()==3 || parts.size()==7,"expected three rocket or seven car parts");
    lu::assets::NifNode placement{};
    placement.rotation={rotation[0],rotation[1],rotation[2],rotation[3]};
    placement.scale=1;
    const auto pose=Pose{}.child(placement,false);
    std::vector<Anchors> nodes(parts.size());
    std::vector<Vec3> origins(parts.size());
    auto remaining=limits;
    Lod result;
    for(std::size_t i=0;i<parts.size();++i) {
        const auto& part=parts[i];
        std::vector<std::string> notes;
        auto meshes=read_lod(part.nif,notes,remaining,&nodes[i]);
        remaining.max_input_bytes-=part.nif.size();
        for(const auto& note:notes)
            if(std::find(warnings.begin(),warnings.end(),note)==warnings.end()) warnings.push_back(note);
        if(i) {
            require(part.parent<i && !part.anchor.empty(),"invalid module attachment order");
            const auto& parent=nodes[part.parent];
            const auto loc=parent.find(part.anchor);
            require(loc!=parent.end() || part.fallback.has_value(),"missing module attachment");
            const auto anchor=loc!=parent.end()?loc->second:*part.fallback;
            origins[i]=origins[part.parent]+anchor;
            if(auto child=nodes[i].find(part.anchor);child!=nodes[i].end())
                origins[i]=origins[i]-child->second;
        }
        for(auto& mesh:meshes) {
            remaining.max_vertices-=mesh.vertices.size();
            remaining.max_triangles-=mesh.indices.size()/3;
            for(auto& v:mesh.vertices) {
                v.position=pose.rotate(v.position+origins[i]);
                v.normal=pose.rotate(v.normal);
                for(float x:v.position) require(std::isfinite(x),"invalid module transform");
            }
            result.push_back(std::move(mesh));
        }
    }
    return result;
}
} // namespace cop2
