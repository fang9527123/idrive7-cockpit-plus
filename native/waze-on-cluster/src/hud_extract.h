// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef WOC_HUD_EXTRACT_H
#define WOC_HUD_EXTRACT_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace woc {

/* Full-range YUV420 atlas: U and V share each row below Y. Work before
 * area averaging: e.g. a two-pixel glyph at 1632x720 is subpixel on the
 * HUD. Never key in place: the cluster can still request the input. */
class HudExtract {
public:
    const uint8_t *key(const uint8_t *src, unsigned w, unsigned h)
    {
        const size_t n = size_t(w) * h;
        atlas_.resize(n + n / 2);
        coverage_.resize(atlas_.size());
        const uint8_t *u = src + n, *v = u + w / 2;
        for (unsigned y = 0; y < h; y += 2) {
            for (unsigned x = 0; x < w; x += 2) {
                const size_t c = size_t(y / 2) * w + x / 2;
                const int du = u[c] - 128, dv = v[c] - 128;
                // Saturated routes, traffic, signs and pins of any hue.
                // Mint/cyan guidance can be quite pale; distinguish it
                // from blue-grey streets by its stronger negative V.
                const int energy = du * du + dv * dv;
                const bool mint = dv < 0 && du > dv && 2 * du < -dv;
                const int floor = mint ? 21 * 21 : 34 * 34;
                const bool colour = energy > floor && bounded(u, v, c, w, h, x, y);
                const int alpha = colour ? std::min(256, (energy - floor) / 2) : 0;
                atlas_[n + c] = uint8_t(128 + du * alpha / 256);
                atlas_[n + c + w / 2] = uint8_t(128 + dv * alpha / 256);
                coverage_[n + c] = coverage_[n + c + w / 2] = colour ? 255 : 0;
                for (unsigned j = 0; j < 2; ++j) {
                    for (unsigned i = 0; i < 2; ++i) {
                        const size_t p = size_t(y + j) * w + x + i;
                        const int ink = alpha < 256 ? stroke(src + p, w, h, x + i, y + j) : 0;
                        atlas_[p] = uint8_t(std::max(ink, src[p] * alpha / 256));
                        coverage_[p] = ink || colour ? 255 : 0;
                    }
                }
            }
        }
        return atlas_.data();
    }

    // Scale the binary occupancy with exactly the same area weights as
    // the keyed picture. Compensate partial coverage (up to 3x), keeping
    // the low-coverage tail antialiased. Otherwise a 2px cyan route loses
    // most of its chroma against neutral samples in the 4:2:0 box filter.
    const uint8_t *coverage() const { return coverage_.data(); }

    static void finish(uint8_t *dst, const uint8_t *coverage, unsigned w, unsigned h, unsigned pct)
    {
        const size_t n = size_t(w) * h;
        for (size_t i = 0; i < n + n / 2; ++i) {
            if (coverage[i] == 0 || coverage[i] == 255) continue;
            const int zero = i < n ? 0 : 128;
            const int value = zero + (dst[i] - zero) * 287 / std::max(96, 32 + coverage[i]);
            dst[i] = uint8_t(std::max(0, std::min(255, value)));
        }
        feather(dst, w, h, pct);
    }

private:
    std::vector<uint8_t> atlas_, coverage_;

    // Smoothstep in HUD pixels. A shared gain per 2x2 prevents coloured
    // fringes. The renderer uses full range, so optical black is 0/128/128.
    static void feather(uint8_t *dst, unsigned w, unsigned h, unsigned pct)
    {
        const unsigned span = std::max(4u, (std::min(w, h) * pct + 50) / 100);
        const auto gain = [span](unsigned d) {
            if (d >= span) return 256u;
            const unsigned t = d * 256 / span;
            return (t * t * (768 - 2 * t) + 32768) >> 16;
        };
        uint8_t *u = dst + size_t(w) * h, *v = u + w / 2;
        for (unsigned y = 0; y < h; y += 2) {
            const unsigned gy = gain(std::min(y, h - 2 - y));
            for (unsigned x = 0; x < w; x += 2) {
                const int a = int(gy * gain(std::min(x, w - 2 - x)) >> 8);
                if (a == 256) continue;
                uint8_t *p = dst + size_t(y) * w + x;
                p[0] = uint8_t(p[0] * a / 256);
                p[1] = uint8_t(p[1] * a / 256);
                p[w] = uint8_t(p[w] * a / 256);
                p[w + 1] = uint8_t(p[w + 1] * a / 256);
                const size_t c = size_t(y / 2) * w + x / 2;
                u[c] = uint8_t(128 + (u[c] - 128) * a / 256);
                v[c] = uint8_t(128 + (v[c] - 128) * a / 256);
            }
        }
    }

    static bool bounded(const uint8_t *u, const uint8_t *v, size_t c, unsigned w, unsigned h,
                        unsigned x, unsigned y)
    {
        const auto different = [=](size_t k) {
            return std::abs(u[c] - u[k]) + std::abs(v[c] - v[k]) >= 22;
        };
        // Probe across, not along, the feature. Allow a 64px sign height.
        const unsigned dx = std::min(32u, w / 4), dy = std::min(32u, h / 4);
        return (different(c - std::min(dx, x / 2)) && different(c + std::min(dx, (w - 2 - x) / 2))) ||
               (different(c - size_t(w) * std::min(dy, y / 2)) &&
                different(c + size_t(w) * std::min(dy, (h - 2 - y) / 2)));
    }

    // A light or dark stroke has contrast on BOTH sides, unlike a step
    // edge. Require a neighbour and a break along its length to reject
    // isolated compression noise and long, straight road markings.
    static int stroke(const uint8_t *p, unsigned w, unsigned h, unsigned x, unsigned y)
    {
        if (x < 3 || y < 3 || x + 3 >= w || y + 3 >= h) return 0;
        const int l = *p;
        const auto ridge = [=](int across, int along, unsigned pos, unsigned len, int contrast) {
            const int a = l - p[-across], b = l - p[across];
            if ((a < contrast || b < contrast) && (a > -contrast || b > -contrast)) return 0;
            if (std::abs(l - p[-along]) > 48 && std::abs(l - p[along]) > 48) return 0;
            const int before = int(std::min(pos, 12u)), after = int(std::min(len - 1 - pos, 12u));
            if (std::abs(l - p[-before * along]) < 32 && std::abs(l - p[after * along]) < 32) return 0;
            // Dark daytime type would disappear on black: project its contrast.
            return a > 0 ? l : std::min(-a, -b);
        };
        const int thin = std::max(ridge(3, int(w), y, h, 60), ridge(3 * int(w), 1, x, w, 60));
        // Larger lettering, including sign digits. A higher contrast
        // threshold keeps the wider probe from picking up ordinary roads.
        if (thin || (l > 92 && l < 205) || x < 8 || y < 8 || x + 8 >= w || y + 8 >= h)
            return thin;
        return std::max(ridge(8, int(w), y, h, 105), ridge(8 * int(w), 1, x, w, 105));
    }
};

}  // namespace woc
#endif
