// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Voice.h"

#include <cstdio>
#include <fstream>

int main(int argc, char **argv)
{
    coachman::Bytes pcm;
    uint32_t rate = 0;
    const std::string text = argc > 1 ? argv[1] : "In 500 feet, turn left onto East Cervantes Street.";
    const bool ok = coachman::synthesize(text, pcm, rate);
    const double seconds = rate ? double(pcm.size()) / 2 / rate : 0;
    std::printf("%u Hz, %.1f s\n", rate, seconds);
    if (argc > 2)
        std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char *>(pcm.data()), long(pcm.size()));
    return ok && rate == 16000 && seconds > 2 && seconds < 8 ? 0 : 1;
}
