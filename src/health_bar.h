// SPDX-License-Identifier: GPL-3.0-or-later
//
// The health bar of a special enemy, under the game's own health panel at the top of the picture: glass
// and angles, as its weapon panel. No game memory here, so it can be tested, and looked at, alone.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "openrac/openrac_mod.h"

namespace dds {

// What the bar shows now. step() once a tick.
struct HealthBar {
    const char* name = nullptr;
    std::uint32_t colour = 0;
    bool known = false;    // Its health can be read: else the name alone.
    double share = 0.0;    // Of its health left.

    double shown = 0.0;    // As drawn: fills up as the bar comes, then follows at once.
    double trail = 0.0;    // What the last hits took, still lit,
    double trail_wait = 0.0;  // for this long.
    double flash = 0.0;    // 1 at a hit, then down to 0.
    double alpha = 0.0;
    double clock = 0.0;    // Seconds, for what moves.
    double left = -1.0;    // Seconds until it goes, under 0 while it stays.
    bool filling = false;

    bool on() const { return name != nullptr; }

    void open(const char* its_name, std::uint32_t its_colour, bool its_known, double its_share) {
        *this = HealthBar{};
        name = its_name;
        colour = its_colour;
        known = its_known;
        share = its_share;
        filling = true;
    }

    void hit(double now) {
        trail = filling ? now : std::max(trail, shown);
        trail_wait = 0.45;
        flash = 1.0;
        share = now;
        shown = filling ? shown : now;
    }

    // It is beaten: `last` in the place of its name for a while.
    void beaten(const char* last) {
        hit(0.0);
        shown = 0.0;
        filling = false;
        name = last;
        left = 1.8;
    }

    // It is far off or gone.
    void leave() {
        if (left < 0.0) {
            left = 0.3;
        }
    }

    void step(double seconds) {
        if (!on()) {
            return;
        }

        clock += seconds;
        flash = std::max(0.0, flash - seconds / 0.2);

        if (left >= 0.0) {
            left -= seconds;
            alpha = std::min(alpha, std::max(0.0, left / 0.3));

            if (left < 0.0) {
                *this = HealthBar{};
                return;
            }
        } else {
            alpha = std::min(1.0, alpha + seconds / 0.25);
        }

        if (filling) {
            shown += seconds / 0.6;
            filling = shown < share;
        }

        if (!filling) {
            shown = share;
        }

        if (trail_wait > 0.0) {
            trail_wait -= seconds;
        } else {
            trail = std::max(shown, trail - seconds * 0.8);
        }
    }
};

// Draws slanted pieces: as pictures where the port has them (`white`: a white picture of the mod's),
// else as straight ones.
class Slants {
public:
    Slants(const openrac_overlay& overlay, int white, double alpha)
        : m_o(overlay), m_white(white), m_alpha(alpha) {}

    // From x0 to x1 at the bar's bottom, y0 to y1 down, leaning to the right going up.
    void piece(float x0, float x1, float y0, float y1, std::uint32_t rgb, double alpha) const {
        if (x1 <= x0) {
            return;
        }

        const std::uint32_t rgba = colour(rgb, alpha);

        if (m_white <= 0) {
            m_o.rect(m_o.context, x0, y0, x1 - x0, y1 - y0, rgba);
            return;
        }

        const float up = (kFoot - y0) * kLean, down = (kFoot - y1) * kLean;
        const float xy[8] = {x0 + up, y0, x1 + up, y0, x0 + down, y1, x1 + down, y1};
        const float uv[8] = {0, 0, 1, 0, 0, 1, 1, 1};
        m_o.image_quad(m_o.context, m_white, xy, uv, rgba);
    }

    std::uint32_t colour(std::uint32_t rgb, double alpha) const {
        return rgb << 8
               | static_cast<std::uint32_t>(std::lround(255.0 * std::clamp(alpha * m_alpha, 0.0, 1.0)));
    }

