// See recording.hpp.
#include "app/recording.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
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

bool read(std::istream &in, Pads &pads) {
    uint16_t held = 0;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        size_t frame;
        std::string what;
        if (!(words >> frame >> what)) continue;                    // (a comment)
        if (frame > pads.size()) pads.resize(frame, held);
        if (what == "end") return true;
        held = buttons(what);
    }
    return false;
}

bool load(const char *path, Pads &pads) {
    std::ifstream file(path);
    if (!file) {
        std::fprintf(stderr, "can't read %s\n", path);
        return false;
    }
    read(file, pads);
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
