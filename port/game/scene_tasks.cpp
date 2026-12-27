// The scenes' task records and animated sprites: see scene_tasks.hpp.
#include "scene_tasks.hpp"

#include "sprites.hpp"
#include "shared_constants.hpp"
#include "state.hpp"
#include "data.hpp"

namespace scene_task {

using scene::Task;

namespace {

constexpr uint16_t kHead = TaskList::kHead, kTail = kHead + 1;
constexpr uint8_t kHeadPriority = 0x00, kTailPriority = 0xFF;

// Of TaskRecord::look.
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

constexpr uint16_t kBelowTheScreen = 225;
constexpr uint16_t kLowestOnScreen = 0x20;          // (y + 32 must not carry into the high byte)
constexpr uint8_t kLowByteMask = 0xFF;

// A sign-extended byte (the original tests bit 7 and fills the high byte).
uint16_t extend(uint8_t v) { return (v & 0x80) ? uint16_t(0xFF00 | v) : uint16_t(v); }

// A 24-bit pointer the way the original keeps one: a word that wraps, and its high byte.
class Far {
public:
    Far(uint32_t bank, uint16_t word) : bank_(uint8_t(bank)), word_(word) {}
    uint8_t at(uint32_t offset) const { return data::byte((uint32_t(bank_) << 16) + word_ + offset); }
    void advance(uint16_t by) { word_ = uint16_t(word_ + by); }

private:
    uint8_t bank_;
    uint16_t word_;
};

// (When there is no room, the last sprite is replaced again and again.)
void put_sprite(uint16_t x, uint16_t y, uint8_t tile, uint8_t attributes, bool large) {
    constexpr int kLast = 127;
    GraphicsState &graphics = g_state->graphics;
    sprites::put(graphics.sprites[graphics.next_sprite], x, y, tile, attributes, large);
    if (graphics.next_sprite < kLast) ++graphics.next_sprite;
}

// The attributes a piece gets from its animation: the priority bits, and the palette added to its own.
uint8_t shifted_palette(uint8_t flags, uint8_t attributes) {
    return uint8_t((attributes & kKeepNonPalette) | (((flags & kPaletteBits) + attributes) & kPaletteBits));
}

}  // namespace

// ---- the list ----

std::optional<Task> TaskList::find(Task::State state) {
    for (uint16_t n = kHead; n < kMostTasks; n++)
        if (Task(n).does(state)) return Task(n);
    return std::nullopt;
}

std::optional<Task> TaskList::insert(Task::State state, uint8_t priority, Task parent) {
    const auto free = find(nullptr);
    if (!free) return std::nullopt;
    const Task t = *free;
    const uint16_t x = parent->x, y = parent->y;
    *t.operator->() = {};
    t.go_on(state);
    t.place(x, y);
    t->priority = priority;
    // (the tail's priority is the highest)
    Task next(kHead);
    while (next->priority <= priority) next = Task(next->after);
    const Task before(next->before);
    t->before = before.number();
    t->after = next.number();
    before->after = next->before = t.number();
    return t;
}

void TaskList::remove(Task task) {
    Task(task->before)->after = task->after;
    Task(task->after)->before = task->before;
    task->state = nullptr;
}

void TaskList::clear() {
    for (TaskRecord &record : g_state->scene.tasks) record = {};
    const Task head(kHead), tail(kTail);
    head.go_on(scene::idle);
    head->priority = kHeadPriority;
    head->after = kTail;
    tail.go_on(scene::idle);
    tail->priority = kTailPriority;
    tail->before = kHead;
    tail->after = kListEnd;
}

// ---- the animation ----

void Animation::start(uint32_t script) const {
    const uint32_t frames = (script & 0xFF0000) | uint16_t(script + 1);   // (the table starts after the count)
    task_->pictures = data::byte(script);
    task_->picture = 0;
    task_->script = frames;
    task_->picture_frames = data::byte(frames + kFrameDelay);
}

namespace {

// The pieces of one frame, drawn at the task's position.
class PieceDrawer {
public:
    PieceDrawer(Task task, Far pieces, unsigned count, bool whole_frame)
        : task_(task), pieces_(pieces), count_(count), whole_frame_(whole_frame) {}

    void draw() {
        do {
            draw_piece();
            pieces_.advance(kPieceSize);
        } while (--count_ & kLowByteMask);
    }

private:
    void draw_piece() {
        const uint8_t flags = task_->look;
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
        x = uint16_t(extend(uint8_t(x)) + task_->x);
        if (!whole_frame_) x &= 0xFF;
        uint16_t y = uint16_t(extend(pieces_.at(kPieceY)) + task_->y);
        if (whole_frame_ && ((y + kLowestOnScreen) & 0xFF00)) y = kBelowTheScreen;
        uint8_t attributes = attributes_in & kKeepAttributes;
        if (whole_frame_) attributes ^= flags & kFlipBits;
        attributes |= flags & kPriorityBits;
        if (whole_frame_ && (flags & kPaletteCycling) && (attributes & kPaletteBits) == kCyclingPalette)
            attributes = uint8_t((attributes & kKeepAttributes) | kCyclingPalette);
        else
            attributes = shifted_palette(flags, attributes);
        put_sprite(x, y, pieces_.at(kPieceTile), attributes, attributes_in & kWide);
    }

    static constexpr uint8_t kCyclingPalette = 0x08;
    Task task_;
    Far pieces_;
    unsigned count_;
    bool whole_frame_;
};

// A list of pieces: their count, then the pieces. (The original draws a frame of none as nothing; pieces drawn
// without their frame are counted down from the count, so none would be 256.)
enum class Draw { WholeFrame, PiecesOnly };
void draw_list(Task task, Far list, Draw how) {
    const uint8_t count = list.at(0);
    if (!count && how == Draw::WholeFrame) return;
    list.advance(1);
    PieceDrawer(task, list, count, how == Draw::WholeFrame).draw();
}

}  // namespace

bool Animation::draw_frame() const {
    const uint32_t script = task_->script;
    const uint8_t script_low = uint8_t(script), script_high = uint8_t(script >> 8), bank = uint8_t(script >> 16);
    // (the original adds the frame's offset a byte at a time: it wraps inside 256 bytes, its carry goes on)
    const auto frame_entry = [&](uint8_t frame) {
        const unsigned low = uint8_t(frame << kFrameShift) + script_low;
        return (uint32_t(bank) << 16) | uint32_t(uint8_t(script_high + (low > 0xFF))) << 8 | (low & 0xFF);
    };
    const uint32_t table = frame_entry(task_->picture);
    const Far pieces_pointer(table >> 16, uint16_t(table));
    draw_list(task_, Far(pieces_pointer.at(2), uint16_t(pieces_pointer.at(0) | pieces_pointer.at(1) << 8)), Draw::WholeFrame);

    if (--task_->picture_frames) return false;
    const uint8_t next = uint8_t(task_->picture + 1);
    const bool wrapped = next >= task_->pictures;
    task_->picture = wrapped ? 0 : next;
    task_->picture_frames = data::byte((wrapped ? script : frame_entry(next)) + kFrameDelay);
    return wrapped;
}

void Animation::draw_pieces() const {
    const Far table(task_->script >> 16, uint16_t(task_->script));
    draw_list(task_, Far(table.at(2), uint16_t(table.at(0) | table.at(1) << 8)), Draw::PiecesOnly);
}

}  // namespace scene_task
