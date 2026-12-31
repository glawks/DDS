// SPDX-License-Identifier: GPL-3.0-or-later

#include "pacer.h"

#include <algorithm>
#include <cmath>

namespace dds {
namespace {

constexpr double kBuildEasy = 150.0;  // Seconds of play before a wave at the easiest,
constexpr double kBuildNormal = 90.0;  // at the middle,
constexpr double kBuildHard = 45.0;    // and at the hardest.
constexpr double kRest = 20.0;         // After a wave, before the next build-up starts.
constexpr double kMostWave = 45.0;     // A wave left alone this long is over.

constexpr double kSizeNormal = 3.0;  // Enemies in a wave at the middle,
constexpr double kSizeMore = 4.0;    // and this many more at the hardest.
constexpr int kSizeMost = 10;
constexpr double kNoWaves = -0.6;    // From here down none come.
constexpr double kGap = 0.6;         // Seconds between two enemies of a wave.

constexpr double kLowHealth = 0.35;   // Under this much health no wave starts.
constexpr double kPeak = 0.7;         // Over this much tension neither.
constexpr double kTensionHurt = 1.5;  // Tension from losing a full bar of health,
constexpr double kTensionKill = 0.06;  // and from a kill.
constexpr double kCalm = 1.0 / 20.0;  // How much of it goes each second.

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
                                  : std::max(0.0, (m_phase == Phase::Rest ? kRest : m_need) - m_time);
}

void Pacer::rest() {
    m_phase = Phase::Rest;
    m_time = 0.0;
}

bool Pacer::step(double seconds, const Now& now) {
    m_time += seconds;
    m_tension = std::max(0.0, m_tension - kCalm * seconds);

    if (m_phase == Phase::Wave) {
        if (m_time >= kMostWave || (m_full && now.alive * 4 <= m_sent)) {
            rest();
            return false;
        }

        m_gap -= seconds;
        return !m_full && now.ready && m_gap <= 0.0;
    }

    if (m_phase == Phase::Rest && m_time >= kRest) {
        m_phase = Phase::Build;
        m_time = 0.0;
    }

    m_need = build_up(now.level, now.rate);
    const int most = size(now.level, now.strength);
    const bool due = m_phase == Phase::Build && m_time >= m_need && most > 0
                     && now.health >= kLowHealth && m_tension < kPeak;

    if (!now.ready || (!due && !m_asked)) {
        return false;
    }

    m_size = std::max(most, m_asked ? static_cast<int>(kSizeNormal) : 1);
    m_asked = false;
    m_phase = Phase::Wave;
    m_time = m_gap = 0.0;
    m_sent = 0;
    m_full = false;
    return true;
}

void Pacer::came() {
    m_gap = kGap;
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
