// The scenes' task records and animated sprites: see scene_tasks.hpp.
#include "scene_tasks.hpp"

#include "core.hpp"
#include "wram.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The scene sprites' high OAM bits: which bits of the byte (the x's ninth bit and the size, per sprite) to keep
// and which to set, by the sprite's slot in its group of four and its two bits (CC:75CB, CC:75DB).
inline uint8_t oam_high_keep(uint16_t index) { return wram::rom8(0xCC75CBu + index); }
inline uint8_t oam_high_set(uint16_t index) { return wram::rom8(0xCC75DBu + index); }
}  // namespace rom

namespace scene_task {
namespace {

constexpr uint32_t kRecords = 0x7F0000;
constexpr uint16_t kHead = kRecordSize;             // the list's head and tail records are the first two
constexpr uint16_t kTail = 2 * kRecordSize;
constexpr uint16_t kListEnd = kRecordCount * kRecordSize;
constexpr uint16_t kNone = 0xFFFF;                  // the link past the tail
constexpr uint16_t kBookkeepingCode = 0x7981;       // what the head and tail run (CC:7981: nothing)
constexpr uint8_t kBookkeepingBank = 0xCC;
constexpr uint8_t kHeadPriority = 0x00, kTailPriority = 0xFF;

// A record's fields (offsets from its start).
enum Field : uint16_t {
    kCode = 0x00,        // 3 bytes: the code the task runs
    kPriority = 0x03,    // the list is ordered by it, the lowest first
    kPrevious = 0x04,    // the links of the list
    kNext = 0x06,
    kScript = 0x08,      // 3 bytes: the animation's frame table
    kFrames = 0x0B,
    kFrame = 0x0C,
    kDelay = 0x0D,
    kFlags = 0x0E,
    kXFraction = 0x10,   // the position: a fraction byte, then the pixel word
    kX = 0x11,
    kYFraction = 0x13,
    kY = 0x14,
};

// The animation flags.
enum Flags : uint8_t {
    kPaletteCycling = 0x01,
    kPaletteBits = 0x0E,
    kPriorityBits = 0x30,
    kMirrored = 0x40,
    kFlipBits = 0xC0,
};

// A frame table entry is 4 bytes: the pieces' pointer and the frame's delay. The pieces list is a count, then
// 4 bytes a piece.
constexpr unsigned kFrameShift = 2;
constexpr uint8_t kFrameDelay = 3;
constexpr uint16_t kPieceSize = 4;
enum PieceField : uint8_t { kPieceX = 0, kPieceY = 1, kPieceTile = 2, kPieceAttributes = 3 };
enum PieceAttribute : uint8_t {
    kWide = 0x20,          // a 16 pixel sprite (the size bit)
    kKeepAttributes = 0xCF,
    kKeepNonPalette = 0xF1,
};
constexpr uint8_t kMirrorWidth = 8, kMirrorWideWidth = 16;

// The sprite buffer the NMI copies to the PPU: 4 bytes a sprite from the cursor, and the table of every four
// sprites' high bits behind it.
constexpr uint32_t kOamCursor = 0x7F4000;
constexpr uint16_t kOamFull = 0x2400;
constexpr uint32_t kOamHigh = 0x7E2400;
constexpr uint16_t kCursorSpriteMask = 0x01F0, kCursorSpriteShift = 4, kCursorSlotMask = 0x0C;
constexpr uint16_t kSizeBit = 2, kHighBitsMask = 3;
constexpr uint16_t kOffScreen = 0xE0;
constexpr uint16_t kLowestOnScreen = 0x20;          // (y + 32 must not carry into the high byte)
constexpr uint8_t kLowByteMask = 0xFF;

// A sign-extended byte (the original tests bit 7 and fills the high byte).
uint16_t extend(uint8_t v) { return (v & 0x80) ? uint16_t(0xFF00 | v) : uint16_t(v); }

uint32_t record(uint16_t task, Field f = kCode) { return kRecords + task + f; }

// A 24-bit pointer the way the original keeps one: a word that wraps, and its bank.
class Far {
public:
    Far(uint32_t bank, uint16_t word) : bank_(uint8_t(bank)), word_(word) {}
    uint8_t at(uint32_t offset) const { return PeekLong8((uint32_t(bank_) << 16) + word_ + offset); }
    uint16_t word() const { return word_; }
    void advance(uint16_t by) { word_ = uint16_t(word_ + by); }

private:
    uint8_t bank_;
    uint16_t word_;
};

// The sprite buffer's write pointer: the original steps the pointer's low byte only.
class OamSlot {
public:
    OamSlot() : base_(wram::ptr24(kOamCursor) & 0xFFFF00), low_(uint8_t(wram::u16(kOamCursor))) {}
    void put(uint8_t v) {
        WriteLong8(base_ | low_, v);
        low_++;
    }

