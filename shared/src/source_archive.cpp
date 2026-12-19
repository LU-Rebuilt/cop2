#include "lu/brick/model.h"

#include "lego/lxfml/lxf_archive.h"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace lu::brick {
namespace {
using Bytes = std::span<const std::uint8_t>;
using Buffer = std::vector<std::uint8_t>;

} // namespace

namespace detail {
Buffer materials_xml(Bytes data, const Limits& limits) {
    return assets::read_brick_archive_entry(data,"Materials.xml",limits.max_input_bytes);
}

// Limit recursion before handing untrusted bytes to the recursive XML reader.
void check_xml(Bytes data, const Limits& limits) {
    if (data.empty() || data.size() > limits.max_input_bytes) throw std::runtime_error("invalid XML size");
    const std::string_view xml(reinterpret_cast<const char*>(data.data()),data.size());
    std::size_t depth = 0, pos = 0;
    while ((pos = xml.find('<',pos)) != xml.npos) {
        if (xml.substr(pos,4) == "<!--") {
            const auto end = xml.find("-->",pos+4);
            if (end == xml.npos) throw std::runtime_error("unterminated XML comment");
            pos = end+3;
            continue;
        }
        if (xml.substr(pos,2) == "<!") throw std::runtime_error("unsupported XML declaration");
        if (xml.substr(pos,2) == "<?") {
            const auto end = xml.find("?>",pos+2);
            if (end == xml.npos) throw std::runtime_error("unterminated processing instruction");
            pos = end+2;
            continue;
        }
        auto end = pos+1;
        char quote = 0;
        for (;end < xml.size();++end) {
            const char ch = xml[end];
            if (ch=='<') throw std::runtime_error("malformed XML tag");
            if (quote) {
                if (ch==quote) quote = 0;
            } else if (ch=='>' ) break;
            else if (ch=='"' || ch=='\'') quote = ch;
        }
        if (end==xml.size()) throw std::runtime_error("unterminated XML tag");
        if (xml[pos+1] == '/') {
            if (!depth) throw std::runtime_error("unbalanced XML");
            --depth;
        } else if (xml[end-1] != '/' && ++depth > 128) {
            throw std::runtime_error("XML exceeds nesting limit");
        }
        pos = end+1;
    }
    if (depth) throw std::runtime_error("unbalanced XML");
}
} // namespace detail

Buffer read_xml(Bytes source, const Limits& limits) {
    if (source.empty() || source.size() > limits.max_input_bytes) throw std::runtime_error("invalid model size");
    Buffer result;
    if (source.size() >= 2 && source[0]=='P' && source[1]=='K') result = assets::read_lxf(source,limits.max_input_bytes);
    else result.assign(source.begin(), source.end());
    detail::check_xml(result,limits);
    return result;
}
} // namespace lu::brick
