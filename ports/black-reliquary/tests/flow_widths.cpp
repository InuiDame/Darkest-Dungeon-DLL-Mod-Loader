// Only inspect the reviewed bytes in the profile; never run game code.
#include "runtime_profile.h"
#include "prologue.h"
#include <cstdio>
int main()
{
    for (const auto& pin : dd_port::br_flow) {
        const char* why = nullptr;
        if (ddc::hook::ComputeStealLength(pin.entry, pin.size, 5, &why) != pin.size) {
            std::fprintf(stderr, "BR flow %x: %s\n", pin.body, why ? why : "bad length");
            return 1;
        }
    }
    std::puts("PASS: actual nine flow prefixes accepted by production Win32 decoder.");
    return 0;
}