    // The sprite's x and size bits go in the table behind the buffer, and the cursor moves on (when there is
    // room: a full buffer keeps overwriting its last sprite).
    static void finish(uint16_t high_bits) {
        const uint16_t cursor = wram::u16(kOamCursor);
        const uint32_t at = kOamHigh + ((cursor & kCursorSpriteMask) >> kCursorSpriteShift);
        const uint16_t k = uint16_t((cursor & kCursorSlotMask) + (high_bits & kHighBitsMask));
        wram::u8(at) = uint8_t((rom::oam_high_keep(k) & wram::u8(at)) | rom::oam_high_set(k));
        const uint16_t next = uint16_t(cursor + kPieceSize);
        if (next < kOamFull) wram::u16(kOamCursor) = next;
    }

private:
    uint32_t base_;
    uint8_t low_;
};

// The attributes a piece gets from its animation: the priority bits, and the palette added to its own.
uint8_t shifted_palette(uint8_t flags, uint8_t attributes) {
    return uint8_t((attributes & kKeepNonPalette) | (((flags & kPaletteBits) + attributes) & kPaletteBits));
}

}  // namespace

// ---- the list ----

std::optional<uint16_t> TaskList::find(uint16_t code) {
    for (uint16_t at = kHead; at != kHead + kListEnd; at = uint16_t(at + kRecordSize))
        if (wram::u16(kRecords + at + kCode) == code) return at;
    return std::nullopt;
}

std::optional<uint16_t> TaskList::insert(uint32_t code, uint8_t priority, uint16_t parent) {
    uint16_t at = kHead;
    while (wram::u16(kRecords + at + kCode) != 0) {
        at = uint16_t(at + kRecordSize);
        if (at == kHead + kListEnd) return std::nullopt;
    }
    const uint32_t me = kRecords + at;
    wram::u16(me + kCode) = uint16_t(code);
    wram::u16(me + kCode + 1) = uint16_t(code >> 8);
    wram::u16(me + kXFraction) = 0;
    wram::u16(me + kYFraction) = 0;
    wram::u16(me + kX) = wram::u16(record(parent, kX));
    wram::u16(me + kY) = wram::u16(record(parent, kY));
    wram::u8(me + kPriority) = priority;
    // before the first record of higher priority (the tail's is the highest)
    uint16_t next = kHead;
    for (unsigned guard = 0; guard < kRecordCount; guard++) {
        if (wram::u8(kRecords + next + kPriority) > priority) {
            const uint16_t before = wram::u16(kRecords + next + kPrevious);
            wram::u16(me + kPrevious) = before;
            wram::u16(kRecords + next + kPrevious) = at;
            wram::u16(me + kNext) = next;
            wram::u16(kRecords + before + kNext) = at;
            break;
        }
        next = wram::u16(kRecords + next + kNext);
    }
    return at;
}

void TaskList::remove(uint16_t at) {
    const uint16_t previous = wram::u16(record(at, kPrevious)), next = wram::u16(record(at, kNext));
    wram::u16(record(previous, kNext)) = next;
    wram::u16(record(next, kPrevious)) = previous;
    for (uint32_t i = 0; i < 4; i++) wram::u8(record(at) + i) = 0;   // (the code and the priority; the links stay)
}

void TaskList::clear() {
    for (uint16_t at = 0; at < kListEnd; at++) wram::u8(kRecords + at) = 0;
    const struct { uint16_t at, previous, next; uint8_t priority; } ends[] = {
        {kHead, 0, kTail, kHeadPriority}, {kTail, kHead, kNone, kTailPriority}};
    for (const auto &e : ends) {
        wram::u16(kRecords + e.at + kCode) = kBookkeepingCode;
        wram::u8(kRecords + e.at + kCode + 2) = kBookkeepingBank;
        wram::u8(kRecords + e.at + kPriority) = e.priority;
        wram::u16(kRecords + e.at + kPrevious) = e.previous;
        wram::u16(kRecords + e.at + kNext) = e.next;
    }
}

// ---- the animation ----

void Animation::start(uint32_t script) const {
    const uint32_t frames = (script & 0xFF0000) | uint16_t(script + 1);   // (the table starts after the count)
    wram::u8(record(task_, kFrames)) = PeekLong8(script);
    wram::u8(record(task_, kFrame)) = 0;
    wram::u16(record(task_, kScript)) = uint16_t(frames);
    wram::u8(record(task_, kScript) + 2) = uint8_t(frames >> 16);
    wram::u8(record(task_, kDelay)) = PeekLong8(frames + kFrameDelay);
}

namespace {

// The sprite pieces of one frame, drawn at the task's position into the sprite buffer.
class PieceDrawer {
public:
    PieceDrawer(uint16_t task, Far pieces, unsigned count, bool whole_frame)
        : task_(task), pieces_(pieces), count_(count), whole_frame_(whole_frame) {}

