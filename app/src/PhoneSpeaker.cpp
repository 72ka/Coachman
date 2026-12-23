// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PhoneSpeaker.h"

#include <pulse/simple.h>

#include <algorithm>

PhoneSpeaker::~PhoneSpeaker()
{
    stop();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_quit = true;
    }
    m_wake.notify_all();
    if (m_thread.joinable())
        m_thread.join();
}

void PhoneSpeaker::play(const coachman::Bytes &mono, uint32_t sampleRate)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_queue.push_back({mono, sampleRate});
        m_skip = false;
    }
    if (!m_thread.joinable())
        m_thread = std::thread([this] { run(); });
    m_wake.notify_all();
}

void PhoneSpeaker::stop()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_queue.clear();
    m_skip = true;
}

void PhoneSpeaker::run()
{
    for (;;) {
        Item item;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_wake.wait(lock, [this] { return m_quit || !m_queue.empty(); });
            if (m_quit)
                return;
            item = std::move(m_queue.front());
            m_queue.pop_front();
        }
        pa_sample_spec spec{PA_SAMPLE_S16LE, item.rate, 1};
        pa_simple *out = pa_simple_new(nullptr, "Coachman", PA_STREAM_PLAYBACK, nullptr, "Directions", &spec, nullptr,
                                       nullptr, nullptr);
        if (!out)
            continue;
        const size_t piece = item.rate / 10 * 2;
        for (size_t at = 0; at < item.pcm.size() && !m_skip; at += piece)
            if (pa_simple_write(out, item.pcm.data() + at, std::min(piece, item.pcm.size() - at), nullptr) < 0)
                break;
        if (m_skip)
            pa_simple_flush(out, nullptr);
        else
            pa_simple_drain(out, nullptr);
        pa_simple_free(out);
    }
}
