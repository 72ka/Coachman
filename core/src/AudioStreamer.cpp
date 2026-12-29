// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "coachman/AudioStreamer.h"

#include "coachman/Ids.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace coachman {

namespace {
constexpr int64_t kSecond = 1000000;
constexpr int64_t kSilenceUs = 3 * kSecond;  // this long means the music is over
constexpr int64_t kPlayedAgainUs = kSecond;  // a gap like this after the car took the sound
constexpr int64_t kFirstWaitUs = kSecond;    // for the car's answer
constexpr int64_t kNextWaitUs = 2 * kSecond;
constexpr int kMaxAsks = 5;
constexpr int kMaxRefusals = 3;
constexpr int kWaitingMs = 1000; // kept while the car decides
constexpr int kLeadMs = 200;     // sent ahead, so a late message is no gap
constexpr int kBacklogMs = 260;
constexpr int kRoomierMs = 520;  // for a while after the car ran dry
constexpr int64_t kRoomierUs = 30 * kSecond;
constexpr float kDucked = 0.25f;

bool isSilent(const Bytes &b)
{
    for (size_t i = 0; i + 1 < b.size(); i += 2)
        if (std::abs(int(int16_t(uint16_t(b[i] | (b[i + 1] << 8))))) > 8)
            return false;
    return true;
}

const char *focusName(int state)
{
    switch (state) {
    case AudioFocus::StateGain: return "it is ours";
    case AudioFocus::StateGainTransient: return "it is ours for now";
    case AudioFocus::StateLoss: return "the car keeps it";
    case AudioFocus::StateLossCanDuck: return "ours, but quieter";
    case AudioFocus::StateLossTransient: return "the car needs it for a while";
    case AudioFocus::StateGainMediaOnly: return "ours for music";
    case AudioFocus::StateGuidanceOnly: return "ours for directions only";
    default: return "unknown answer";
    }
}
} // namespace

AudioStreamer::AudioStreamer(const AudioConfig &config, Callbacks callbacks)
    : m_config(config), m_cb(std::move(callbacks))
{
    // The official phone's message sizes.
    const size_t frames = config.sampleRate == 44100 || config.sampleRate == 48000 ? 2048 : 1024;
    m_chunk = frames * config.channels * 2;
}

size_t AudioStreamer::chunksFor(int ms) const
{
    const size_t bytes = size_t(ms) * m_config.sampleRate / 1000 * m_config.channels * 2;
    return (bytes + m_chunk - 1) / m_chunk;
}

void AudioStreamer::feed(const uint8_t *data, size_t size, int64_t nowUs)
{
    m_lastFeedUs = nowUs;
    while (size > 0) {
        const size_t n = std::min(size, m_chunk - m_partial.size());
        m_partial.insert(m_partial.end(), data, data + n);
        data += n;
        size -= n;
        if (m_partial.size() == m_chunk) {
            Bytes chunk;
            chunk.swap(m_partial);
            onChunk(std::move(chunk), nowUs);
        }
    }
}

void AudioStreamer::onChunk(Bytes &&chunk, int64_t nowUs)
{
    const bool sound = !isSilent(chunk);
    const int64_t before = m_lastSoundUs;
    if (sound || (m_held && m_active))
        m_lastSoundUs = nowUs;

    if (m_yielded) {
        // What still arrives is the player winding down, unless it was quiet in between.
        if (!sound || (before >= 0 && nowUs - before < kPlayedAgainUs))
            return;
        m_yielded = m_pausedByCar = false;
    }
    if (!m_active) {
        if (!sound)
            return;
        m_active = true;
        m_firstUs = nowUs;
        m_chunks = 0;
        m_refused = 0;
        m_asked = 0;
        if (m_focus)
            m_cb.requestFocus(AudioFocus::Gain); // the car gave it already, and may not answer
        else
            ask(nowUs);
    } else if (nowUs - m_lastSoundUs > kSilenceUs) {
        finish(nowUs);
        return;
    }
    const uint64_t frames = m_chunk / (m_config.channels * 2);
    m_queue.push_back({uint64_t(m_firstUs) + m_chunks++ * frames * uint64_t(kSecond) / m_config.sampleRate, std::move(chunk)});
    retry(nowUs);
    pump(nowUs);
}