    void draw() {
        do {
            draw_piece();
            pieces_.advance(kPieceSize);
        } while (--count_ & kLowByteMask);
    }
    uint16_t end() const { return pieces_.word(); }
    bool end_overflowed() const { return overflowed_; }

private:
    void draw_piece() {
        const uint8_t flags = wram::u8(record(task_, kFlags));
        OamSlot oam;
        const uint8_t attributes_in = pieces_.at(kPieceAttributes);
        uint16_t x;
        if (whole_frame_ && (flags & kMirrored)) {
            // mirrored: the piece's x is taken from the other side of the task (its width away)
            const uint16_t width = (attributes_in & kWide) ? kMirrorWideWidth : kMirrorWidth;
            const uint16_t word = uint16_t(pieces_.at(kPieceX) | pieces_.at(kPieceY) << 8);
            x = uint16_t(0 - word - width);
        } else {
            x = pieces_.at(kPieceX);
        }
        x = uint16_t(extend(uint8_t(x)) + wram::u16(record(task_, kX)));
        oam.put(uint8_t(x));
        uint16_t high_bits = whole_frame_ ? ((x >> 8) & 1) : 0;   // the x's ninth bit
        const uint16_t y = uint16_t(extend(pieces_.at(kPieceY)) + wram::u16(record(task_, kY)));
        if (whole_frame_ && ((y + kLowestOnScreen) & 0xFF00)) oam.put(uint8_t(kOffScreen));   // (hidden: off the screen)
        else oam.put(uint8_t(y));
        oam.put(pieces_.at(kPieceTile));
        uint8_t attributes = attributes_in & kKeepAttributes;
        if (whole_frame_) attributes ^= flags & kFlipBits;
        attributes |= flags & kPriorityBits;
        if (whole_frame_ && (flags & kPaletteCycling) && (attributes & kPaletteBits) == kCyclingPalette)
            attributes = uint8_t((attributes & kKeepAttributes) | kCyclingPalette);
        else
            attributes = shifted_palette(flags, attributes);
        oam.put(attributes);
        if (attributes_in & kWide) high_bits += kSizeBit;
        OamSlot::finish(high_bits);
        overflowed_ = end_sum_overflows(pieces_.word());
    }
    static bool end_sum_overflows(uint16_t word) { return !(word & 0x8000) && ((word + kPieceSize) & 0x8000); }

