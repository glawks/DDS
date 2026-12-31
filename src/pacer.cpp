// SPDX-License-Identifier: GPL-3.0-or-later

#include "pacer.h"

#include <algorithm>
#include <cmath>

namespace dds {
namespace {

constexpr double kBuildEasy = 150.0;  // Seconds of play before a wave at the easiest,
constexpr double kBuildNormal = 90.0;  // at the middle,
constexpr double kBuildHard = 45.0;    // and at the hardest.
constexpr double kVary = 0.25;         // Up to this share more or less, by chance; of a wave's size too.

constexpr int kFight = 3;          // Engaged enemies that make a real fight: no wave on top of it,
constexpr double kSkirmish = 0.5;  // and no build-up. With fewer it goes this fast.

constexpr double kRestLeast = 10.0;  // After a wave, before the next build-up starts, at least,
constexpr double kRestMost = 60.0;   // and at most. Between them it ends after
constexpr double kCalmFor = 5.0;     // this long with
constexpr double kCalmTension = 0.25;  // no more tension than this, and at most one enemy engaged.

constexpr double kQuietWave = 12.0;  // A wave that no one has fought for this long is over,
constexpr double kMostWave = 90.0;   // and any wave after this.

constexpr double kSizeNormal = 3.0;  // Enemies in a wave at the middle,
constexpr double kSizeMore = 4.0;    // and this many more at the hardest.
constexpr int kSizeMost = 10;
constexpr double kGapLeast = 0.4;    // Seconds between two enemies of a wave,
constexpr double kGapMost = 1.2;     // by chance.

constexpr double kLowHealth = 0.35;   // Under this much health no wave starts.
constexpr double kPeak = 0.7;         // Over this much tension neither.
constexpr double kTensionHurt = 1.5;  // Tension from losing a full bar of health,
constexpr double kTensionKill = 0.06;  // and from a kill.
constexpr double kCalm = 1.0 / 20.0;  // How much of it goes each second,
constexpr double kCalmFight = 0.3;    // and this much of that while anyone is engaged.

}  // namespace

void Pacer::reset() {
    *this = Pacer{};
}

void Pacer::hurt(double share) {
    m_tension = std::min(1.0, m_tension + kTensionHurt * std::max(0.0, share));
}

void Pacer::killed() {
    m_tension = std::min(1.0, m_tension + kTensionKill);
}

int Pacer::size(double level, double strength) {
    if (level <= kNoWaves) {
        return 0;
    }

    return std::clamp(
        static_cast<int>(std::lround(kSizeNormal + kSizeMore * level * strength)), 1, kSizeMost
    );
}

double Pacer::build_up(double level, double rate) {
    const double end = level < 0.0 ? kBuildEasy : kBuildHard;
    return (kBuildNormal + (end - kBuildNormal) * std::fabs(level)) * rate;
}

double Pacer::wait() const {
    return m_phase == Phase::Wave ? 0.0
                                  : std::max(0.0, (m_phase == Phase::Rest ? kRestLeast : m_need) - m_time);
}

void Pacer::rest() {
    m_phase = Phase::Rest;
    m_time = 0.0;
    m_calm = 0.0;
}

bool Pacer::step(double seconds, const Now& now) {
    const bool fight = now.engaged >= kFight;
    m_tension = std::max(0.0, m_tension - kCalm * (now.engaged > 0 ? kCalmFight : 1.0) * seconds);
    m_quiet = now.engaged > 0 ? 0.0 : m_quiet + seconds;

    if (m_phase == Phase::Wave) {
        m_time += seconds;

        if (m_time >= kMostWave
            || (m_full && (now.alive * 4 <= m_sent || (m_time >= kQuietWave && m_quiet >= kQuietWave)))) {
            rest();
            return false;
        }

        m_gap -= seconds;
        return !m_full && now.ready && m_gap <= 0.0;
    }

    if (m_phase == Phase::Rest) {
        const bool calm = now.engaged <= 1 && m_tension <= kCalmTension && now.health >= kLowHealth;
        m_time += seconds;
        m_calm = calm ? m_calm + seconds : 0.0;

        if (m_time >= kRestMost || (m_time >= kRestLeast && m_calm >= kCalmFor)) {
            m_phase = Phase::Build;
            m_time = 0.0;
            m_vary = 0.0;
        }
    } else {
        m_time += seconds * (fight ? 0.0 : now.engaged > 0 ? kSkirmish : 1.0);
    }

    if (m_vary <= 0.0) {
        m_vary = 1.0 + kVary * (2.0 * now.chance - 1.0);
    }

    m_need = build_up(now.level, now.rate) * m_vary;
    const int most = size(now.level, now.strength);
    const bool due = m_phase == Phase::Build && m_time >= m_need && most > 0 && !fight
                     && now.health >= kLowHealth && m_tension < kPeak;

    if (!now.ready || (!due && !m_asked)) {
        return false;
    }

    m_size = std::clamp(
        static_cast<int>(std::lround(most * (1.0 + kVary * (2.0 * now.chance - 1.0)))), 1, kSizeMost
    );
    m_size = m_asked ? std::max({m_size, most, static_cast<int>(kSizeNormal)}) : m_size;
    m_asked = false;
    m_phase = Phase::Wave;
    m_time = m_gap = m_quiet = 0.0;
    m_sent = 0;
    m_full = false;
    return true;
}

void Pacer::came(double chance) {
    m_gap = kGapLeast + (kGapMost - kGapLeast) * chance;
    m_full = ++m_sent >= m_size;
}

void Pacer::nobody() {
    m_full = true;

    // Not one: try again in a while.
    if (m_sent == 0) {
        rest();
    }
}

}  // namespace dds
