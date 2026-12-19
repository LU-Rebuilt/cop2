#pragma once
#include "lu/brick/model.h"
#include <zlib.h>
#include <bit>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace lu::brick;
namespace fs=std::filesystem;
using Buffer=std::vector<std::uint8_t>;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
static void rejects(auto run, const std::string& fragment) {
    try { run(); }
    catch (const std::runtime_error& e) {
        if (std::string(e.what()).find(fragment)!=std::string::npos) return;
        throw;
    }
    throw std::runtime_error("expected rejection: "+fragment);
}
static void put(Buffer& b, std::uint32_t n, int size=4) {
    for (int i=0;i<size;++i) b.push_back(static_cast<std::uint8_t>(n>>(8*i)));
}
static Buffer zip(const std::string& name,const std::string& xml,bool duplicate=false,bool compress=false) {
    Buffer b;
    const auto n=static_cast<std::uint32_t>(xml.size());
    const auto width=static_cast<std::uint32_t>(name.size());
    Buffer payload(xml.begin(),xml.end());
    if (compress) {
        Buffer compressed(compressBound(n));
        uLongf len=compressed.size();
        require(compress2(compressed.data(),&len,payload.data(),n,6)==Z_OK,"fixture compression failed");
        // Remove the zlib header and Adler checksum for a raw ZIP deflate stream.
        payload.assign(compressed.begin()+2,compressed.begin()+len-4);
    }
    auto header=[&]{
        put(b,20,2); put(b,0,2); put(b,compress?8:0,2); put(b,0);
        put(b,crc32(0,reinterpret_cast<const Bytef*>(xml.data()),n));
        put(b,static_cast<std::uint32_t>(payload.size())); put(b,n); put(b,width);
    };
    put(b,0x04034b50); header();
    b.insert(b.end(),name.begin(),name.end());
    b.insert(b.end(),payload.begin(),payload.end());
    const auto start=static_cast<std::uint32_t>(b.size());
    const auto count=duplicate?2:1;
    for (int i=0;i<count;++i) {
        put(b,0x02014b50); put(b,20,2); header();
        put(b,0); put(b,0,2); put(b,0); put(b,0);
        b.insert(b.end(),name.begin(),name.end());
    }
    const auto end=static_cast<std::uint32_t>(b.size());
    put(b,0x06054b50); put(b,0); put(b,count,2); put(b,count,2);
    put(b,end-start); put(b,start); put(b,0,2);
    return b;
}
static Buffer triangle() {
    Buffer b;
    put(b,0x42473031); put(b,3); put(b,3); put(b,2);
    for (float v : {0.f,0.f,0.f, 1.f,0.f,0.f, 0.f,1.f,0.f,
                    0.f,0.f,1.f, 0.f,0.f,1.f, 0.f,0.f,1.f}) put(b,std::bit_cast<std::uint32_t>(v));
    put(b,0); put(b,1); put(b,2);
    return b;
}
static void save(const fs::path& path,const Buffer& data) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()),data.size());
    require(bool(out),"fixture write failed");
}