void AudioStreamer::pump(int64_t nowUs)
{
    if (!m_active)
        return;
    if (!m_focus) {
        while (m_queue.size() > chunksFor(kWaitingMs))
            m_queue.pop_front();
        return;
    }
    if (!m_started) {
        while (m_queue.size() > chunksFor(kBacklogMs))
            m_queue.pop_front();
        m_cb.start();
        m_started = m_priming = true;
        m_startedUs = nowUs;
        m_sent = m_dropped = 0;
        m_underflows = 0;
    }
    if (m_priming && m_queue.size() < chunksFor(kLeadMs))
        return;
    m_priming = false;
    while (!m_queue.empty() && m_cb.hasRoom(nowUs)) {
        Chunk c = std::move(m_queue.front());
        m_queue.pop_front();
        const float target = m_ducked ? kDucked : 1;
        if (m_gain != 1 || target != 1) { // glide there within one message
            const size_t samples = c.data.size() / 2;
            const float step = (target - m_gain) / float(samples);
            for (size_t i = 0; i < samples; ++i) {
                m_gain += step;
                const int v = int(float(int16_t(uint16_t(c.data[2 * i] | (c.data[2 * i + 1] << 8)))) * m_gain);
                c.data[2 * i] = uint8_t(v);
                c.data[2 * i + 1] = uint8_t(v >> 8);
            }
            m_gain = target;
        }
        m_cb.send(c.timestampUs, c.data.data(), c.data.size());
        ++m_sent;
    }
    // The car is behind: stay close to real time.
    while (m_queue.size() > chunksFor(nowUs < m_roomierUntilUs ? kRoomierMs : kBacklogMs)) {
        m_queue.pop_front();
        ++m_dropped;
    }
}

void AudioStreamer::ask(int64_t nowUs)
{
    ++m_asked;
    m_askAgainUs = nowUs + (m_asked == 1 ? kFirstWaitUs : kNextWaitUs);
    // Some cars ignore a question that changes nothing, so take the first ones back.
    m_releaseSent = m_asked > 2 && m_refused == 0;
    if (m_releaseSent)
        m_cb.requestFocus(AudioFocus::Release);
    m_cb.requestFocus(AudioFocus::Gain);
}

void AudioStreamer::retry(int64_t nowUs)
{
    if (!m_active || !m_askAgainUs || nowUs < m_askAgainUs)
        return;
    if (m_asked < kMaxAsks) {
        ask(nowUs);
        return;
    }
    m_cb.log("sound: the car does not answer; playing anyway");
    m_askAgainUs = 0;
    m_focus = true;
}

void AudioStreamer::tick(int64_t nowUs)
{
    retry(nowUs);
    if (m_active && m_held)
        m_lastFeedUs = m_lastSoundUs = nowUs;
    if (m_active && nowUs - m_lastFeedUs > kSilenceUs)
        finish(nowUs); // nothing comes any more, not even silence
}

void AudioStreamer::closeStream(int64_t nowUs)
{
    if (m_started) {
        m_cb.stop();
        m_cb.log("sound: played " + std::to_string((nowUs - m_startedUs) / kSecond) + " s in the car, "
                 + std::to_string(m_sent) + " messages, " + std::to_string(m_dropped) + " skipped, ran dry "
                 + std::to_string(m_underflows) + " times");
    }
    m_started = m_priming = false;
    m_queue.clear();
}

void AudioStreamer::finish(int64_t nowUs)
{
    closeStream(nowUs);
    if (m_active)
        m_cb.requestFocus(AudioFocus::Release);
    m_active = m_focus = false;
    m_askAgainUs = 0;
}

void AudioStreamer::yield(int64_t nowUs)
{
    closeStream(nowUs);
    m_active = m_focus = false;
    m_askAgainUs = 0;
    m_yielded = true;
    // Remember we paused the player, and resume it when the car hands focus back. Some head
    // units (a Continental VP2) report a hard loss — not a transient one — for a brief spoken
    // direction and then return focus; not resuming on that return left the music paused for
    // good. The player only resumes on a later Gain, which is exactly when it should.
    m_pausedByCar = m_cb.pausePlayer();
}

void AudioStreamer::onPlayPressed()
{
    m_yielded = m_pausedByCar = false;
}

void AudioStreamer::onUnderflow(int64_t nowUs)
{
    if (!m_started) // many cars report one whenever a stream ends
        return;
    ++m_underflows;
    m_roomierUntilUs = nowUs + kRoomierUs;
}

void AudioStreamer::onFocus(int state, bool unsolicited, int64_t nowUs)
{
    m_cb.log(std::string("sound: car says: ") + focusName(state) + (unsolicited ? " (its own idea)" : ""));
    if (state == AudioFocus::StateGain || state == AudioFocus::StateGainTransient
        || state == AudioFocus::StateGainMediaOnly || state == AudioFocus::StateLossCanDuck) {
        m_focus = true;
        m_askAgainUs = 0;
        m_refused = 0;
        const bool resume = m_yielded && m_pausedByCar;
        m_yielded = m_pausedByCar = false;
        if (resume)
            m_cb.resumePlayer();
        pump(nowUs);
        return;
    }
    m_focus = false;
    if (!m_active) {
        // Either the answer to our release, or a longer wait than the car said first.
        if (state == AudioFocus::StateLoss && unsolicited)
            m_pausedByCar = false;
        return;
    }
    if (m_askAgainUs && !unsolicited && state == AudioFocus::StateLoss) {
        if (m_releaseSent) {
            m_releaseSent = false;
            return;
        }
        if (++m_refused < kMaxRefusals) {
            m_askAgainUs = nowUs + kNextWaitUs;
            return;
        }
        m_cb.log("sound: the car refused it");
    }
    yield(nowUs);
}

} // namespace coachman