    static constexpr uint8_t kCyclingPalette = 0x08;
    uint16_t task_;
    Far pieces_;
    unsigned count_;
    bool whole_frame_;
    bool overflowed_ = false;
};

}  // namespace

Animation::FrameEnd Animation::draw_frame() const {
    const uint32_t script = wram::ptr24(record(task_, kScript));
    const uint8_t script_low = uint8_t(script), script_high = uint8_t(script >> 8), bank = uint8_t(script >> 16);
    const unsigned low = uint8_t(wram::u8(record(task_, kFrame)) << kFrameShift) + script_low;
    const uint32_t table = (uint32_t(bank) << 16) | uint32_t(uint8_t(script_high + (low > 0xFF))) << 8 | (low & 0xFF);
    // (V of the byte add that made the table's high byte)
    bool overflow = script_high == 0x7F && low > 0xFF;
    const Far pieces_pointer(table >> 16, uint16_t(table));
    const Far pieces(pieces_pointer.at(2), uint16_t(pieces_pointer.at(0) | pieces_pointer.at(1) << 8));
    const uint8_t count = pieces.at(0);
    FrameEnd end{FrameEnd::Step::Waiting, count != 0, 0, overflow, 0, table};
    if (count) {
        Far first = pieces;
        first.advance(1);
        PieceDrawer drawer(task_, first, count, true);
        drawer.draw();
        end.pieces_end = drawer.end();
        end.overflow = drawer.end_overflowed();
    }
    const uint8_t delay = uint8_t(wram::u8(record(task_, kDelay)) - 1);
    end.delay = delay;
    if (delay) {
        wram::u8(record(task_, kDelay)) = delay;
        return end;
    }
    const uint8_t next = uint8_t(wram::u8(record(task_, kFrame)) + 1);
    uint32_t entry;
    if (next >= wram::u8(record(task_, kFrames))) {
        end.step = FrameEnd::Step::Wrapped;
        wram::u8(record(task_, kFrame)) = 0;
        entry = script;
    } else {
        end.step = FrameEnd::Step::Advanced;
        wram::u8(record(task_, kFrame)) = next;
        const unsigned moved = uint8_t(next << kFrameShift) + script_low;
        entry = (uint32_t(bank) << 16) | uint32_t(uint8_t(script_high + (moved > 0xFF))) << 8 | (moved & 0xFF);
        end.overflow = script_high == 0x7F && moved > 0xFF;
    }
    end.table = entry;
    end.delay = PeekLong8(entry + kFrameDelay);
    wram::u8(record(task_, kDelay)) = end.delay;
    return end;
}

Animation::PiecesEnd Animation::draw_pieces() const {
    const Far table(wram::u8(record(task_, kScript) + 2), wram::u16(record(task_, kScript)));
    const Far list(table.at(2), uint16_t(table.at(0) | table.at(1) << 8));
    const uint8_t count = list.at(0);
    Far first = list;
    first.advance(1);
    PieceDrawer drawer(task_, first, count, false);
    drawer.draw();
    return {drawer.end(), drawer.end_overflowed()};
}

// ---- the registers the originals leave ----

namespace {
constexpr uint32_t kDpPointer = 0x6A;      // the script, code or frame table the routines take or leave here
constexpr uint32_t kDpPriority = 0x40;
constexpr uint32_t kDpRecord = 0x70;       // the record a find or an insert leaves (24 bits: word, bank)
constexpr uint32_t kDpRecordBank = 0x72;
constexpr uint8_t kRecordBank = 0x7F;
constexpr uint16_t kFirstRecord = kHead;
constexpr uint16_t kYAfterFrame = 3, kYAfterEmptyFrame = 2, kYAfterInsert = 6;

void leave_record_pointer(uint16_t at) {
    wram::u16(kDpRecord) = at;
    wram::u8(kDpRecordBank) = kRecordBank;
}
}  // namespace

void leave_start(uint32_t script, uint16_t task) {
    const uint16_t frames = uint16_t(script + 1);
    const uint8_t delay = wram::u8(record(task, kDelay));
    wram::u16(kDpPointer) = frames;
    SetM8(true);
    g_cpu->a = uint16_t(frames & 0xFF00) | delay;
    g_cpu->y = kFrameDelay;
    SetNZ8(delay);
}

void leave_frame(const Animation::FrameEnd &end, uint16_t a_before) {
    wram::u16(kDpPointer) = uint16_t(end.table);
    wram::u8(kDpPointer + 2) = uint8_t(end.table >> 16);
    SetM8(true);
    g_cpu->y = (end.step != Animation::FrameEnd::Step::Waiting || end.pieces) ? kYAfterFrame : kYAfterEmptyFrame;
    g_cpu->a = uint16_t((end.pieces ? end.pieces_end : a_before) & 0xFF00) | end.delay;
    SetNZ8(end.delay);
    SetFlag(FC, end.step == Animation::FrameEnd::Step::Wrapped);
    SetFlag(FV, end.overflow);
}

void leave_found(std::optional<uint16_t> found) {
    wram::u16(kDpRecord) = kFirstRecord;
    wram::u8(kDpRecordBank) = kRecordBank;
    SetM8(false);
    SetFlag(FV, 0);
    if (!found) {
        g_cpu->a = g_cpu->y = kListEnd;
        SetNZ16(0);          // (the compare of the last offset with the end)
        SetFlag(FC, 1);
        return;
    }
    leave_record_pointer(*found);
    g_cpu->y = uint16_t(*found - kFirstRecord);
    g_cpu->a = *found;
    SetNZ16(*found);
    SetFlag(FC, 0);
}

void leave_inserted(std::optional<uint16_t> inserted) {
    SetM8(false);
    SetFlag(FV, 0);
    if (!inserted) {         // (the original never gets here)
        g_cpu->a = g_cpu->y = kListEnd;
        SetFlag(FC, 1);
        return;
    }
    leave_record_pointer(*inserted);
    g_cpu->y = kYAfterInsert;
    g_cpu->a = *inserted;
    SetNZ16(*inserted);
    SetFlag(FC, 0);
}

void leave_cleared(uint16_t) {
    SetM8(false);
    g_cpu->y = 0;
    g_cpu->a = kNone;
    SetNZ16(kNone);
}

void leave_pieces(const Animation::PiecesEnd &end) {
    SetM8(true);
    g_cpu->a = end.end;
    g_cpu->y = kYAfterFrame;
    SetNZ8(0);
    SetFlag(FC, 0);
    SetFlag(FV, end.overflow);
}

}  // namespace scene_task

