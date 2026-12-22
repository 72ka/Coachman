// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// 32-bit 0xffRRGGBB pixels to I420 (BT.601, limited range), for the H.264 encoder.
#pragma once

#include "coachman/Bytes.h"

#include <cstddef>
#include <cstdint>

namespace coachman {

struct I420Picture
{
    int width = 0, height = 0; // even
    Bytes data;

    void resize(int w, int h)
    {
        width = w;
        height = h;
        data.resize(size_t(w) * size_t(h) * 3 / 2);
    }
    const uint8_t *plane(int i) const
    {
        const size_t y = size_t(width) * size_t(height);
        return data.data() + (i == 0 ? 0 : i == 1 ? y : y + y / 4);
    }
    int stride(int i) const { return i ? width / 2 : width; }
};

// rgb must be out.width x out.height; stride is in bytes.
inline void rgb32ToI420(const uint8_t *rgb, int stride, I420Picture &out)
{
    const int w = out.width, h = out.height;
    uint8_t *yp = out.data.data();
    uint8_t *up = yp + size_t(w) * size_t(h);
    uint8_t *vp = up + size_t(w) * size_t(h) / 4;
    for (int y = 0; y < h; y += 2) {
        const uint32_t *l[2] = {reinterpret_cast<const uint32_t *>(rgb + size_t(y) * size_t(stride)),
                                reinterpret_cast<const uint32_t *>(rgb + size_t(y + 1) * size_t(stride))};
        uint8_t *yl[2] = {yp + size_t(y) * size_t(w), yp + size_t(y + 1) * size_t(w)};
        for (int x = 0; x < w; x += 2) {
            int rs = 0, gs = 0, bs = 0;
            for (int j = 0; j < 2; ++j)
                for (int i = 0; i < 2; ++i) {
                    const uint32_t c = l[j][x + i];
                    const int r = int(c >> 16 & 255), g = int(c >> 8 & 255), b = int(c & 255);
                    yl[j][x + i] = uint8_t(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
                    rs += r;
                    gs += g;
                    bs += b;
                }
            *up++ = uint8_t(((-38 * rs - 74 * gs + 112 * bs + 512) >> 10) + 128);
            *vp++ = uint8_t(((112 * rs - 94 * gs - 18 * bs + 512) >> 10) + 128);
        }
    }
}

} // namespace coachman
