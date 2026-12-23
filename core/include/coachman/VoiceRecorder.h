// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Listens to one spoken request: takes in what a microphone hears, finds out when the
// speaker is done, and gives the recording as a WAV file. It judges by loudness alone,
// against the noise of the car, and keeps time by the samples.
#pragma once

#include "coachman/Bytes.h"
#include "coachman/Messages.h"

#include <cstdint>

namespace coachman {

class VoiceRecorder
{
public:
    enum class State {
        Waiting,  // for the first word
        Speaking,
        Done,
        Nothing,  // nobody said anything
    };

    explicit VoiceRecorder(const AudioConfig &config);

    State feed(const uint8_t *samples, size_t size); // 16-bit little-endian; ignored once over
    State finish(); // the speaker says it is all
    State state() const { return m_state; }
    double level() const { return m_level; } // 0…1, for showing that we hear something
    double seconds() const;
    Bytes wav() const; // mono

private:
    void onFrame();

    AudioConfig m_config;
    State m_state = State::Waiting;
    Bytes m_partial; // of a sample
    Bytes m_pcm;     // mono
    size_t m_frameBytes;
    size_t m_frameStart = 0;
    double m_noise = 0; // dB below full scale
    int m_frames = 0;
    int m_loudInARow = 0;
    int m_spoken = 0; // frames
    int m_quiet = 0;  // frames since the last loud one
    double m_level = 0;
};

} // namespace coachman
