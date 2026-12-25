// The console's registers: see hardware.hpp.
#include "hardware.hpp"

namespace hw {

void run(const Dma &dma) {
    constexpr uint16_t kChannels = 0x4300, kStart = 0x420B;
    enum Field : uint16_t { Mode = 0, Port = 1, Source = 2, SourceBank = 4, Bytes = 5 };
    const uint16_t channel = uint16_t(kChannels + (dma.channel << 4));
    write(channel + Mode, dma.mode);
    write(channel + Port, dma.port);
    write16(channel + Source, uint16_t(dma.source));
    write(channel + SourceBank, uint8_t(dma.source >> 16));
    write16(channel + Bytes, dma.bytes);
    write(kStart, uint8_t(1u << dma.channel));
}

}  // namespace hw
