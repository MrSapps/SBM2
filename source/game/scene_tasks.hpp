// The list of a scene's tasks, and the animated sprites they show.
#pragma once
#include <cstdint>
#include <optional>

#include "scene.hpp"

namespace scene_task {

class TaskList {
public:
    static constexpr uint8_t kDefaultPriority = 0x80;
    static constexpr uint16_t kHead = 1;

    static std::optional<scene::Task> find(scene::Task::State state);
    // A new task, in the list before the first one of higher priority, that starts where `parent` is. Nothing when
    // every record is in use.
    static std::optional<scene::Task> insert(scene::Task::State state, uint8_t priority, scene::Task parent);
    // It keeps its links: the list goes on after a task that has ended itself.
    static void remove(scene::Task task);
    // Every record emptied, the screen's own too; the list has only its head and its tail.
    static void clear();
};

// The animation a task shows: a script (a list of frames, each a list of sprite pieces and a delay).
class Animation {
public:
    explicit Animation(scene::Task task) : task_(task) {}

    // Starts from the script at `script`: its first byte is the number of frames, then come the frames (4 bytes
    // each: the pieces' pointer, the delay).
    void start(uint32_t script) const;

    // Draws the frame, counts its delay down, and steps on when it is spent. True when the script starts over.
    bool draw_frame() const;
    // Draws the sprite pieces the script's pointer leads to (no frame stepping).
    void draw_pieces() const;

private:
    scene::Task task_;
};

}  // namespace scene_task
