#include "files.h"
#include <fstream>
#include <iostream>
#include <random>
using namespace cop2;
int main() try {
    auto dir=fs::temp_directory_path()/("cop2-files-"+std::to_string(std::random_device{}()));
    if(!fs::create_directory(dir)) return 1;
    auto input=dir/"source",first=dir/"first",second=dir/"second";
    std::ofstream(input)<<"source";
    std::ofstream(first)<<"old";
    auto old=read_file(first,10);
    auto bytes=read_file(input,10);
    {
        Outputs o(input,true);
        auto rejects=[&](auto path) {
            try { o.stage(path,bytes); } catch(const std::runtime_error&) { return; }
            throw std::runtime_error("unsafe output accepted");
        };
        rejects(input);
        o.stage(first,bytes);
        rejects(first);
        o.stage(second,bytes);
#ifdef _WIN32
        rejects(dir/"SECOND");
#endif
        fs::create_directory(second);
        try { o.publish(); return 1; } catch(const std::runtime_error&) {}
    }
    if(read_file(first,10)!=old || read_file(input,10)!=bytes || !fs::is_directory(second)) return 1;
    for(auto& p:{input,first,second,dir}) fs::remove(p);
} catch(const std::exception& e) { std::cerr<<e.what();return 1; }
