#include "lu/brick/model.h"
#include "common/xml/xml_doc.h"
#include "lego/brick_geometry/brick_geometry_reader.h"
#include "lego/lxfml/lxfml_reader.h"

#include <algorithm>
#include <zlib.h>
#include <charconv>
#include <cmath>
#include <fstream>
#include <map>
#include <numbers>
#include <set>
#include <stdexcept>
#include <string_view>

namespace lu::brick {
namespace detail {
std::vector<std::uint8_t> materials_xml(std::span<const std::uint8_t>, const Limits&);
void check_xml(std::span<const std::uint8_t>, const Limits&);
}
namespace {
namespace fs = std::filesystem;
using Buffer = std::vector<std::uint8_t>;
using Error = std::runtime_error;
using std::to_string;

void checkpoint(const Limits& limits) {
    if (limits.cancel.stop_requested()) throw Error("processing canceled");
}

std::string lower(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
    return s;
}

fs::path find(const fs::path& directory, const std::string& name) {
    fs::path result;
    if (directory.empty() || !fs::is_directory(directory)) return result;
    for (const auto& entry : fs::directory_iterator(directory)) {
        if (lower(entry.path().filename().string()) != name) continue;
        if (!result.empty()) throw Error("ambiguous client path " + name);
        result = entry.path();
    }
    return result;
}

Buffer load(const fs::path& path, const Limits& limits) {
    checkpoint(limits);
    std::ifstream file(path,std::ios::binary | std::ios::ate);
    auto n = file.tellg();
    if (n <= 0 || static_cast<std::uintmax_t>(n) > limits.max_input_bytes)
        throw Error("unreadable or oversized resource " + path.string());
    Buffer data(static_cast<std::size_t>(n));
    if (!file.seekg(0).read(reinterpret_cast<char*>(data.data()),n))
        throw Error("incomplete resource " + path.string());
    return data;
}

int number(std::string_view value) {
    int id = 0;
    const auto end = value.data()+value.size();
    const auto result = std::from_chars(value.data(),end,id);
    if (result.ec != std::errc{} || result.ptr != end || id < 0)
        throw Error("invalid number '" + std::string(value.substr(0,48)) + "'");
    return id;
}
std::vector<int> slots(std::string_view str) {
    std::vector<int> result;
    for (;;) {
        const auto comma = str.find(',');
        result.push_back(number(str.substr(0,comma)));
        if (comma == str.npos) return result;
        str.remove_prefix(comma+1);
    }
}

struct Material {
    Color color{};
    Vec3 glow{};
    Surface surface = Surface::Plastic;
    bool glitter = false;
};
struct Palette {
    Buffer source;
    std::map<int,Material> colors;
};

// Divide one default input budget across a palette and six LOD directories.
// Account for retained payloads, excluding allocator and container overhead.
const auto slot_bytes = Limits{}.max_input_bytes / 7;

const Palette& palette(Palette& local, const fs::path& root, const Limits& limits,
                       Model* model=nullptr, Palette* cached=nullptr) {
    const auto path = find(root,"brickdb.zip");
    if (path.empty()) throw Error("missing brickdb.zip under client res");
    auto xml = detail::materials_xml(load(path,limits),limits);
    if(model) model->resources["materials.xml"]=crc32_z(0,xml.data(),xml.size());
    checkpoint(limits);
    if (cached && !xml.empty() && cached->source == xml) return *cached;
    detail::check_xml(xml,limits);
    const auto doc = assets::xml_parse(xml);
    if (!doc.root() || doc.root()->name != "Materials") throw Error("invalid Materials.xml");
    std::map<int,Material> result;
    for (const auto* entry : doc.root()->elements("Material")) {
        checkpoint(limits);
        auto get = [&](const char* name){return number(entry->attr_value(name).value_or(""));};
        auto channel = [&](const char* name) {
            const int v = get(name);
            if (v > 255) throw Error("invalid Materials.xml channel " + std::string(name));
            return v / 255.f;
        };
        const auto id = get("MatID");
        const auto type = lower(entry->attr_value("MaterialType").value_or(""));
        Material m;
        m.color = {channel("Red"),channel("Green"),channel("Blue"),channel("Alpha")};
        m.glitter = type == "glitter";
        // LU Toolbox material families, while preserving the effective client's color.
        if (m.color[3] < 1) m.surface = Surface::Transparent;
        else if (type == "glow" || id == 50 || id == 294 || id == 329 ||
                 id == 9000 || id == 9002 || id == 9004 || (id >= 9008 && id <= 9027)) {
            m.surface = Surface::Glow;
            for (int i=0; i<3; ++i) {
                float c=m.color[i];
                m.glow[i] = c <= .04045f ? c/12.92f : std::pow((c+.055f)/1.055f,2.4f);
            }
        } else if (type == "shinysteel" || type == "metallic") m.surface = Surface::Metal;
        if (!result.emplace(id,m).second) throw Error("duplicate material " + to_string(id));
    }
    auto& target = cached && xml.size()+result.size()*sizeof(decltype(result)::value_type) <= slot_bytes
                 ? *cached : local;
    target = {std::move(xml),std::move(result)};
    return target;
}

using Files = std::map<int,fs::path>;
using Library = std::map<int,Files>;
struct Index {
    Library library;
    std::vector<fs::path::string_type> names;
};

// A directory mtime alone can miss a rename or a restored timestamp. Comparing
// the enumeration also preserves duplicate detection. Reordering costs a miss.
bool matches(const Index& index, const fs::path& dir, const Limits& limits) {
    if (index.names.empty()) return false;
    std::size_t i = 0;
    for (const auto& item : fs::directory_iterator(dir)) {
        checkpoint(limits);
        if (i == index.names.size() || index.names[i++] != item.path().native()) return false;
    }
    return i == index.names.size();
}

const Library& index_library(const fs::path& base, int lod, const Limits& limits, Index& local, Index* cached) {
    const auto dir = find(base,"lod"+to_string(lod));
    if (dir.empty()) return local.library;
    if (cached && matches(*cached,dir,limits)) return cached->library;
    std::size_t retained = 0;
    for (const auto& item : fs::directory_iterator(dir)) {
        checkpoint(limits);
        if (cached) {
            const auto& path = item.path().native();
            // Bound both path bytes and entry count in each of the six
            // directories. Larger libraries still work without retention.
            retained += sizeof(fs::path::string_type) + sizeof(Library::value_type)
                      + sizeof(Files::value_type) + 2*path.size()*sizeof(fs::path::value_type);
            if (retained <= slot_bytes) local.names.push_back(path);
            else cached = nullptr;
        }
        const auto name = lower(item.path().filename().string());
        const auto sep = name.find(".g");
        if (!sep || sep == name.npos || name.find_first_not_of("0123456789") != sep ||
            name.find_first_not_of("0123456789",sep+2) != name.npos) continue;
        const int id = number(name.substr(0,sep));
        const int sub = sep+2 == name.size() ? 0 : number(name.substr(sep+2));
        if (!local.library[id].emplace(sub,item.path()).second)
            throw Error("ambiguous geometry " + name);
    }
    if (!cached) return local.library;
    *cached = std::move(local);
    return cached->library;
}

assets::BrickGeometry geometry(const fs::path& path, const Limits& limits, std::uint32_t& checksum) {
    auto bytes = load(path,limits);
    checksum=crc32_z(0,bytes.data(),bytes.size());
    // Check the lengths of every count-controlled allocation before calling the reader.
    std::size_t offset=0;
    auto skip = [&](std::uint32_t count, unsigned stride) {
        if (count > (bytes.size()-offset)/stride) throw Error("truncated geometry " + path.string());
        offset += std::size_t(count)*stride;
    };
    auto read = [&]{
        skip(1,4);
        auto p = bytes.data()+offset-4;
        return p[0] | (p[1]<<8) | (p[2]<<16) | (std::uint32_t(p[3])<<24);
    };
    read();
    auto v=read(), i=read(), flags=read();
    if (!v || !i || i%3 || v>limits.max_vertices || i/3>limits.max_triangles || !(flags & 2))
        throw Error("invalid geometry counts, budget or missing normals " + path.string());
    skip(v,24+(flags&1)*8);
    skip(i,4);
    if (flags&16) { skip(read(),4); skip(i,4); }
    if (flags&32) { skip(read(),12); skip(i,4); }
    auto geom=assets::brick_geometry_parse(bytes);
    for (auto index : geom.indices) if (index >= v) throw Error("invalid triangle " + path.string());
    return geom;
}

Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}
Vec3 unit(Vec3 v) {
    const float norm=std::hypot(v[0],v[1],v[2]);
    if (!std::isfinite(norm) || norm==0) throw Error("degenerate normal or rotation axis");
    for (auto& x:v) x/=norm;
    return v;
}
struct Transform {
    Vec3 a{}, b{}, c{}, t{}, na{}, nb{}, nc{};
    bool mirror{};
    explicit Transform(const assets::LxfmlBone& bone) {
        if (bone.has_transformation) {
            const auto* p=bone.transform;
            a={p[0],p[1],p[2]}; b={p[3],p[4],p[5]}; c={p[6],p[7],p[8]}; t={p[9],p[10],p[11]};
        } else {
            const float rad=bone.angle*std::numbers::pi_v<float>/180.f;
            auto [x,y,z]=rad==0 ? Vec3{0,1,0} : unit({bone.ax,bone.ay,bone.az});
            const float k=std::cos(rad), s=std::sin(rad), r=1-k;
            a={k+x*x*r,y*x*r+s*z,z*x*r-s*y};
            b={x*y*r-s*z,k+y*y*r,z*y*r+s*x};
            c={x*z*r+s*y,y*z*r-s*x,k+z*z*r};
            t={bone.tx,bone.ty,bone.tz};
        }
        // Cofactor columns give the inverse-transpose up to determinant and normalization.
        na=cross(b,c); nb=cross(c,a); nc=cross(a,b);
        const auto det=a[0]*na[0]+a[1]*na[1]+a[2]*na[2];
        if (!std::isfinite(det) || det==0) throw Error("singular transform");
        mirror=det<0;
    }
    Vertex place(const assets::BrickVertex& source, const Material& material) const {
        Vertex v;
        const auto p=source.position, n=source.normal;
        for (int i=0;i<3;++i) {
            v.position[i]=p.x*a[i]+p.y*b[i]+p.z*c[i]+t[i];
            if (!std::isfinite(v.position[i])) throw Error("nonfinite vertex");
            v.normal[i]=(n.x*na[i]+n.y*nb[i]+n.z*nc[i])*(mirror?-1.f:1.f);
        }
        v.normal=unit(v.normal);
        if (!std::isfinite(source.u) || !std::isfinite(source.v)) throw Error("nonfinite UV");
        v.uv={source.u,source.v};
        v.color=material.color;
        v.glow=material.glow;
        return v;
    }
};
} // namespace

