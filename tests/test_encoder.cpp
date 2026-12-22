// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Encodes a moving picture as the app does, checks what comes out, and writes
// it to a file for ffprobe to decode:  coachman-encoder-test [out.h264]
#include "H264Encoder.h"

#include "coachman/H264.h"

#include <chrono>
#include <cstdio>
#include <fstream>

using namespace coachman;

#define REQUIRE(cond)                                                \
    if (!(cond)) {                                                   \
        std::fprintf(stderr, "line %d: %s\n", __LINE__, #cond);      \
        return 1;                                                    \
    }

int main(int argc, char **argv)
{
    const int w = 800, h = 480, fps = 30, frames = 90;
    H264Encoder enc;
    std::string error;
    REQUIRE(enc.open(w, h, fps, 3000000, error));

    Bytes picture(size_t(w * h * 3 / 2), 128), stream, config;
    const uint8_t *planes[3] = {picture.data(), picture.data() + w * h, picture.data() + w * h * 5 / 4};
    const int strides[3] = {w, w / 2, w / 2};
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < frames; ++i) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                picture[size_t(y * w + x)] = uint8_t((x + i * 4) ^ y);
        if (i == 40)
            enc.requestKeyframe();
        Bytes au;
        REQUIRE(enc.encode(planes, strides, int64_t(i) * 1000000 / fps, au));
        REQUIRE(!au.empty());
        const SplitAccessUnit s = splitAccessUnit(au.data(), au.size());
        const bool key = i == 0 || i == 40;
        REQUIRE(!s.picture.empty());
        int slices = 0;
        for (const NalUnit &n : findNalUnits(au.data(), au.size()))
            slices += n.type == 1 || n.type == 5;
        REQUIRE(slices == 1); // one per frame, as cars expect
        if (key) {
            REQUIRE(s.keyframe && !s.codecConfig.empty());
            REQUIRE(config.empty() || config == s.codecConfig);
            config = s.codecConfig;
        } else if (i < 40) {
            REQUIRE(!s.keyframe && s.codecConfig.empty());
        }
        stream.insert(stream.end(), au.begin(), au.end());
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%d frames, %zu bytes, %.1f ms per frame\n", frames, stream.size(), ms / frames);
    if (argc > 1)
        std::ofstream(argv[1], std::ios::binary).write(reinterpret_cast<const char *>(stream.data()), long(stream.size()));
    return 0;
}
