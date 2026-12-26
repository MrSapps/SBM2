// The driver's commands as MIDI has them: which controller stands for which, and in what numbers.
#pragma once
#include <cstdint>

#include "song.hpp"

namespace assets {

constexpr int kDrumChannel = 9, kMicrosecondsInMinute = 60000000;
constexpr int kFine = 32;                 // the controller with the lowest bit of a value is this much further on
constexpr int kEchoController = 91, kDrumController = 29, kOn = 127;
constexpr int kBendUnit = 16;             // 1/256 semitone, for a bend range of two semitones
constexpr int kPanLeft = 30;              // the driver's pan: 0 is right

enum class Scale { Byte, Signed, Pan };
struct Controller { Do what; int argument; int number; Scale scale; };
constexpr Controller kControllers[] = {
    {Do::Volume, 0, 7, Scale::Byte}, {Do::Pan, 0, 10, Scale::Pan}, {Do::EchoVolume, 0, 12, Scale::Byte}, {Do::EchoVolume, 1, 13, Scale::Byte},
    {Do::Vibrato, 0, 14, Scale::Byte}, {Do::Vibrato, 1, 15, Scale::Byte}, {Do::VibratoDelay, 0, 16, Scale::Byte}, {Do::Gate, 0, 17, Scale::Byte},
    {Do::Phase, 0, 18, Scale::Byte}, {Do::VolumeAdd, 0, 19, Scale::Signed}, {Do::Echo, 0, 20, Scale::Byte}, {Do::Echo, 1, 21, Scale::Byte},
    {Do::Echo, 2, 22, Scale::Byte}, {Do::Transpose, 0, 23, Scale::Signed}, {Do::TransposeAdd, 0, 24, Scale::Signed}, {Do::Slide, 0, 25, Scale::Byte},
    {Do::Slide, 1, 26, Scale::Byte}, {Do::Slide, 2, 27, Scale::Byte}, {Do::SlideOff, -1, 28, Scale::Byte},
};

inline const Controller *controller(int number) {
    for (const Controller &c : kControllers) if (c.number == number) return &c;
    return nullptr;
}

}  // namespace assets