    static constexpr float kFoot = 96.0f;  // Where the lean starts.
    static constexpr float kLean = 0.55f;

private:
    const openrac_overlay& m_o;
    int m_white;
    double m_alpha;
};

inline std::uint32_t mix(std::uint32_t a, std::uint32_t b, double t) {
    std::uint32_t out = 0;

    for (int shift = 0; shift < 24; shift += 8) {
        const double x = (a >> shift) & 0xFF, y = (b >> shift) & 0xFF;
        out |= static_cast<std::uint32_t>(std::lround(x + (y - x) * std::clamp(t, 0.0, 1.0))) << shift;
    }

    return out;
}

inline void draw_health_bar(const openrac_overlay& o, const HealthBar& bar, int white) {
    if (!bar.on() || bar.alpha <= 0.0) {
        return;
    }

    constexpr std::uint32_t kGlass = 0x16324A, kEdge = 0x8FD0F0, kDark = 0x050A12;
    constexpr float kX0 = 150.0f, kX1 = 358.0f, kY0 = 85.0f, kY1 = 95.0f;
    const Slants s(o, white, bar.alpha);

    if (bar.known) {
        // The glass, and its bright edges.
        s.piece(kX0 - 3, kX1 + 3, kY0 - 2.5f, kY1 + 2.5f, kDark, 0.35);
        s.piece(kX0 - 2, kX1 + 2, kY0 - 1.6f, kY1 + 1.6f, kGlass, 0.85);
        s.piece(kX0 - 2, kX1 + 2, kY0 - 1.6f, kY0 - 0.9f, kEdge, 0.95);
        s.piece(kX0 - 2, kX1 + 2, kY1 + 0.9f, kY1 + 1.6f, kEdge, 0.95);
        s.piece(kX0 - 2, kX0 - 1.3f, kY0 - 1.6f, kY1 + 1.6f, kEdge, 0.95);
        s.piece(kX1 + 1.3f, kX1 + 2, kY0 - 1.6f, kY1 + 1.6f, kEdge, 0.95);
        // A block at each end, and the weapon panel's stripe under it.
        s.piece(kX0 - 9, kX0 - 4.5f, kY0 - 1.6f, kY1 + 1.6f, bar.colour, 0.95);
        s.piece(kX1 + 4.5f, kX1 + 9, kY0 - 1.6f, kY1 + 1.6f, bar.colour, 0.95);
        s.piece(kX0 - 9, kX0 + 70, kY1 + 3.0f, kY1 + 4.2f, bar.colour, 0.95);

        const float wide = kX1 - kX0;
        const float end = kX0 + wide * static_cast<float>(std::clamp(bar.shown, 0.0, 1.0));
        const float trail = kX0 + wide * static_cast<float>(std::clamp(bar.trail, 0.0, 1.0));
        s.piece(end, trail, kY0, kY1, 0xFFF4D0, 0.9);

        // Nearly beaten: it throbs.
        const double low = bar.share < 0.25 && bar.left < 0.0
                               ? 0.25 + 0.25 * std::sin(bar.clock * 9.0) : 0.0;
        const std::uint32_t body = mix(bar.colour, 0xFFFFFF, std::max(low, 0.8 * bar.flash));
        constexpr float kSteps = 5.0f;

        for (float i = 0; i < kSteps; ++i) {  // Lit from above.
            const float at = i / kSteps, next = (i + 1) / kSteps;
            s.piece(
                kX0, end, kY0 + (kY1 - kY0) * at, kY0 + (kY1 - kY0) * next,
                mix(mix(body, 0xFFFFFF, 0.12), mix(body, 0x000000, 0.5), at), 1.0
            );
        }

        s.piece(kX0, end, kY0 + 0.9f, kY0 + 2.4f, 0xFFFFFF, 0.28);

        // A glint runs along it.
        const float glint = kX0 + static_cast<float>(std::fmod(bar.clock, 2.6) / 0.9) * wide;
        s.piece(std::min(glint, end), std::min(glint + 9, end), kY0, kY1, 0xFFFFFF, 0.22);

        if (bar.shown > 0.0 && bar.shown < 1.0) {
            s.piece(std::max(kX0, end - 1.2f), end, kY0, kY1, 0xFFFFFF, 0.9);
        }

        for (int i = 1; i < 10; ++i) {
            const float x = kX0 + wide * static_cast<float>(i) / 10.0f;
            s.piece(x - 0.5f, x + 0.5f, kY0, kY1, kDark, 0.55);
        }
    }

    // The name over its middle, edged so that it reads on anything.
    constexpr float kHigh = 13.0f, kTop = 68.0f;
    const float x = 256.0f - o.text_width(o.context, kHigh, bar.name) / 2.0f;

    for (const float dx : {-0.7f, 0.7f}) {
        for (const float dy : {-0.7f, 0.9f}) {
            o.text(o.context, x + dx, kTop + dy, kHigh, s.colour(kDark, 0.6), bar.name);
        }
    }

    o.text(
        o.context, x, kTop, kHigh, s.colour(mix(mix(bar.colour, 0xFFFFFF, 0.35), 0xFFFFFF, bar.flash), 1.0),
        bar.name
    );
}

}  // namespace dds
