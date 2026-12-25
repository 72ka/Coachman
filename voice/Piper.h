// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Neural Czech voice: a Piper (VITS) model run with sherpa-onnx. Built only when
// third_party/piper is present (tools/fetch-piper.sh fetches the prebuilt library,
// the model, its tokens and espeak-ng-data).
#pragma once

#include "coachman/Bytes.h"

#include <cstdint>
#include <string>

namespace coachman {

// 16-bit little-endian mono samples, like synthesize(). Call from one thread at a time.
// Returns false if the engine or the model could not be loaded.
bool synthesizePiper(const std::string &text, Bytes &pcm, uint32_t &sampleRate);

} // namespace coachman
