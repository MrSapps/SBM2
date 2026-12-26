// Between a voice's commands and its steps.
#pragma once
#include "song.hpp"

namespace assets {

// Longer than any tune the driver has room for.
constexpr int kLongestNote = 1 << 20;

// The MIDI key of the driver's lowest note, and of the first drum.
constexpr int kLowestKey = 12, kFirstDrumKey = 36, kNotesInOctave = 12;

// What a command changes for the notes after it (each voice for itself).
struct VoiceState {
    int octave = 2, transpose = 0;
    bool drums = false;
    bool swing = false;              // the shortest length is 2 and 1 ticks in turn

    void take(const Op &command);
};

// A stretch of one note, or of silence, as the driver has it: lengths tied to each other.
struct Piece {
    int length;
    bool spelled;                    // its length as a number, not as one of the set
    bool tie;
    bool operator==(const Piece &o) const { return length == o.length && spelled == o.spelled && tie == o.tie; }
};
using Pieces = std::vector<Piece>;

// Which of the set's lengths it is (1-7), 0 for none.
int length_number(int length_set, int length, bool swing);
int length_of(int length_set, int number, bool swing);
// The plain way to write `length`; the last piece is `tied` to what follows.
// (Under kLongestNote.)
Pieces plain_pieces(int length_set, int length, bool swing, bool tied);
// The plain way from one octave to another.
Code octave_steps(int from, int to);

bool play(const Song &song, const Code &code, VoiceState &state, Steps &out);

}  // namespace assets
