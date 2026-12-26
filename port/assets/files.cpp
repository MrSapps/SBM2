#include "files.hpp"

#include <cstdio>
#include <sys/stat.h>

namespace assets {

bool read_file(const std::string &path, Bytes &out) {
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    uint8_t part[65536];
    while (const size_t n = std::fread(part, 1, sizeof part, f)) out.insert(out.end(), part, part + n);
    const bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

static bool write_bytes(const std::string &path, const void *data, size_t size) {
    for (size_t slash = path.find('/', 1); slash != std::string::npos; slash = path.find('/', slash + 1))
        mkdir(path.substr(0, slash).c_str(), 0755);
    FILE *f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(data, 1, size, f) == size;
    return std::fclose(f) == 0 && ok;
}

bool write_file(const std::string &path, const Bytes &data) { return write_bytes(path, data.data(), data.size()); }
bool write_file(const std::string &path, const std::string &text) { return write_bytes(path, text.data(), text.size()); }

std::string address_text(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%06X", unsigned(v));
    return b;
}

}  // namespace assets