// ---- hook adapters: the code generated from the ROM calls these ----

extern "C" void SceneTasks_AnimStart(void) {
    const uint32_t script = wram::ptr24(0x6A);
    scene_task::Animation(g_cpu->x).start(script);
    scene_task::leave_start(script, g_cpu->x);
    Ret_RTL();
}
extern "C" void SceneTasks_AnimDrawFrame(void) {
    const uint16_t a = g_cpu->a;
    scene_task::leave_frame(scene_task::Animation(g_cpu->x).draw_frame(), a);
    Ret_RTL();
}
extern "C" void SceneTasks_AnimDrawPieces(void) {
    scene_task::leave_pieces(scene_task::Animation(g_cpu->x).draw_pieces());
    Ret_RTL();
}
extern "C" void SceneTasks_FindRecord(void) {
    scene_task::leave_found(scene_task::TaskList::find(wram::u16(0x6A)));
    Ret_RTL();
}
extern "C" void SceneTasks_Insert(void) {
    scene_task::leave_inserted(scene_task::TaskList::insert(wram::ptr24(0x6A), wram::u8(0x40), g_cpu->x));
    Ret_RTL();
}
extern "C" void SceneTasks_InsertDefault(void) {
    wram::u8(0x40) = scene_task::TaskList::kDefaultPriority;
    SceneTasks_Insert();
}
extern "C" void SceneTasks_Clear(void) {
    scene_task::TaskList::clear();
    scene_task::leave_cleared(g_cpu->x);
    Ret_RTL();
}
