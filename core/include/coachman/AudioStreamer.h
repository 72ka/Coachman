// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Decides when the phone's sound goes to the car. Feed it everything the phone plays,
// silence included; it asks the car for the sound when there is something to hear,
// sends it with a small lead, and gives the car its own sound back after a silence.
// When the car takes the sound (radio, a call), the player is paused, as on Android.
#pragma once

#include "coachman/Bytes.h"
#include "coachman/Messages.h"

#include <deque>
#include <functional>
#include <string>

namespace coachman {

class AudioStreamer
{
public:
    struct Callbacks // all required
    {
        std::function<void(int type)> requestFocus; // AudioFocus::Gain or Release
        std::function<void()> start;                // open the stream
        std::function<void()> stop;
        std::function<bool(int64_t nowUs)> hasRoom; // the car can take another message
        std::function<void(uint64_t timestampUs, const uint8_t *, size_t)> send;
        std::function<bool()> pausePlayer; // false if nothing was playing
        std::function<void()> resumePlayer;
        std::function<void(const std::string &)> log;
    };

    AudioStreamer(const AudioConfig &config, Callbacks callbacks);

    // 16-bit little-endian samples; nowUs is any steady clock.
    void feed(const uint8_t *data, size_t size, int64_t nowUs);
    void tick(int64_t nowUs); // about once a second
    void onFocus(int state, bool unsolicited, int64_t nowUs);
    void onUnderflow(int64_t nowUs);
    void finish(int64_t nowUs); // the car may have its sound back
    void setDucked(bool on) { m_ducked = on; } // quieter, while directions are spoken
    void setHeld(bool on) { m_held = on; } // keep the car's sound through a silence, while we listen to the driver
    void onPlayPressed(); // the driver wants music, even if the car took the sound before

    bool active() const { return m_active; } // there is something to hear, and it is ours to play
    size_t chunkBytes() const { return m_chunk; }

private:
    struct Chunk
    {
        uint64_t timestampUs;
        Bytes data;
    };

    void onChunk(Bytes &&chunk, int64_t nowUs);
    void pump(int64_t nowUs);
    void ask(int64_t nowUs);
    void retry(int64_t nowUs);
    void closeStream(int64_t nowUs);
    void yield(bool transient, int64_t nowUs);
    size_t chunksFor(int ms) const;

    AudioConfig m_config;
    Callbacks m_cb;
    size_t m_chunk;
    Bytes m_partial;
    bool m_ducked = false;
    bool m_held = false;
    float m_gain = 1;
    std::deque<Chunk> m_queue;

    bool m_active = false;
    bool m_focus = false;
    bool m_started = false;
    bool m_priming = false;
    bool m_yielded = false;     // the car took the sound; wait until the player starts again
    bool m_pausedByCar = false; // for a while only: play on when the car is done
    int64_t m_lastSoundUs = -1;
    int64_t m_lastFeedUs = 0;

    int64_t m_askAgainUs = 0; // 0: no question is open
    int m_asked = 0;
    int m_refused = 0;
    bool m_releaseSent = false; // before asking again, so one "loss" may answer that

    int64_t m_firstUs = 0;
    uint64_t m_chunks = 0;
    int64_t m_startedUs = 0;
    int64_t m_roomierUntilUs = 0;
    uint64_t m_sent = 0, m_dropped = 0;
    int m_underflows = 0;
};

} // namespace coachman
