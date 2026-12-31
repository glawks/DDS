// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rounds of the Maktar and Joba arenas: how many of each enemy come in. The layouts, class
// numbers and round counts are rac2-decomp's (docs/game/arenas.md, include/structs/arena.h,
// include/pvars/maktar_nebula_arena.h and joba_arena.h).

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dds {

struct Arena {
    int level;
    int controller;               // The class of the moby that runs it. In its data:
    std::uint32_t group;          // s32: the squad all its fighters wait in,
    std::uint32_t challenge;      // s16: the challenge that runs,
    std::uint32_t wave;           // s16: and its round.
    std::uint32_t table;          // On the ntsc disc: a pointer to each challenge.
    int challenges;
    int rounds[14];               // Of each challenge, to know the table by.
    unsigned limited;             // A bit for each challenge with a clock or counted shots.
    std::uint32_t round_bytes;
    std::uint32_t cage;           // u8 in a round: fought inside a ball. 0 for none.
    int kinds;                    // A round starts with an s16 for each,
    int classes[6];               // of these classes.
};

inline constexpr std::uint32_t kChallengeRounds = 0x04u;  // u32 in a challenge: its rounds.
inline constexpr int kArenaFights = 8;      // The controller's state in a challenge,
inline constexpr int kArenaCageFights = 9;  // and in Joba's ball.

// How far either way the table is looked for: the discs' level data differ by less.
inline constexpr std::uint32_t kTableSearch = 0x200u;

inline constexpr Arena kArenas[] = {
    {2, 2905, 0x40u, 0x120u, 0x122u, 0x001B1190u, 14,
     {6, 5, 1, 2, 1, 4, 10, 15, 4, 1, 20, 16, 1, 9},
     1u << 3 | 1u << 5 | 1u << 7 | 1u << 8, 0x14u, 0u, 4,
     {0x9CA, 0xB22, 0xC3B, 0xC3E, 0, 0}},
    {11, 3466, 0xC0u, 0x1F0u, 0x1F2u, 0x001B14F8u, 13,
     {8, 6, 1, 5, 9, 6, 1, 6, 2, 1, 60, 1, 7, 0},
     1u << 5 | 1u << 8 | 1u << 12, 0x1Au, 0x17u, 6,
     {0xD98, 0xDCF, 0xDF4, 0xDF7, 0xDF9, 0xD37}},
};

// How many come in for the game's `count`, with `waiting` of them in the arena: never more than can
// come, or the round would not end, and at least one where the game has any.
inline int arena_count(int count, int waiting, double extra, double fewer) {
    if (count <= 0) {
        return count;
    }

    if (fewer > 0.0) {
        return std::max(1, static_cast<int>(std::lround(count * (1.0 - fewer))));
    }

    const int more = static_cast<int>(std::lround(count * (1.0 + extra)));
    return std::max(count, std::min(waiting, more));
}

}  // namespace dds
