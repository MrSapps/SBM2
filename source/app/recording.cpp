// See recording.hpp.
#include "app/recording.hpp"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "game/input.hpp"

namespace recording {
namespace {

struct Name { const char *name; core::Button button; };
constexpr Name kNames[] = {
    {"up", core::kUp}, {"down", core::kDown}, {"left", core::kLeft}, {"right", core::kRight},
    {"a", core::kA}, {"b", core::kB}, {"x", core::kX}, {"y", core::kY}, {"l", core::kL}, {"r", core::kR},
    {"start", core::kStart}, {"select", core::kSelect},
};

using File = std::unique_ptr<FILE, int (*)(FILE *)>;

uint16_t buttons(std::string text) {
    uint16_t held = 0;
    for (char *name = std::strtok(text.data(), "+"); name; name = std::strtok(nullptr, "+"))
        for (const Name &n : kNames)
            if (!std::strcmp(name, n.name)) held |= n.button;
    return held;
}

std::string text(uint16_t held) {
    std::string out;
    for (const Name &n : kNames)
        if (held & n.button) out += (out.empty() ? "" : "+") + std::string(n.name);
    return out.empty() ? "none" : out;
}

}  // namespace

bool load(const char *path, Pads &pads) {
    const File file(std::fopen(path, "r"), std::fclose);
    if (!file) {
        std::fprintf(stderr, "can't read %s\n", path);
        return false;
    }
    char line[256], what[200];
    uint16_t held = 0;
    while (std::fgets(line, sizeof line, file.get())) {
        unsigned long frame;
        if (std::sscanf(line, "%lu %199s", &frame, what) != 2) continue;   // (a comment)
        if (frame > pads.size()) pads.resize(frame, held);
        if (!std::strcmp(what, "end")) break;
        held = buttons(what);
    }
    return true;
}

bool save(const char *path, const Pads &pads) {
    FILE *file = std::fopen(path, "w");
    if (!file) {
        std::fprintf(stderr, "can't write %s\n", path);
        return false;
    }
    for (size_t i = 0; i < pads.size(); i++)
        if (i == 0 || pads[i] != pads[i - 1]) std::fprintf(file, "%zu %s\n", i, text(pads[i]).c_str());
    std::fprintf(file, "%zu end\n", pads.size());
    return std::fclose(file) == 0;
}

}  // namespace recording
