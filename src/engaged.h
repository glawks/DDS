// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which enemies are in a fight with Ratchet now, for the pacer. The game says of no enemy that it is
// after him, so it is judged by what all of them show: it was hit, it came at him, or it was next to
// him as he was hurt. Each counts for a while, so one that lost him or never woke does not. No game
// memory here, so it can be tested alone.

#pragma once

namespace dds {

inline constexpr double kLookSeconds = 0.5;     // Between two looks at every enemy.
inline constexpr double kHitSeconds = 8.0;      // Engaged for this long after a hit, or hurting him,
inline constexpr double kComingSeconds = 3.0;   // and after coming at him.
inline constexpr float kEngagedNear = 25.0f;    // Never farther than this from him,
inline constexpr float kEngagedLevel = 10.0f;   // nor this far over or under him.
inline constexpr float kHurtsNear = 10.0f;      // Next to him as he was hurt.
inline constexpr float kComing = 0.75f;         // Units nearer since the last look, by its own way.

class Foe {
public:
    void fought() { m_left = kHitSeconds; }

    // He lost health.
    void hurt_him() {
        if (m_far >= 0.0f && m_far < kHurtsNear) {
            fought();
        }
    }

    // One look, kLookSeconds after the last: how far it is from him, over the floor and up or down,
    // and how far it went itself. True while it is engaged.
    bool look(float far, float up, float went) {
        m_left = m_left > kLookSeconds ? m_left - kLookSeconds : 0.0;
        const bool near = far <= kEngagedNear && (up < 0.0f ? -up : up) <= kEngagedLevel;

        if (near && m_far >= 0.0f && went >= kComing && m_far - far >= kComing && m_left < kComingSeconds) {
            m_left = kComingSeconds;
        }

        m_far = near ? far : 1e9f;
        return near && m_left > 0.0;
    }

private:
    double m_left = 0.0;   // Seconds that it still counts.
    float m_far = -1.0f;   // At the last look, -1 before the first.
};

}  // namespace dds
