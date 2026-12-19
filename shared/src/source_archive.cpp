#include "lu/brick/model.h"

#include <zlib.h>
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace lu::brick {
namespace {
using Bytes = std::span<const std::uint8_t>;
using Buffer = std::vector<std::uint8_t>;

Bytes slice(Bytes data, std::size_t off, std::size_t size) {
    if (off > data.size() || size > data.size() - off)
        throw std::runtime_error("truncated ZIP record");
    return data.subspan(off, size);
}
std::uint32_t u16(Bytes data, std::size_t pos) {
    const auto b = slice(data, pos, 2);
    return b[0] | (b[1] << 8);
}
std::uint32_t u32(Bytes data, std::size_t pos) {
    return u16(data, pos) | (u16(data, pos + 2) << 16);
}

bool matches(Bytes name, std::string_view expected) {
    return std::equal(name.begin(), name.end(), expected.begin(), expected.end(),
        [](unsigned char a, unsigned char b) {
            auto lower = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; };
            return lower(a) == lower(b);
        });
}

// Read only a named root entry. No archive-controlled path ever reaches the filesystem.
Buffer extract(Bytes data, std::string_view expected, const Limits& limits) {
    if (data.size() < 22 || data.size() > limits.max_input_bytes)
        throw std::runtime_error("invalid ZIP size");
    auto end = data.size() - 22;
    while (u32(data,end) != 0x06054b50 || end + 22 + u16(data,end+20) != data.size()) {
        if (!end || data.size() - end >= 65535 + 22)
            throw std::runtime_error("missing ZIP end record");
        --end;
    }
    const auto count = u16(data,end+10);
    const std::size_t dir = u32(data,end+16);
    if (u32(data,end+4) || count != u16(data,end+8) || dir > end || end-dir != u32(data,end+12))
        throw std::runtime_error("unsupported split, ZIP64 or malformed archive");
    const auto records = slice(data,dir,end-dir);
    Bytes entry, name;
    std::size_t pos = 0;
    for (std::uint32_t i=0; i<count; ++i) {
        const auto h = slice(records,pos,46);
        if (u32(h,0) != 0x02014b50) throw std::runtime_error("invalid ZIP directory");
        const auto n = slice(records,pos+46,u16(h,28));
        pos += 46 + n.size() + u16(h,30) + u16(h,32);
        if (!matches(n,expected)) continue;
        if (!entry.empty()) throw std::runtime_error("ambiguous ZIP entry " + std::string(expected));
        entry = h;
        name = n;
    }
    if (pos != records.size()) throw std::runtime_error("invalid ZIP directory length");
    if (entry.empty()) throw std::runtime_error("missing ZIP entry " + std::string(expected));

    const auto payload = data.first(dir);
    const std::size_t off = u32(entry,42);
    const auto h = slice(payload,off,30);
    const auto localName = slice(payload,off+30,u16(h,26));
    const auto method = u16(entry,10);
    const auto flags = u16(entry,8);
    if (u32(h,0) != 0x04034b50 || u16(entry,34) || (flags & ~0x080eU) ||
        u16(h,6) != flags || u16(h,8) != method ||
        !std::equal(localName.begin(), localName.end(), name.begin(), name.end()) ||
        (!(flags & 8) && (u32(h,14)!=u32(entry,16) || u32(h,18)!=u32(entry,20) || u32(h,22)!=u32(entry,24))))
        throw std::runtime_error("encrypted or inconsistent ZIP entry");
    const auto input = slice(payload,off+30+name.size()+u16(h,28),u32(entry,20));
    const auto size = u32(entry,24);
    if (!size || size > limits.max_input_bytes || size > std::numeric_limits<uInt>::max() ||
        input.size() > std::numeric_limits<uInt>::max())
        throw std::runtime_error("invalid or excessive ZIP output size");
    Buffer output;
    if (method == 0 && size == input.size()) {
        output.assign(input.begin(),input.end());
    } else if (method == 8) {
        output.resize(size);
        z_stream stream{};
        stream.next_in = const_cast<Bytef*>(input.data());
        stream.avail_in = static_cast<uInt>(input.size());
        stream.next_out = output.data();
        stream.avail_out = size;
        if (inflateInit2(&stream,-MAX_WBITS) != Z_OK) throw std::runtime_error("deflate setup failed");
        const auto rc = inflate(&stream,Z_FINISH);
        inflateEnd(&stream);
        if (rc != Z_STREAM_END || stream.total_in != input.size() || stream.total_out != size)
            throw std::runtime_error("invalid ZIP deflate stream");
    } else throw std::runtime_error("unsupported ZIP compression or inconsistent size");
    if (crc32(0,output.data(),size) != u32(entry,16)) throw std::runtime_error("ZIP CRC mismatch");
    return output;
}
} // namespace

namespace detail {
Buffer materials_xml(Bytes data, const Limits& limits) {
    return extract(data,"Materials.xml",limits);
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
    if (source.size() >= 2 && source[0]=='P' && source[1]=='K') result = extract(source,"IMAGE100.LXFML",limits);
    else result.assign(source.begin(), source.end());
    detail::check_xml(result,limits);
    return result;
}
} // namespace lu::brick
