// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the director gives and what it sends: the health and ammo enemies drop, by how badly the
// player needs them, and the special enemies. No game memory here, so it can be tested alone.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dds {

// ---- Drops ----

constexpr double kHealthFrom = 0.75;   // Under this share of full health enemies start to drop some,
constexpr double kHealthMost = 0.6;    // this many drops a kill at none left.
constexpr double kAmmoFrom = 0.6;      // The same for ammo, all guns together.
constexpr double kAmmoMost = 0.6;
constexpr double kEaseMost = 2.0;      // Times that at the easiest, and one over it at the hardest.
constexpr double kNanotechShare = 0.08;  // Of full health in one drop.

// Times what is dropped at this difficulty.
inline double drop_ease(double level, double strength) {
    return std::pow(kEaseMost, -std::clamp(level * strength, -1.5, 1.5));
}

// Drops for one kill, on average. `have`: health or ammo, 0 to 1.
inline double drop_rate(double have, double from, double most, double ease) {
    const double need = std::clamp((from - have) / from, 0.0, 1.0);
    return std::min(1.0, most * need * ease);
}

// As an orb reaches him the game plays a sound of the crate it would have come from, and reads it without a look
// at whether the level has that kind of crate. Grelbin has no blue ones: a crash (0.22.0). By level, from the
// tables of rac2-decomp's docs/game/levels. A purple orb is worth four.
enum class Orb { None, Blue, Purple };

inline constexpr int kOrbWorth = 4;

inline constexpr Orb orb_of(int level) {
    switch (level) {
    case 0: case 1: case 2: case 3: case 4: case 6: case 7: case 8: case 9: case 12: case 13: case 16: case 26:
        return Orb::Blue;
    case 11: case 14: case 17: case 18: case 19: case 20:
        return Orb::Purple;
    default:
        return Orb::None;
    }
}

// How many to make for `count` blue ones' worth.
inline constexpr int orbs_made(Orb orb, int count) {
    return orb == Orb::None || count <= 0 ? 0
           : orb == Orb::Blue             ? count
                                          : std::max(1, (count + kOrbWorth / 2) / kOrbWorth);
}

// Health orbs in one drop: a point each.
inline int orbs(int max_health) {
    return std::clamp(static_cast<int>(std::lround(max_health * kNanotechShare)), 1, 5);
}

// ---- Special enemies ----

struct SpecialKind {
    const char* name;     // As announced,
    const char* quip;     // with this under it.
    const char* last;     // On its health bar once beaten.
    double health;        // Times an ordinary one's,
    double damage;        // its hits,
    double size;          // its model,
    int bolts;            // and its bolts.
    std::uint32_t colour;
    double seconds;       // It lasts at least this long under fire, whatever the gun.
};

enum Special { kBrute, kBerserker, kCourier, kSpecials };

inline constexpr SpecialKind kSpecialKinds[kSpecials] = {
    {"OVERPAID BODYGUARD", "Big, slow to die, and billing by the hour.", "CONTRACT TERMINATED", 3.0, 1.5, 1.3, 3, 0xFF3020, 12.0},
    {"CAFFEINATED INTERN", "Small, wired, and hits like a deadline.", "BURNED OUT", 1.5, 2.0, 0.8, 2, 0xC040FF, 6.0},
    {"RUNAWAY VENDOR", "It's carrying your ammo. Take it back.", "SOLD OUT", 2.0, 1.0, 1.1, 5, 0xFFC020, 7.0},
};

// Keeps a special enemy from melting: its hits share an allowance that fills up with time. All in
// shares of its full health.
class Stamina {
public:
    static constexpr double kLeast = 0.0005;  // Every hit is felt, or the game would take it for none.

    // The most at once: a second's worth, but never less than this much of it.
    static double burst(double least) { return std::max(0.12, 1.0 / least); }

    // Once a tick. `lost`: what it really lost since the last, which the game may make more or less
    // of than was let through. `least`: the seconds from full to nothing.
    void step(double seconds, double lost, double least) {
        m_left = std::min(burst(least), m_left - lost + seconds / least);
        m_through = 0.0;
    }

    // What is let through of a hit of `share`.
    double take(double share) {
        const double through = std::min(share, std::max(kLeast, m_left - m_through));
        m_through += through;
        return through;
    }

private:
    double m_left = 0.12;
    double m_through = 0.0;  // Since the last step.
};

constexpr double kSpecialNone = -0.2;  // At and under this level only the one with supplies comes.

// The special in a wave, or -1 for none. `roll` and `pick` are chance, 0 to 1.
inline int special_for(double level, double health, double ammo, double roll, double pick) {
    const bool needy = health < 0.5 || ammo < 0.4;

    if (needy && roll < 0.4) {
        return kCourier;
    }

    if (level <= kSpecialNone || roll >= 0.35 + 0.4 * level) {
        return -1;
    }

    return pick < 0.4 ? kBrute : pick < 0.8 ? kBerserker : kCourier;
}

}  // namespace dds
