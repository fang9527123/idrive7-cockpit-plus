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
        const int background = median(src, w, h);
        const int light = std::max(188, background + 42);
        const int dark = std::min(148, background - 40);
        const unsigned cw = w / 2, ch = h / 2;
        colour_.resize(n / 4);
        ink_.resize(n / 4);
        for (unsigned y = 0; y < h; y += 2) {
            for (unsigned x = 0; x < w; x += 2) {
                const size_t c = size_t(y / 2) * w + x / 2;
                const size_t k = size_t(y / 2) * cw + x / 2;
                const int du = u[c] - 128, dv = v[c] - 128;
                // Saturated routes, traffic, signs and pins of any hue.
                // Mint/cyan guidance can be quite pale; distinguish it
                // from blue-grey streets by its stronger negative V.
                const int energy = du * du + dv * dv;
                const bool mint = dv < 0 && du > dv && 2 * du < -dv;
                const bool blueGrey = dv < 0 && du > 0 && du < -dv;
                const int floor = mint ? 21 * 21 : blueGrey ? 51 * 51 : 43 * 43;
                const uint8_t *p = src + size_t(y) * w + x;
                const int hi = std::max({p[0], p[1], p[w], p[w + 1]});
                const int lo = std::min({p[0], p[1], p[w], p[w + 1]});
                colour_[k] = energy > floor && (hi >= 120 || energy >= 45 * 45) &&
                             bounded(u, v, c, w, h, x, y) ? 255 : 0;
                ink_[k] = hi >= light ? Light : lo <= dark ? Dark : None;
            }
        }
        select_labels(src, cw, ch, background);
        close_gaps(cw, ch);
        spread_colour(cw, ch);
        for (unsigned y = 0; y < h; y += 2) {
            for (unsigned x = 0; x < w; x += 2) {
                const size_t c = size_t(y / 2) * w + x / 2;
                const size_t k = size_t(y / 2) * cw + x / 2;
                const int du = u[c] - 128, dv = v[c] - 128;
                const int nearby = std::min(256, 2 * int(colour_[k]));
                // Preserve shaded parts of a coloured icon. They may be
                // too dark to act as seeds, but carry the same chroma.
                const bool shaded = colour_[k] >= 190 && du * du + dv * dv >= 32 * 32;
                const bool label = ink_[k] == KeepLight;
                int alpha = 0;
                for (unsigned j = 0; j < 2; ++j) {
                    for (unsigned i = 0; i < 2; ++i) {
                        const size_t p = size_t(y + j) * w + x + i;
                        const int l = src[p];
                        int value = 0;
                        if (colour_[k] == 255 || shaded || (label && l >= light - 12) ||
                            (colour_[k] == 254 && (std::abs(l - background) >= 24 ||
                                                   du * du + dv * dv >= 18 * 18))) {
                            value = l;
                            alpha = 256;
                        } else if (ink_[k] == KeepDark && l <= dark + 12) {
                            value = background - l;
                        } else if (nearby) {
                            const int gain = nearby * std::max(0, std::min(32, l - std::max(162, background + 45))) / 32;
                            alpha = std::max(alpha, gain);
                            value = l * gain / 256;
                        }
                        atlas_[p] = uint8_t(value);
                        coverage_[p] = value ? 255 : 0;
                    }
                }
                atlas_[n + c] = uint8_t(128 + du * alpha / 256);
                atlas_[n + c + w / 2] = uint8_t(128 + dv * alpha / 256);
                coverage_[n + c] = coverage_[n + c + w / 2] = alpha ? 255 : 0;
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
    enum Ink : uint8_t { None, Light, Dark, KeepLight, KeepDark };
    std::vector<uint8_t> colour_, ink_;
    std::vector<unsigned> region_;

    static int median(const uint8_t *src, unsigned w, unsigned h)
    {
        unsigned hist[256] = {}, total = 0;
        for (unsigned y = 0; y < h; y += 8)
            for (unsigned x = 0; x < w; x += 8) {
                ++hist[src[size_t(y) * w + x]];
                ++total;
            }
        unsigned acc = 0;
        for (int i = 0; i < 256; ++i)
            if ((acc += hist[i]) > total / 2) return i;
        return 0;
    }

    // Decide once per connected shape, not once per stroke. A digit's
    // junctions, curves and wide strokes need not be local extrema.
    void select_labels(const uint8_t *src, unsigned w, unsigned h, int background)
    {
        for (unsigned start = 0; start < ink_.size(); ++start) {
            const auto kind = ink_[start];
            if (kind != Light && kind != Dark) continue;
            region_.clear();
            const auto add = [&](unsigned i) {
                if (ink_[i] == kind) {
                    ink_[i] = None;
                    region_.push_back(i);
                }
            };
            add(start);
            unsigned left = w, top = h, right = 0, bottom = 0;
            int peak = 0;
            unsigned bright = 0;
            for (size_t j = 0; j < region_.size(); ++j) {
                const unsigned i = region_[j], x = i % w, y = i / w;
                left = std::min(left, x); right = std::max(right, x);
                top = std::min(top, y); bottom = std::max(bottom, y);
                const uint8_t *p = src + size_t(4 * w) * y + 2 * x;
                if (p[0] >= 200 && p[1] >= 200 && p[2 * w] >= 200 && p[2 * w + 1] >= 200)
                    ++bright;
                for (unsigned r : {0u, 2 * w}) {
                    const int contrast = kind == Light ? std::max(p[r], p[r + 1]) - background
                                                        : background - std::min(p[r], p[r + 1]);
                    peak = std::max(peak, contrast);
                }
                if (x) add(i - 1);
                if (x + 1 < w) add(i + 1);
                if (y) add(i - w);
                if (y + 1 < h) add(i + w);
            }
            const unsigned width = right - left + 1, height = bottom - top + 1;
            const bool longLine = width > 5 * height || height > 8 * width;
            const bool compact = width <= h / 8 && height <= h / 8 && !longLine &&
                                 bright >= 6 && bright * 2 >= region_.size();
            const bool clippedX = left == 0 || right + 1 == w;
            const bool clippedY = top == 0 || bottom + 1 == h;
            if (region_.size() < 2 || peak < 60 || (kind == Light && !compact && peak + background < 230) ||
                (clippedX && clippedY) || ((clippedX || clippedY) && (longLine || width > 2 * height)) ||
                width > w / 4 || height > h / 3)
                continue;
            for (unsigned i : region_)
                ink_[i] = kind == Light ? KeepLight : KeepDark;
        }
    }

    // Retain the *original* pixels between nearby colour anchors. This
    // includes neutral sign lettering, traffic lights and map pointers;
    // never interpolate a new route between two points.
    void close_gaps(unsigned w, unsigned h)
    {
        // Ignore isolated noise, but keep diagonal one-sample routes.
        for (unsigned y = 0; y < h; ++y) {
            for (unsigned x = 0; x < w; ++x) {
                const unsigned k = y * w + x;
                if (!colour_[k]) continue;
                const auto adjacent = [&](unsigned i) {
                    return (x && colour_[i - 1]) || (x + 1 < w && colour_[i + 1]);
                };
                if (adjacent(k) || (y && (colour_[k - w] || adjacent(k - w))) ||
                    (y + 1 < h && (colour_[k + w] || adjacent(k + w)))) continue;
                colour_[k] = 0;
            }
        }
        const unsigned limit = std::max(2u, h / 12);
        const auto close = [&](unsigned start, unsigned length, unsigned stride) {
            unsigned last = length;
            for (unsigned j = 0; j < length; ++j) {
                if (colour_[start + j * stride] != 255) continue;
                if (last < j && j - last <= limit)
                    for (unsigned k = last + 1; k < j; ++k)
                        colour_[start + k * stride] = 254;
                last = j;
            }
        };
        for (unsigned y = 0; y < h; ++y) close(y * w, w, 1);
        for (unsigned x = 0; x < w; ++x) close(x, h, w);
    }

    // Distance falloff for bright details near routes. 255 is an anchor,
    // 254 a possible gap (never propagate it as a new anchor).
    void spread_colour(unsigned w, unsigned h)
    {
        const int step = std::max(2u, 255u / std::max(2u, h / 12));
        const auto relax = [step](uint8_t &a, int b) {
            if (b - step > a) a = uint8_t(b - step);
        };
        for (unsigned y = 0; y < h; ++y)
            for (unsigned x = 0; x < w; ++x) {
                const unsigned i = y * w + x;
                if (x) relax(colour_[i], colour_[i - 1]);
                if (y) relax(colour_[i], colour_[i - w]);
            }
        for (unsigned y = h; y-- > 0;)
            for (unsigned x = w; x-- > 0;) {
                const unsigned i = y * w + x;
                if (x + 1 < w) relax(colour_[i], colour_[i + 1]);
                if (y + 1 < h) relax(colour_[i], colour_[i + w]);
            }
    }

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
};

}  // namespace woc
#endif
