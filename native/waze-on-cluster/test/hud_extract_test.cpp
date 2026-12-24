// SPDX-License-Identifier: GPL-3.0-or-later
#include "atlas_scale.h"
#include "hud_extract.h"

#include <cassert>
#include <cstdio>
#include <poll.h>

using namespace woc;

int main()
{
    constexpr unsigned w = 192, h = 96, n = w * h;
    std::vector<uint8_t> frame(n * 3 / 2, 128);
    HudExtract extractor;
    const auto key = [&] { return extractor.key(frame.data(), w, h); };
    const auto blank = [](const uint8_t *p) {
        for (unsigned i = 0; i < n * 3 / 2; ++i)
            if (p[i] != (i < n ? 0 : 128)) return false;
        return true;
    };
    for (int bg : {36, 212}) {
        std::fill_n(frame.begin(), n, bg);
        for (unsigned y = 0; y < h; ++y)
            std::fill_n(&frame[y * w + 60], 8, bg + 40);  // ordinary road
        frame[18 * w + 80] = bg < 100 ? 235 : 32;         // isolated noise
        assert(blank(key()));
        for (unsigned y = 40; y < 54; ++y) {
            std::fill_n(&frame[y * w + 90], 2, bg < 100 ? 235 : 32);
            std::fill_n(&frame[y * w + 120], 6, bg < 100 ? 235 : 32);
        }
        const auto *out = key();
        assert(out[48 * w + 90] >= 180 && out[48 * w + 88] == 0);
        assert(out[48 * w + 122] >= 180 && out[48 * w + 126] == 0);

        // A wide "8": keep every junction and both counters, not just
        // pixels with background visible on opposite sides of the stroke.
        const auto stroke = [](unsigned x, unsigned y) {
            return x < 8 || x >= 16 || y < 6 || (y >= 12 && y < 18) || y >= 24;
        };
        for (unsigned y = 0; y < 30; ++y)
            for (unsigned x = 0; x < 24; ++x)
                if (stroke(x, y)) frame[(y + 32) * w + 140 + x] = bg < 100 ? 235 : 32;
        const auto *digit = key();
        for (unsigned y = 0; y < 30; ++y)
            for (unsigned x = 0; x < 24; ++x)
                assert(digit[(y + 32) * w + 140 + x] == (stroke(x, y) ? (bg < 100 ? 235 : 180) : 0));
    }
    std::fill(frame.begin(), frame.end(), 80);
    assert(blank(key()));  // saturated, but a flat field

    // Pale mint guidance next to a blue-grey street of similar saturation.
    std::fill(frame.begin(), frame.end(), 128);
    for (unsigned y = 0; y < h / 2; ++y) {
        const unsigned c = n + y * w;
        frame[c + 28] = 135;
        frame[c + 28 + w / 2] = 100;
        frame[c + 70] = 148;
        frame[c + 70 + w / 2] = 103;
    }
    const auto *mint = key();
    assert(mint[48 * w + 56] >= 96 && mint[48 * w + 140] == 0);

    // A compressed turn loses colour at the junction and under a marker.
    // Restore the original neutral pixels, never fill a flat gap between
    // unrelated lines. Also preserve a 2px diagonal beside the turn.
    std::fill(frame.begin(), frame.end(), 128);
    std::fill_n(frame.begin(), n, 36);
    for (unsigned i = 12; i < 40; ++i) {
        frame[n + i * w + i] = 222;
        frame[n + 12 * w + 20 + i] = 222;
        frame[n + i * w + 60] = 222;
        frame[n + i * w + 64] = 222;
    }
    for (unsigned y = 24; y < 26; ++y)
        std::fill_n(&frame[y * w + 118], 4, 206);
    for (unsigned y = 22; y < 25; ++y) {
        frame[n + y * w + 60] = 128;
        std::fill_n(&frame[2 * y * w + 120], 2, 145);
        std::fill_n(&frame[(2 * y + 1) * w + 120], 2, 145);
    }
    const auto *turn = key();
    assert(turn[24 * w + 118] >= 190 && turn[24 * w + 120] >= 190);
    for (unsigned y = 44; y < 50; ++y) assert(turn[y * w + 120] == 145);
    assert(turn[60 * w + 124] == 0);
    for (unsigned i = 12; i < 40; ++i) assert(turn[n + i * w + i] == 222);

    // Route blue, purple, free-flow green, yellow, orange, red. Preserve
    // both chroma planes, even when the luma matches the map.
    for (const auto &uv : {std::pair<int, int>{218, 85}, {172, 8}, {198, 173}, {77, 66},
                           {24, 153}, {55, 206}, {90, 236}}) {
        std::fill(frame.begin(), frame.end(), 128);
        for (unsigned y = 0; y < h / 2; ++y)
            for (unsigned x = 44; x < 52; ++x) {
                frame[n + y * w + x] = uv.first;
                frame[n + y * w + x + w / 2] = uv.second;
            }
        const auto *out = key();
        const unsigned c = n + 24 * w + 48;
        assert(out[c] == uv.first && out[c + w / 2] == uv.second);
        assert(out[48 * w + 96] == 128 && out[48 * w + 72] == 0);
    }

    // Green exit sign with white lettering, and a small red POI.
    std::fill(frame.begin(), frame.end(), 128);
    for (unsigned y = 14; y < 32; ++y)
        std::fill_n(&frame[n + y * w + w / 2 + 20], 56, 54);
    for (unsigned y = 36; y < 52; ++y)
        std::fill_n(&frame[y * w + 80], 2, 245);
    for (unsigned y = 38; y < 42; ++y)
        std::fill_n(&frame[n + y * w + w / 2 + 80], 4, 214);
    const auto *sign = key();
    assert(sign[40 * w + 80] == 245 && sign[40 * w + 84] == 128);
    assert(sign[n + 20 * w + w / 2 + 42] == 54 && sign[n + 40 * w + w / 2 + 82] == 214);

    // Even a completely opaque layer must fade on all four sides,
    // including both chroma planes (no residual coloured rim).
    std::vector<uint8_t> solid(frame.size(), 200), full(frame.size(), 255);
    HudExtract::finish(solid.data(), full.data(), w, h, 10);
    for (unsigned y = 0; y < h; ++y) {
        for (unsigned x = 0; x < w; ++x) {
            if (x && x != w - 1 && y && y != h - 1) continue;
            const unsigned c = n + (y / 2) * w + x / 2;
            assert(solid[y * w + x] == 0 && solid[c] == 128 && solid[c + w / 2] == 128);
        }
    }
    for (unsigned x = 2; x <= 10; x += 2)
        assert(solid[48 * w + x] > solid[48 * w + x - 2]);

    // Exercise the worker with the actual FullView ratio. A coloured
    // route crosses the top and bottom edges and a 2px label sits beside it.
    ScaleWorker worker;
    ScaleShape shape;
    shape.w = 1632; shape.h = 720; shape.dw = 452; shape.dh = 200;
    shape.level_bits = 2;
    std::vector<uint8_t> src(1632 * 1080, 128), dst;
    for (unsigned y = 0; y < 360; ++y) {
        std::fill_n(&src[(720 + y) * 1632 + 400], 16, 222);
        src[(720 + y) * 1632 + 330] = 220;  // one chroma sample (2px)
    }
    for (unsigned y = 340; y < 360; ++y)
        std::fill_n(&src[y * 1632 + 720], 2, 240);
    const auto original = src;
    const auto run = [&](unsigned feather) {
        shape.hud_feather_pct = feather;
        assert(worker.submit(&src, 1, shape));
        pollfd fd = {worker.done_fd(), POLLIN, 0};
        assert(poll(&fd, 1, 2000) == 1);
        uint64_t id;
        assert(worker.take(&dst, &id, shape, &src) && id == 1 && src == original);
        assert(dst.size() == 452 * 300);
    };
    run(5);
    assert(dst[10 * 452 + 226] == 128 && dst[205 * 452 + 113] == 224);
    run(10);
    assert(dst[226] == 0 && dst[199 * 452 + 226] == 0 && dst[200 * 452 + 113] == 128);
    assert(dst[100 * 452 + 226] == 128 && dst[250 * 452 + 113] == 224);
    assert(dst[96 * 452 + 199] > 200 && dst[96 * 452 + 180] == 0);
    assert(dst[250 * 452 + 91] >= 196 && dst[100 * 452 + 183] >= 100);
    assert(dst[10 * 452 + 226] == 64 && dst[205 * 452 + 113] == 176);
    run(20);
    assert(dst[10 * 452 + 226] < 64);
    run(0);
    assert(dst[0] == 128 && dst[226] == 128);
    shape.radius = 200 / 12;
    shape.black = true;
    run(0);
    AtlasScaler legacy;
    std::vector<uint8_t> expected;
    assert(legacy.configure(1632, 720, 452, 200, 2));
    legacy.set_corner_radius(shape.radius);
    legacy.set_black_background(true);
    legacy.scale(original.data(), &expected);
    assert(dst == expected);
    std::puts("ok HUD extraction: day/night, text, route colours, feather and original frame");
}
