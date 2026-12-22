// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Software H.264 encoder (OpenH264) for the car's screen. Sailfish's hardware
// encoder element, droidvenc, only takes camera buffers, so it cannot encode a
// picture we draw ourselves.
#pragma once

#include "coachman/Bytes.h"

#include <atomic>
#include <cstdint>
#include <string>

class ISVCEncoder;

namespace coachman {

class H264Encoder
{
public:
    H264Encoder() = default;
    ~H264Encoder() { close(); }
    H264Encoder(const H264Encoder &) = delete;
    H264Encoder &operator=(const H264Encoder &) = delete;

    bool open(int width, int height, int fps, int bitrate, std::string &error);
    void close();

    // planes/strides: I420. out: one Annex B access unit, empty if the encoder skipped it.
    // Keyframes come with SPS and PPS in front.
    bool encode(const uint8_t *const planes[3], const int strides[3], int64_t ptsUs, Bytes &out);

    // Any thread: make the next frame a keyframe.
    void requestKeyframe() { m_forceKey = true; }

private:
    ISVCEncoder *m_encoder = nullptr;
    int m_width = 0;
    int m_height = 0;
    std::atomic<bool> m_forceKey{false};
};

} // namespace coachman
