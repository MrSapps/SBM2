// What the game's tables are and where: those the code names (tables.cpp), and those found by following them.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "listing.hpp"

namespace assets {

struct Table {
    uint32_t at;
    uint32_t size;                    // 0: up to the next thing. What pointers in it point to is followed
    const char *kind;
    int in_row;                       // groups of values in a row
    const char *what, *where;         // for the comment: what it is, the file in source/game that uses it
};
extern const std::vector<Table> kTables;
// The files that have a name of their own, by the address they start at.
struct NamedFile { uint32_t from; const char *name; };
extern const std::vector<NamedFile> kTableFiles;
// Tables this game has no use for: its code does what they say, or nothing ever read them.
struct Unused { uint32_t at, size; };
extern const std::vector<Unused> kUnused;

class TableFinder {
public:
    explicit TableFinder(const Bytes &rom);

    // A row the caller knows; false if there is one already.
    bool add(Row row);
    // The rows of a stretch nothing else has, in order; between them may be bytes nobody knows.
    std::vector<Row> rows(uint32_t from, uint32_t to) const;

private:
    struct Start { const char *kind; int in_row; uint32_t size; std::string note; };

    uint8_t u8(uint32_t a) const;
    uint16_t u16(uint32_t a) const { return uint16_t(u8(a) | u8(a + 1) << 8); }
    uint32_t u24(uint32_t a) const { return u16(a) | uint32_t(u8(a + 2)) << 16; }

    // Object animations: scripts of steps, pictures of pieces.
    void objects();
    void object_kind(int kind);
    void script_list(uint32_t at, const std::string &note);
    void script(uint32_t at);
    void picture(uint32_t at);
    void stages();
    // The scenes' and bosses' sprites: scripts of frames, lists of sprites.
    void scenes(uint32_t from, uint32_t to);
    bool scene_script(uint32_t at, uint32_t from, uint32_t to) const;
    bool sprites(uint32_t at, uint32_t from, uint32_t to) const;
    bool taken(uint32_t at, uint32_t size) const;

    void follow(std::map<uint32_t, Start> &starts, uint32_t from, uint32_t to) const;
    Start pointed_at(const Start &from, uint32_t at, uint32_t first, uint32_t last) const;
    uint32_t path_size(uint32_t at, uint32_t last) const;
    void split(std::vector<Row> &out, uint32_t at, uint32_t to, const Start &start) const;

    const Bytes &rom_;
    std::map<uint32_t, Row> rows_;
};

}  // namespace assets
