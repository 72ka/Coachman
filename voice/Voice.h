// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Turns text into speech on the phone itself, in American English (Flite).
#pragma once

#include "coachman/Bytes.h"

#include <cstdint>
#include <string>

namespace coachman {

// 16-bit little-endian samples, one channel. Call it from one thread at a time; it takes
// a fraction of the time the words do.
bool synthesize(const std::string &text, Bytes &pcm, uint32_t &sampleRate);

} // namespace coachman
