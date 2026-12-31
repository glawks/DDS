// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ranks: what the player is called on screen for how they are doing, worst first. Rename them
// here; the edges below say where each begins.

#pragma once

#include <cstdint>
#include <iterator>

namespace dds {

struct Rank {
    const char* name;
    const char* quip;
    std::uint32_t colour;  // 0xRRGGBB.
};

constexpr Rank kRanks[] = {
    {"Wittle Lombax Baby", "Does somebody need a nap and a nanotech bottle?", 0xFF9BD2},
    {"Crate Botherer", "The crates are terrified. The enemies, less so.", 0x8FD3FF},
    {"Clank's Backpack", "Wait, who is carrying who here?", 0x7FE8D0},
    {"Weekend Commando", "Perfectly average. The galaxy has seen worse.", 0xE8E8E8},
    {"Trigger-Happy Hotshot", "Somebody read the weapon manual.", 0xFFE066},
    {"Megacorp's Best Customer", "Your warranty is now extremely void.", 0xFFA02E},
    {"Planet-Slaying Psycho", "Please leave some galaxy for the sequel.", 0xFF4B3A},
};
constexpr int kRankCount = static_cast<int>(std::size(kRanks));

// Where one rank gives way to the next, on the director's -1 to 1, and the give around each.
constexpr double kRankEdges[kRankCount - 1] = {-0.75, -0.45, -0.15, 0.15, 0.45, 0.75};
constexpr double kRankGive = 0.03;

// The rank for `form`, from the one held now (-1 for none), so it does not flicker at an edge.
inline int rank_for(double form, int held) {
    const double give = held < 0 ? 0.0 : kRankGive;
    int rank = held < 0 ? kRankCount / 2 : held;

    while (rank < kRankCount - 1 && form > kRankEdges[rank] + give) {
        ++rank;
    }

    while (rank > 0 && form < kRankEdges[rank - 1] - give) {
        --rank;
    }

    return rank;
}

}  // namespace dds
