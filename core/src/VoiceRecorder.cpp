// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "coachman/VoiceRecorder.h"

#include <algorithm>
#include <cmath>

namespace coachman {

namespace {
constexpr int kFrameMs = 20;
constexpr int kSettleMs = 160;    // the noise is measured first
constexpr double kAboveNoise = 9; // dB, for a voice
constexpr double kFaintest = -48; // dB; a voice in a car is never softer
constexpr int kOnsetMs = 60;      // shorter is a click
constexpr int kSpokenMs = 200;    // less is no word
constexpr int kEndMs = 1200;
constexpr int kPatienceMs = 6000; // for the first word
constexpr int kLongestMs = 12000;
constexpr int kPadMs = 300;

void put32(Bytes &b, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        b.push_back(uint8_t(v >> (8 * i)));
}

void put16(Bytes &b, uint32_t v)
{
    b.push_back(uint8_t(v));
    b.push_back(uint8_t(v >> 8));
}

void putText(Bytes &b, const char *four)
{
    b.insert(b.end(), four, four + 4);
}
} // namespace

VoiceRecorder::VoiceRecorder(const AudioConfig &config) : m_config(config)
{
    if (m_config.sampleRate < 8000 || m_config.sampleRate > 96000)
        m_config.sampleRate = 16000;
    if (m_config.channels < 1 || m_config.channels > 8)
        m_config.channels = 1;
    m_frameBytes = m_config.sampleRate * kFrameMs / 1000 * 2;
}

double VoiceRecorder::seconds() const
{
    return double(m_pcm.size()) / 2 / m_config.sampleRate;
}

VoiceRecorder::State VoiceRecorder::feed(const uint8_t *samples, size_t size)
{
    const size_t step = m_config.channels * 2;
    m_partial.insert(m_partial.end(), samples, samples + size);
    size_t at = 0;
    for (; at + step <= m_partial.size() && m_state != State::Done && m_state != State::Nothing; at += step) {
        m_pcm.push_back(m_partial[at]); // the first channel is enough
        m_pcm.push_back(m_partial[at + 1]);
        if (m_pcm.size() - m_frameStart >= m_frameBytes) {
            onFrame();
            m_frameStart = m_pcm.size();
        }
    }
    m_partial.erase(m_partial.begin(), m_partial.begin() + long(at));
    return m_state;
}

void VoiceRecorder::onFrame()
{
    double sum = 0, square = 0;
    const size_t n = m_frameBytes / 2;
    for (size_t i = 0; i < n; ++i) {
        const int v = int16_t(uint16_t(m_pcm[m_frameStart + 2 * i] | (m_pcm[m_frameStart + 2 * i + 1] << 8)));
        sum += v;
        square += double(v) * v;
    }
    const double mean = sum / double(n); // some microphones have an offset
    const double power = std::max(0.0, square / double(n) - mean * mean);
    const double db = std::max(-90.0, 10 * std::log10(power / (32768.0 * 32768.0) + 1e-12));

    ++m_frames;
    const int ms = m_frames * kFrameMs;
    // Some cars send a little digital silence first; that is not the noise to go by.
    if (m_frames == 1 || (ms <= kSettleMs && m_noise < -80))
        m_noise = db;
    else if (ms <= kSettleMs)
        m_noise = std::min(m_noise, db) * 0.5 + db * 0.5;

    const bool loud = ms > kSettleMs && db > std::max(m_noise + kAboveNoise, kFaintest);
    if (!loud) // follows the noise down at once, and up slowly
        m_noise = db < m_noise ? m_noise + (db - m_noise) * 0.2 : m_noise + std::min(0.05, db - m_noise);
    m_level = std::min(1.0, std::max(0.0, (db - m_noise) / 35));

    m_loudInARow = loud ? m_loudInARow + 1 : 0;
    if (m_loudInARow * kFrameMs >= kOnsetMs) {
        m_spoken += m_loudInARow * kFrameMs == kOnsetMs ? m_loudInARow : 1;
        m_quiet = 0;
        m_state = State::Speaking;
    } else {
        ++m_quiet;
    }

    if (m_state == State::Speaking && m_quiet * kFrameMs >= kEndMs) {
        if (m_spoken * kFrameMs >= kSpokenMs) {
            m_state = State::Done;
            return;
        }
        m_state = State::Waiting; // a door, a bump
        m_spoken = 0;
    }
    if (m_state == State::Waiting && ms >= kPatienceMs)
        m_state = State::Nothing;
    else if (ms >= kLongestMs)
        m_state = State::Done;
}

VoiceRecorder::State VoiceRecorder::finish()
{
    if (m_state == State::Waiting || m_state == State::Speaking) // a soft voice may have gone unnoticed
        m_state = seconds() >= 0.4 ? State::Done : State::Nothing;
    return m_state;
}

Bytes VoiceRecorder::wav() const
{
    const size_t pad = size_t(m_config.sampleRate) * kPadMs / 1000 * 2;
    const uint32_t data = uint32_t(m_pcm.size() + 2 * pad);
    Bytes out;
    out.reserve(44 + data);
    putText(out, "RIFF");
    put32(out, 36 + data);
    putText(out, "WAVE");
    putText(out, "fmt ");
    put32(out, 16);
    put16(out, 1); // PCM
    put16(out, 1); // mono
    put32(out, m_config.sampleRate);
    put32(out, m_config.sampleRate * 2);
    put16(out, 2);
    put16(out, 16);
    putText(out, "data");
    put32(out, data);
    out.insert(out.end(), pad, 0);
    out.insert(out.end(), m_pcm.begin(), m_pcm.end());
    out.insert(out.end(), pad, 0);
    return out;
}

} // namespace coachman