struct ResourceCache::State {
    Palette palette;
    std::array<Index,3> primary, supplemental;
};
ResourceCache::ResourceCache() = default;
ResourceCache::~ResourceCache() = default;
ResourceCache::ResourceCache(ResourceCache&&) noexcept = default;
ResourceCache& ResourceCache::operator=(ResourceCache&&) noexcept = default;
void ResourceCache::clear() noexcept { state_.reset(); }

static fs::path resource_root(const fs::path& client) {
    auto base=client.lexically_normal();
    if (!base.has_filename() && base.has_relative_path()) base=base.parent_path();
    return lower(base.filename().string())=="res" ? base : find(base,"res");
}

std::map<int, Color> read_palette(const fs::path& client, const Limits& limits) {
    std::map<int, Color> result;
    Palette data;
    palette(data,resource_root(client),limits);
    for (const auto& [id, material] : data.colors)
        result.emplace(id, material.color);
    return result;
}

Model assemble(std::span<const std::uint8_t> xml, const fs::path& client, const Limits& limits,
               ResourceCache* resources) {
    checkpoint(limits);
    detail::check_xml(xml,limits);
    const auto input=assets::lxfml_parse(xml);
    if (input.bricks.empty()) throw Error("no placed bricks");
    Model output;
    for (const auto& note:input.unmodeled) {
        if (note.find(" (not ")!=note.npos || note.find("/Part")!=note.npos || note.find("/Brick")!=note.npos)
            throw Error("unresolved LXFML data " + note.substr(0,160));
        output.warnings.push_back(note);
    }
    for (const auto& model:input.scene.models) for (const auto& group:model.groups)
        for (const auto& part:group.parts) {
            if (!part.sub_materials.empty() || !part.decorations.empty())
                throw Error("unsupported legacy overrides on part " + to_string(part.ref_id));
        }

    auto check_v2 = [](const auto& self, const auto& group) -> void {
        for (const auto& brick:group.bricks)
            if (!brick.sub_bricks.empty())
                throw Error("unsupported v2 subpart overrides on brick "+to_string(brick.brick_ref_id));
        for (const auto& sub:group.groups) self(self,sub);
    };
    for (const auto& model:input.v2_models) check_v2(check_v2,model);

    const auto root=resource_root(client);
    if (resources && !resources->state_) resources->state_ = std::make_unique<ResourceCache::State>();
    auto* state = resources ? resources->state_.get() : nullptr;
    Palette local_palette;
    const auto& colors = palette(local_palette,root,limits,&output,state ? &state->palette : nullptr).colors;
    const auto main=find(root,"brickprimitives");
    const auto extra=find(find(root,"bricks_ldd"),"brickprimitives");
    std::size_t vertices=0, triangles=0;
    std::set<int> glitter;
    std::map<int,std::size_t> subparts;
    for (int lod=0;lod<3;++lod) {
        Index primary, supplemental;
        const auto& library=index_library(main,lod,limits,primary,state ? &state->primary[lod] : nullptr);
        const auto& fallback=index_library(extra,lod,limits,supplemental,state ? &state->supplemental[lod] : nullptr);
        std::map<int,std::vector<assets::BrickGeometry>> cache;
        struct Missing { std::size_t count{}; int first{}; };
        std::map<int,Missing> missing;
        for (const auto& brick:input.bricks) {
            checkpoint(limits);
            if (brick.parts.empty()) throw Error("empty brick " + to_string(brick.ref_id));
            for (const auto& part:brick.parts) {
                checkpoint(limits);
                const int id=part.design_id;
                try {
                    if (part.bones.size()!=1) throw Error("missing transform or unsupported flex");
                    if (!part.decoration.empty()) for (auto dec:slots(part.decoration))
                        if (dec) throw Error("unsupported decoration "+to_string(dec));
                    const auto materials=slots(part.materials);
                    const Transform transform(part.bones.front());
                    if (!library.contains(id) && !fallback.contains(id)) {
                        auto& item=missing[id];
                        if (item.count++==0) item.first=part.ref_id;
                        continue;
                    }
                    auto& design=cache[id];
                    if (design.empty()) {
                        const auto& files=library.contains(id) ? library.at(id) : fallback.at(id);
                        if (library.contains(id) && fallback.contains(id)) {
                            const auto& other=fallback.at(id);
                            if (files.size()!=other.size() || !std::equal(files.begin(),files.end(),other.begin(),
                                [](const auto& a,const auto& b){return a.first==b.first;}))
                                throw Error("conflicting primary and supplemental subpart layout");
                        }
                        if (files.rbegin()->first!=static_cast<int>(files.size()-1))
                            throw Error("gap in geometry subparts");
                        if (subparts.try_emplace(id,files.size()).first->second != files.size())
                            throw Error("conflicting LOD subpart layout");
                        for (const auto& entry:files) {
                            auto key=std::to_string(lod)+"/"+std::to_string(id)+"/"+std::to_string(design.size());
                            design.push_back(geometry(entry.second,limits,output.resources[key]));
                        }
                    }
                    for (std::size_t sub=0;sub<design.size();++sub) {
                        int mid=sub<materials.size()?materials[sub]:0;
                        if (!mid) mid=materials.front();
                        if (!colors.contains(mid)) throw Error("unknown material " + to_string(mid));
                        const auto& color=colors.at(mid);
                        if (color.glitter && glitter.insert(mid).second)
                            output.warnings.push_back("glitter effect omitted for material "+to_string(mid));
                        const auto& geom=design[sub];
                        if (geom.vertices.size()>limits.max_vertices-vertices ||
                            geom.indices.size()/3>limits.max_triangles-triangles)
                            throw Error("model exceeds geometry budget");
                        vertices+=geom.vertices.size();
                        triangles+=geom.indices.size()/3;
                        auto& mesh=output.lods[lod].emplace_back();
                        mesh.brick=brick.ref_id; mesh.part=part.ref_id; mesh.design=id;
                        mesh.material=mid; mesh.surface=color.surface; mesh.has_uv=geom.has_uvs;
                        mesh.subpart=static_cast<int>(sub);
                        mesh.vertices.reserve(geom.vertices.size());
                        for (const auto& v:geom.vertices) mesh.vertices.push_back(transform.place(v,color));
                        mesh.indices=geom.indices;
                        if (transform.mirror) for (std::size_t i=0;i<mesh.indices.size();i+=3)
                            std::swap(mesh.indices[i+1],mesh.indices[i+2]);
                    }
                } catch (const std::runtime_error& e) {
                    throw Error("LOD"+to_string(lod)+" part "+to_string(part.ref_id)+
                                " design "+to_string(id)+": "+e.what());
                }
            }
        }
        if (!missing.empty()) {
            std::string message="LOD"+to_string(lod)+" missing designs (part count, first refID)";
            for (auto [id,item]:missing) message+=" "+to_string(id)+"("+to_string(item.count)+", "+to_string(item.first)+")";
            throw Error(message);
        }
    }
    return output;
}
} // namespace lu::brick
