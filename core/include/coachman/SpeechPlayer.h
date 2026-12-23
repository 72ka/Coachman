// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plays spoken directions on the car's speech channel. While our own music plays, the
// car's sound is ours already: the music is just turned down. Otherwise the car is asked
// to turn its own sound down for a moment, and speaks our words over it.
#pragma once

#include "coachman/Bytes.h"
#include "coachman/Messages.h"

#include <deque>
#include <functional>
#include <string>

namespace coachman {

class SpeechPlayer
{
public:
    struct Callbacks // all required
    {
        std::function<void(int type)> requestFocus;
        std::function<bool()> musicPlays;    // ours, in the car
        std::function<void(bool)> duckMusic;
        std::function<void()> start;
        std::function<void()> stop;
        std::function<bool(int64_t nowUs)> hasRoom;
        std::function<void(uint64_t timestampUs, const uint8_t *, size_t)> send;
        std::function<void(const std::string &)> log;
    };

    SpeechPlayer(const AudioConfig &config, Callbacks callbacks);

    // 16-bit little-endian, one channel, at the given rate. Said after what is being said;
    // what waits longer than a few seconds is out of date and is dropped.
    void say(const Bytes &mono, uint32_t sampleRate, int64_t nowUs);
    void tick(int64_t nowUs); // every 20 ms or so while busy()
    bool busy() const { return m_state != State::Idle; }

    // Returns true if this was the answer to our question, and nobody else's business.
    bool onFocus(int state, bool unsolicited, int64_t nowUs);

private:
    enum class State { Idle, Asking, Speaking };
    struct Item
    {
        Bytes pcm;
        int64_t sinceUs;
    };
    void begin(int64_t nowUs);
    void finish(int64_t nowUs);

    AudioConfig m_config;
    Callbacks m_cb;
    size_t m_chunk;
    double m_bytesPerUs;
    State m_state = State::Idle;
    std::deque<Item> m_queue;
    Bytes m_current;
    size_t m_sent = 0;
    int64_t m_sinceUs = 0; // asking, or speaking
    bool m_asked = false;
};

} // namespace coachman
