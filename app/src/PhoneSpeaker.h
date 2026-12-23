// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plays spoken directions on the phone itself, for the preview.
#pragma once

#include "coachman/Bytes.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

class PhoneSpeaker
{
public:
    ~PhoneSpeaker();
    void play(const coachman::Bytes &mono, uint32_t sampleRate); // after what is playing
    void stop();

private:
    struct Item
    {
        coachman::Bytes pcm;
        uint32_t rate;
    };
    void run();

    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Item> m_queue;
    std::thread m_thread; // started when first needed
    bool m_quit = false;
    std::atomic<bool> m_skip{false};
};
