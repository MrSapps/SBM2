// The scenes' task records and animated sprites (CC bank). A scene runs as a list of tasks: each is a 64-byte
// record in bank $7F (the code it runs, its place in the list, its position, and the animation it shows).
//
// Replaces CC:7810 and 780A (a task is inserted into the list by its priority), CC:78F0 (a task is found by
// its code), CC:78B5 (a task ends), CC:791F (the list is emptied), CC:72C0 (an animation starts), CC:73ED (a frame is drawn into
// the sprite buffer and its delay counted down) and CC:72EA (the same without the frame stepping).
//
// The adapters are for the fuzz.
#pragma once
#include <cstdint>
#include <optional>

namespace scene_task {

// The records: $7F0000 holds the screen's own task, then come the 63 of the list, from the head at $7F0040.
constexpr uint16_t kRecordSize = 0x40;
constexpr uint16_t kRecordCount = 64;

class TaskList {
public:
    static constexpr uint8_t kDefaultPriority = 0x80;

    // CC:78F0  The record whose code is `code` (a 3-byte pointer's low word), if there is one.
    static std::optional<uint16_t> find(uint16_t code);
    // CC:7810  A new record that runs `code`, placed in the list before the first one of higher priority, and
    // starting where the task `parent` is. Nothing when every record is in use (the original never returns).
    static std::optional<uint16_t> insert(uint32_t code, uint8_t priority, uint16_t parent);
    // CC:780A  The same with the priority nearly every task has.
    static std::optional<uint16_t> insert(uint32_t code, uint16_t parent) { return insert(code, kDefaultPriority, parent); }
    // CC:78B5  The task is taken out of the list and its record is free again.
    static void remove(uint16_t record);
    // CC:791F  Every record emptied, the list holding only its head and tail.
    static void clear();
};

// The animation a task shows: a script (a list of frames, each a list of sprite pieces and a delay).
class Animation {
public:
    explicit Animation(uint16_t task) : task_(task) {}

    // CC:72C0  Starts from the script at `script`: its first byte is the number of frames, then come the
    // frames (4 bytes each: the pieces' pointer, the delay).
    void start(uint32_t script) const;

    // CC:73ED  Draws the frame into the sprite buffer, counts its delay down, and steps on when it is spent.
    // True when the script starts over.
    bool draw_frame() const;
    // CC:72EA  Draws the sprite pieces the script's pointer leads to (no frame stepping).
    void draw_pieces() const;

private:
    uint16_t task_;
};

}  // namespace scene_task

extern "C" {
void SceneTasks_AnimStart(void);        // CC:72C0  (the script at [$6A])
void SceneTasks_AnimDrawFrame(void);    // CC:73ED
void SceneTasks_AnimDrawPieces(void);   // CC:72EA
void SceneTasks_FindRecord(void);       // CC:78F0  (the code in $6A)
void SceneTasks_Insert(void);           // CC:7810  (code $6A, priority $40)
void SceneTasks_InsertDefault(void);    // CC:780A
void SceneTasks_Clear(void);            // CC:791F
}
