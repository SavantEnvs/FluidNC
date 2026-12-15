// Feeds input bytes into the simulator's Console channel, exactly as bytes arriving on the
// serial console would be queued (realtime characters are acted on, the rest is line-buffered).
#include <cstddef>
#include <cstdint>

#include "Channel.h"

extern Channel& Console;  // FluidNC/posix/Console.cpp

void sim_console_push(const char* data, size_t len) {
    Console.push(reinterpret_cast<const uint8_t*>(data), len);
}

size_t sim_console_queued() {
    return Console.queued_bytes();
}
