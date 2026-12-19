#include "cop2/process.h"
#include <algorithm>
#include <stdexcept>

using namespace lu::brick;
void check(bool result) {
    if (!result) throw std::runtime_error("material invariant failed");
}

int main() {
    Model input;
    for (auto& lod : input.lods) {
        for (int i = 1; i <= 3; ++i) {
            Mesh m;
            m.material = 194;
            m.brick = i;
            m.surface = Surface::Transparent;
            m.vertices.resize(3);
            for (auto& v : m.vertices) v.color = {.55f,.4f,.2f,.43f};
            lod.push_back(m);
        }
    }
    std::reverse(input.lods[1].begin(),input.lods[1].end());
    auto output = input;
    cop2::Settings settings;
    cop2::apply_materials(output, settings);
    for (unsigned i=0; i<3; ++i) {
        auto color=output.lods[0][i].vertices[0].color;
        check(color == output.lods[1][2-i].vertices[0].color);
        check(color == output.lods[2][i].vertices[2].color);
        check(color[3] == .43f);
        check(color != input.lods[0][i].vertices[0].color);
    }
    auto changed = input;
    settings.seed = 123;
    cop2::apply_materials(changed,settings);
    check(changed.lods[0][0].vertices[0].color != output.lods[0][0].vertices[0].color);
    settings.variation = 0;
    auto plain = input;
    cop2::apply_materials(plain, settings);
    check(plain.lods[0][0].vertices[0].color == input.lods[0][0].vertices[0].color);
}
