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
};

enum Special { kBrute, kBerserker, kCourier, kSpecials };

inline constexpr SpecialKind kSpecialKinds[kSpecials] = {
    {"OVERPAID BODYGUARD", "Big, slow to die, and billing by the hour.", "CONTRACT TERMINATED", 3.0, 1.5, 1.3, 3, 0xFF3020},
    {"CAFFEINATED INTERN", "Small, breakable, and hits like a deadline.", "BURNED OUT", 0.7, 2.0, 0.8, 2, 0xC040FF},
    {"RUNAWAY VENDOR", "It's carrying your ammo. Take it back.", "SOLD OUT", 2.0, 1.0, 1.1, 5, 0xFFC020},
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
