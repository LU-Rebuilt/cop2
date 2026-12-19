#include "source_fixture.h"
#include <algorithm>
#include <chrono>
#include <iterator>

namespace {
Buffer colors(int red) {
    return zip("materials.xml", "<Materials><Material MatID=\"4\" Red=\"" + std::to_string(red) +
        "\" Green=\"75\" Blue=\"255\" Alpha=\"255\"/></Materials>");
}

void replace_bytes(const fs::path& path, const Buffer& data) {
    auto stamp = fs::last_write_time(path);
    require(fs::file_size(path) == data.size(),"replacement size");
    save(path,data);
    fs::last_write_time(path,stamp);
}

void invalidation() {
    const auto root = fs::temp_directory_path()/("cop2-cache-"+std::to_string(std::random_device{}()));
    require(fs::create_directory(root),"temporary directory");
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir,ec); }
    } cleanup{root};
    const auto a = root/"a"/"res", b = root/"b"/"res";
    auto shifted = triangle();
    shifted[18] = 128;
    shifted[19] = 191; // First vertex x = -1.0f
    for (const auto& res : {a,b}) {
        save(res/"brickdb.zip",colors(res==a ? 11 : 33));
        for (int lod = 0; lod < 3; ++lod)
            save(res/"brickprimitives"/("lod"+std::to_string(lod))/"2.g",triangle());
    }
    const std::string raw=R"(<LXFML versionMajor="5"><Bricks><Brick refID="4" designID="2"><Part refID="7" designID="2" materials="4"><Bone refID="1" transformation="1,0,0,0,1,0,0,0,1,0,0,0"/></Part></Brick></Bricks></LXFML>)";
    const Buffer xml(raw.begin(),raw.end());
    ResourceCache cache;
    const auto verify = [&](const fs::path& client, int red, float x) {
        auto m = assemble(xml,client,{},&cache);
        const auto& v = m.lods.front().front().vertices.front();
        require(v.position[0] == x && v.color[0] == red/255.f,"stale model");
        require(m.resources == assemble(xml,client).resources,"stale resource fingerprint");
    };
    verify(a,11,0);
    verify(a,11,0);
    replace_bytes(a/"brickdb.zip",colors(22));
    verify(a,22,0);
    const auto lod = a/"brickprimitives"/"lod0";
    replace_bytes(lod/"2.g",shifted);
    verify(a,22,-1);
    verify(b,33,0);
    verify(a,22,-1);
    const auto stamp = fs::last_write_time(lod);
    save(lod/"2.g0",triangle());
    fs::last_write_time(lod,stamp);
    rejects([&]{ assemble(xml,a,{},&cache); },"ambiguous geometry");
    fs::remove(lod/"2.g0");
    fs::rename(lod/"2.g",lod/"3.g");
    fs::last_write_time(lod,stamp);
    rejects([&]{ assemble(xml,a,{},&cache); },"missing designs");
    save(a/"bricks_ldd"/"brickprimitives"/"lod0"/"2.g",triangle());
    verify(a,22,0);
    Limits low;
    low.max_vertices = 2;
    rejects([&]{ assemble(xml,a,low,&cache); },"budget");
    std::stop_source stop;
    low.cancel = stop.get_token();
    stop.request_stop();
    rejects([&]{ assemble(xml,a,low,&cache); },"canceled");
    cache.clear();
    verify(a,22,0);
}

// Optional arguments: effective client directory followed by models to benchmark.
// Compare identical jobs in alternating order after warming the OS file cache.
void benchmark(const fs::path& client, const fs::path& model) {
    std::ifstream in(model,std::ios::binary);
    const auto xml = read_xml(Buffer(std::istreambuf_iterator<char>(in),{}));
    const auto expected = assemble(xml,client);
    ResourceCache cache;
    const auto warm = assemble(xml,client,{},&cache);
    require(write_nif(warm).bytes == write_nif(expected).bytes,"NIF mismatch");
    std::array<std::vector<double>,2> times;
    for (int trial=0; trial<11; ++trial) {
        for (int i=0; i<2; ++i) {
            const auto reuse = (trial+i)%2;
            const auto start = std::chrono::steady_clock::now();
            const auto out = assemble(xml,client,{},reuse ? &cache : nullptr);
            const auto elapsed = std::chrono::steady_clock::now()-start;
            times[reuse].push_back(std::chrono::duration<double,std::milli>(elapsed).count());
            require(out.resources==expected.resources && out.warnings==expected.warnings,"model mismatch");
        }
    }
    for (auto& samples : times) std::sort(samples.begin(),samples.end());
    std::cout << model.filename().string() << " median assembly ms (11 runs) uncached "
              << times[0][5] << " cached " << times[1][5] << '\n';
}
}

int main(int argc, char** argv) try {
    invalidation();
    for (int i=2; i<argc; ++i) benchmark(argv[1],argv[i]);
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
