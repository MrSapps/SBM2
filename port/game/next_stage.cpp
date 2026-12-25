// The stage the game goes on to: see next_stage.hpp.
#include "next_stage.hpp"

#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace stage {
namespace {

constexpr uint16_t kStagesAWorld = 8, kStageBits = 0x000F, kWorldBits = 0x00F0, kOneWorld = 0x10;
constexpr uint16_t kFirstWorldPast = 0x58, kEnd = 0x60;   // (stage numbers from $58 on are past the fifth world)

}  // namespace

void NextStage::advance() {
    uint16_t next = uint16_t(wram::u16(wram::addr::CurrentStage) + 1);
    if (next >= kFirstWorldPast) next = kEnd;
    else if ((next & kStageBits) >= kStagesAWorld) next = uint16_t((next & kWorldBits) + kOneWorld);
    wram::u16(wram::addr::CurrentStage) = next;
}

}  // namespace stage

extern "C" void NextStage_Advance(void) { stage::NextStage::advance(); Ret_RTL(); }
