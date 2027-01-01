// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which enemies can be sent to Ratchet in a wave, and where. That a copy of one wakes, fights and
// dies beside its original (kSpawnTable in game.h) does not say that it does so somewhere else: most
// enemies see, chase and stay by the numbers of paths and areas of the level in their own data. No
// game memory here, so it can be tested alone.
//
// Where a kind keeps those numbers is from reading rac2-decomp's enemy code (its headers and update
// functions). The log's "wave:" lines are to check it.
//
// How a Brute and a Chickenbot are freed of them (kFreed) is from the OpenRAC Commando fork's
// moby_relocate.c (Copyright (c) 2026 the OpenRAC contributors, GPL-3.0-or-later), whose authors found
// it with the Commando mod and saw it work in the game.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace dds {

enum class Fit {
    ByNumbers,  // Goes anywhere when none of its numbers names a path or area, else keeps to them.
    Bound,      // Always keeps to its own ground: without an area it sees no one, or goes away.
    Rooted,     // Part of its place: never sent.
    Unread,     // Not known: only sent with All possible.
};

inline constexpr std::size_t kTies = 5;

struct Kin {
    int oclass;
    Fit fit;
    std::array<std::uint32_t, kTies> ties;  // Where its data has the numbers (s32, -1 none); 0 ends.
};

inline constexpr Kin kKin[] = {
    {2460, Fit::ByNumbers, {0x250, 0x254, 0x294}},                // Aranos: sight, launch path
    {2826, Fit::ByNumbers, {0x250, 0x254, 0x2F8}},                // sight, path
    {2827, Fit::ByNumbers, {0x250, 0x254, 0x2F8}},
    {2466, Fit::ByNumbers, {0x398, 0x308, 0x30C, 0x364}},         // Swamp Beast: sight, start, chase, jump
    {2633, Fit::ByNumbers, {0x214, 0x294, 0x298, 0x29C}},         // Mutant Firefly
    {2859, Fit::Bound, {}},                                       // Muckdweller: sees by area alone
    {2501, Fit::ByNumbers, {0x318, 0x320, 0x324, 0x32C, 0x334}},  // Maktar's guards
    {2638, Fit::ByNumbers, {0x210, 0x218}},                       // Chickenbot
    {4092, Fit::ByNumbers, {0x210, 0x214}},                       // Rivet Bot
    {4093, Fit::ByNumbers, {0x280, 0x284, 0x294}},                // Laser Bot
    {2234, Fit::ByNumbers, {0x250, 0x254, 0x2C4, 0x2D4, 0x2DC}},  // Barlow
    {4022, Fit::ByNumbers, {}},                                   // Gadgetron Hound: sees by distance
    {3002, Fit::ByNumbers, {0x220, 0x224, 0x230, 0x23C}},         // Notak's shooters
    {3504, Fit::ByNumbers, {}},                                   // Notak: sees by distance
    {3306, Fit::Rooted, {}},                                      // Dobbo: one end of a beam
    {3343, Fit::ByNumbers, {0x2B8, 0x2D0, 0x2D4, 0x2DC}},         // Trooper: fight path, areas, path
    {3415, Fit::ByNumbers, {0x250, 0x254, 0x28C}},                // Dobbo
    {3472, Fit::ByNumbers, {0x230, 0x234}},
    {3317, Fit::Unread, {}},                                      // Tribesman: many paths and links
    {3318, Fit::Unread, {}},                                      // and the one that shoots: both freed below
    {3616, Fit::Rooted, {}},                                      // Joba: a flying shot, no enemy
    {3007, Fit::Unread, {}},                                      // Robot Guard: flies along its path
    {3335, Fit::ByNumbers, {0x260, 0x264, 0x2A4, 0x2AC}},         // Saur-Beast
    {4020, Fit::ByNumbers, {0x130, 0x13C, 0x378}},                // Mutant Squirrel
    {4587, Fit::ByNumbers, {0x230, 0x238}},                       // Todano, Boldan: Chickenbot v2.0
    {4395, Fit::ByNumbers, {0x210, 0x218}},                       // Prison guard
    {4396, Fit::Unread, {}},                                      // Climbs its own wall
    {2952, Fit::ByNumbers, {0x444}},                              // Grulch: sees by distance
    {2921, Fit::ByNumbers, {0x240, 0x270}},                       // Protopet
    {3809, Fit::ByNumbers, {0x360, 0x374, 0x37C, 0x380}},         // Receiver Bot
    // Copies of these did not wake beside their originals. They are freed below; nobody has seen it yet.
    {2502, Fit::Unread, {}},                                      // Tabora's Spitting Dune Crawler
    {3747, Fit::Unread, {}},                                      // Boldan, Snivelak: Elite Henchman
    {3748, Fit::Unread, {}},                                      // and Brute, Class II
};

inline const Kin* kin_of(int oclass) {
    const auto it = std::find_if(std::begin(kKin), std::end(kKin), [&](const Kin& kin) {
        return kin.oclass == oclass;
    });
    return it != std::end(kKin) ? &*it : nullptr;
}

// Whether to hold copies of this kind for waves. `all`: also those not known.
inline bool may_be_sent(int oclass, bool all) {
    const Kin* kin = kin_of(oclass);
    return kin == nullptr || kin->fit == Fit::Unread ? all : kin->fit != Fit::Rooted;
}

// What keeps one of them to its own ground: where in its data the first number that does is, or kFree,
// kByPath or kByKind. `number(offset)`: the s32 there in its data, any number but -1 when it can't be
// read. `path`: the path its movement stays in, -1 for none.
inline constexpr int kFree = -1;
inline constexpr int kByPath = -2;
inline constexpr int kByKind = -3;

template <class Number>
int kept_by(int oclass, int path, Number number) {
    const Kin* kin = kin_of(oclass);

    if (kin != nullptr && kin->fit == Fit::Bound) {
        return kByKind;
    }

    if (path != -1) {
        return kByPath;
    }

    for (const std::uint32_t at : kin != nullptr ? kin->ties : std::array<std::uint32_t, kTies>{}) {
        if (at != 0 && number(at) != -1) {
            return static_cast<int>(at);
        }
    }

    return kFree;
}

// ---- Freed of their ground ----

// A kind that hunts anywhere once the numbers that tie it to its ground are taken out of its data.
struct Freed {
    int oclass;
    std::uint32_t bytes;                 // The least data it has.
    std::array<std::uint32_t, 18> none;  // s32s that become -1; 0 ends.
    std::array<std::uint32_t, 9> zero;   // And those that become 0; 0 ends.
    std::array<std::uint32_t, 3> homes;  // Places that become where it comes; 0 ends.
    std::array<std::uint32_t, 2> sight;  // f32s: how far it sees without an area; 0 ends.
    std::uint32_t lead;                  // The place it walks to with nobody in sight, 0 for none.
    std::uint32_t ground = 0;            // f32: the height of its ground, 0 for none.
    std::uint32_t chase = 0;             // s32: frames it goes on hunting unseen, 0 for none;
    std::uint32_t alarm = 0;             // and the u8 that is 3 for one that attacks at once.
    int runs = -1;                       // The animation it comes in, -1 for its own.
    std::uint32_t bold = 0;              // s32: 1 for one that goes for him, 0 for one that stands and taunts.
};

inline constexpr int kChase = 3600;
inline constexpr int kAlarm = 3;

inline constexpr float kSight = 30.0f;  // At least this far.

inline constexpr Freed kFreed[] = {
    // Swamp Beast: its areas to see by, its start, chase and jump paths, its movement's and its fall's
    // path, where it walks off to; and whether it starts as if jumping.
    {2466, 0x3A0, {0x390, 0x394, 0x398, 0x308, 0x30C, 0x364, 0x14C, 0xDC, 0x380}, {0x374}, {0x200}, {0x388}, 0x200},
    {2501, 0x390, {0x320, 0x328}, {}, {0x340, 0x350}, {}, 0},  // Brute: its route, and the squad it calls.
    {2638, 0x340, {0x210, 0x218}, {}, {0x2E0}, {}, 0},       // Chickenbot: its target and its area.
    // From rac2-decomp alone (guard.h, guard_init_check, guard_update; crawler.h, UpdateTaboraChaseEnemyAI).
    // Elite Henchman: its areas, points and paths, whom it hides or walks behind, rides on and calls;
    // and that it hides, waits to be called, rides, plays or patrols.
    {3747, 0x380, {0x230, 0x234, 0x25C, 0x260, 0x268, 0x270, 0x274, 0x290, 0x298, 0x29C, 0x2AC, 0x2B0, 0x2B4,
                   0x2C0, 0x2D4, 0x360, 0x364, 0x36C},
     {0x248, 0x24C, 0x27C, 0x294, 0x2A8, 0x2BC, 0x2C4, 0x2D0}, {0x370}, {0x238, 0x23C}, 0},
    // Brute, Class II: the same.
    {3748, 0x370, {0x230, 0x234, 0x264, 0x268, 0x278, 0x27C, 0x294, 0x29C, 0x2A0, 0x2AC, 0x2B0, 0x2B4,
                   0x350, 0x354, 0x35C},
     {0x248, 0x24C, 0x284, 0x28C, 0x298, 0x2A8, 0x2BC, 0x2C8}, {0x360}, {0x238, 0x23C}, 0},
    // Crawler: the volumes it sees by, its paths, whom it waits for; and the wait before it digs itself out.
    {2502, 0x490, {0x400, 0x404, 0x410, 0x414, 0x418, 0x41C, 0x420, 0x424, 0x428, 0x42C, 0x468},
     {0x440}, {0x210, 0x3E0, 0x3F0}, {}, 0, 0x434, 0x448, 0x40C, 9},
    // Protopet (protopet.h, protopet_check_hit_target). Off its ground (0x260) it ends itself at once: on Grelbin
    // each one sent went up in sparkles unseen (0.21.0). Also its areas, routes, group and links; the height below
    // which it is lost (no number is under -1 as one); how long it was blocked and the ground it stood on; and
    // (0x290, 0x294) how often it comes back, its bites and its way of coming.
    {2921, 0x330, {0x240, 0x25C, 0x260, 0x26C, 0x270, 0x278, 0x27C, 0x280, 0x2A0},
     {0x180, 0x188, 0x258, 0x290, 0x294}, {0x210, 0x230}, {0x244}, 0},
    // Joba's Tribesmen (joba_tribesman.h, tribe_fighter.h): the areas they see him in, their paths, flyer and post;
    // the route they walk and what they were told; how near he has to be without an area. Sent with those they stood
    // with nobody in sight (0.24.0). The moby at 0x270 stays: what they carry is held by its number.
    {3317, 0x590, {0x250, 0x254, 0x284, 0x288, 0x548, 0x54C, 0x558, 0x56C, 0x574, 0x57C, 0x580},
     {0x264, 0x528, 0x560, 0x570, 0x578}, {0x110}, {0x258, 0x25C}, 0, 0, 0, 0, 15, 0x294},
    {3318, 0x5C0, {0x250, 0x254, 0x284, 0x288, 0x548, 0x54C, 0x558, 0x56C, 0x57C, 0x5B8},
     {0x264, 0x528, 0x560, 0x570}, {0x110}, {0x258, 0x25C}, 0, 0, 0, 0, 3, 0x294},
    // Robot Guard (robot_guard.h): its areas, its way in, where on its path it goes; its turns in its group, and that
    // it stays dead for good, as its original would then. Not its path (0x158): the game looks it up unasked.
    {3007, 0x330, {0x150, 0x154, 0x164, 0x268, 0x26C}, {0x16C, 0x298, 0x2A0, 0x2A4}, {}, {}, 0, 0x2A8},
    // Chickenbot v2.0 (hopping_enemy.h): its area, and the path it strolls in. Without one it deletes itself, but only
    // as it is set up.
    {4587, 0x360, {0x230, 0x238}, {}, {0x300, 0x310}, {}, 0, 0, 0, 0, 6},
};

inline const Freed* freed(int oclass) {
    const auto it = std::find_if(std::begin(kFreed), std::end(kFreed), [&](const Freed& one) {
        return one.oclass == oclass;
    });
    return it != std::end(kFreed) ? &*it : nullptr;
}

// How one that waits in its own way (under water, in a drop ship, on the way in) starts to fight.
struct Wake {
    bool now = false;
    int state = 0;
    int behavior = 0;
    bool show = false;  // It and its parts may have been made neither to be seen nor hit.
};

inline Wake wake(int oclass, int state, int behavior) {
    switch (oclass) {
        case 2466:
            // Not set up yet (0), in the water (to 2), or led by a path that it is taken away at the end
            // of: set up anew where it comes. Put straight into its fight, one that had never been set up
            // could not die: its first fall set it up, with no health, under the ground (0.11.0).
            return {behavior < 3 || (behavior == 3 && state >= 6), 0, 0};
        case 2501:
            return {state >= 13 && state <= 22 && state != 16, 1, 0};
        case 2638:
            return {state == 13, 9, 2};
        case 3747:
            return {true, 0, 0, true};  // Set up anew.
        case 3748:
            return {state != 0, 1, 0, true};  // Not anew: that makes it a second gun.
        case 2502:
            return {state >= 1 && state <= 5, 3, 0};
        case 2921:
            // Waits to be launched, or on a path or route: set up anew.
            return {(state >= 1 && state <= 3) || (state >= 13 && state <= 15), 0, 0, true};
        case 3317:
            return {state != 0, 28, 2};  // Runs at him, whatever it sat or talked at.
        case 3318:
            return {state != 0, 23, 2};
        case 3007:
            return {state != 0, 15, 5, true};  // Loads and shoots; it may wait unseen.
        case 4587:
            return {state != 0, 9, 2};
        default:
            return {};
    }
}

// Whether one may be held and sent as it is: in state 0 the game has not set it up yet. Sent like that, Crawlers
// of a part of Tabora that was not loaded fought unseen (0.13.2). Only those set up anew as they come may.
inline bool set_up(int oclass, int state, int behavior) {
    const Wake up = wake(oclass, state, behavior);

    // On a beast or a flyer, whose place it takes each tick.
    if ((oclass == 3317 || oclass == 3318) && (state <= 3 || (behavior >= 5 && behavior <= 7))) {
        return false;
    }

    // Lies there to be looked at.
    if (oclass == 4587 && behavior == 4) {
        return false;
    }

    return state != 0 || (up.now && up.state == 0);
}

// Some kinds are blind without their area: they look for him with a height limit of 0, which nothing is ever
// under (weapon_is_target_in_range in rac2-decomp). So while he is near, the mod keeps them at it, with their
// own states and timers. What to do to one this tick:
struct Hunt {
    int state = -1;           // Starts this state, -1 to let it go on;
    int behavior = -1;        // takes up this behavior, -1 to keep its own;
    std::uint32_t timer = 0;  // and keeps the frames here in its data at `frames`, 0 for none.
    int frames = 0;
    bool word = false;        // An s32, not an s16.
};

inline constexpr float kHunts = 30.0f;     // Starts from this near,
inline constexpr float kHuntsTo = 40.0f;   // goes on up to here,
inline constexpr float kHuntsUp = 10.0f;   // and no farther than this over or under him.

// The longest that a Chickenbot v2.0 is thrown by a hit, in frames. Its code ends that only inside its area: outside, one
// shot left it replaying the hit where it stood, until it was killed (0.24.0 on Todano).
inline constexpr int kThrownMost = 45;

// `frames`: how long it has been in its state.
inline Hunt hunt(int oclass, int state, int behavior, float far, float up, int frames = 0) {
    const bool level = (up < 0.0f ? -up : up) <= kHuntsUp;
    const bool on = level && far <= kHuntsTo;
    const bool start = level && far <= kHunts;

    switch (oclass) {
        case 2501:
            // Brute: with frames left since it last saw him, it sees him.
            return on && state != 0 ? Hunt{-1, -1, 0x386, 60} : Hunt{};
        case 2638:
            // Chickenbot: calm or looking about it starts to run at him, and it does not lose him.
            if (start && state != 0 && state < 11 && (behavior == 0 || behavior == 1)) {
                return {9, 2, 0x33A, 60};
            }

            return on && state != 0 && behavior == 2 ? Hunt{-1, -1, 0x33A, 60} : Hunt{};
        case 4587:
            // The same, newer; and brought out of a hit, wherever he is.
            if (behavior == 3) {
                return state == 11 && frames >= kThrownMost ? Hunt{9, 2, 0x35A, 60} : Hunt{};
            }

            if (start && state != 0 && state < 11 && (behavior == 0 || behavior == 1)) {
                return {9, 2, 0x35A, 60};
            }

            return on && state != 0 && behavior == 2 ? Hunt{-1, -1, 0x35A, 60} : Hunt{};
        case 3747:
        case 3748: {
            // The guards shoot in turns that go on by themselves; only their "fights" stops them when they
            // see nobody. In "looks for him" (1) they shoot as well.
            const bool second = oclass == 3748;
            const std::uint32_t timer = second ? 0x240u : 0u;  // That one calms down in time.
            const bool idle = second ? state == 1 || (state >= 7 && state <= 17 && state != 15)
                                     : (state >= 1 && state <= 9) || state == 16;

            if (state == 0 || behavior < 0 || behavior > 2) {
                return {};
            }

            if (!on) {
                return behavior != 0 && !idle ? Hunt{second ? 13 : 9, 1} : Hunt{};
            }

            if (idle) {
                // Waits for a clear line, or notices him; then shoots.
                return start ? Hunt{second ? 19 : 21, 1, timer, 600, true} : Hunt{};
            }

            return {-1, 1, timer, 600, true};
        }
        case 3007:
            // With no clear line to him, or him within 8, it goes off along its path (behavior 6): sent to him it flew
            // up and away to one 150 units off (0.24.0). So it always fights where it is; the mod brings it nearer.
            if (state == 0 || state == 24 || behavior == 4) {
                return {};
            }

            return behavior == 5 || behavior == 6 ? Hunt{state == 15 || state == 16 || state == 23 ? -1 : 15, 5, 0x260, 250}
                                                  : Hunt{15, 5, 0x260, 250};
        default:
            return {};
    }
}

// A kind that does not move by itself off its path: the mod takes it over the floor to this near him.
inline constexpr bool carried(int oclass) { return oclass == 3007; }
inline constexpr float kCarriedTo = 9.0f;
inline constexpr float kCarriedSpeed = 6.0f;  // In a second.

// Kinds whose code does nothing while the part of the level that they belong to is not loaded, wherever they are.
inline constexpr bool sleeps_elsewhere(int oclass) { return oclass == 3317 || oclass == 3318; }

// A Protopet is blind without its area too, and nothing in its data says otherwise: at the end of each tick in
// which it chases (12) it stops, and stands (6). What to do after such a tick.
struct Pet {
    int state = -1;     // -1 to leave it alone;
    bool anew = false;  // starts that state, or goes on with it.
};

inline constexpr int kPetBlocked = 16;  // Its own code turns away from a wall after this many frames,
inline constexpr int kPetWaits = 60;    // and looks for him anew after this many next to him.

// `before` is its last state, `blocked` and `waited` are in frames.
inline Pet pet(int state, int before, int blocked, int waited, float far, float up) {
    if (state != 6 || (up < 0.0f ? -up : up) > kHuntsUp || far > kHuntsTo) {
        return {};
    }

    if (before == 10) {
        return {10, true};  // It was about to bite.
    }

    if (before != 12) {
        return far <= kHunts ? Pet{12, true} : Pet{};
    }

    if (blocked >= kPetBlocked) {
        return {16, true};
    }

    return {12, waited > kPetWaits};
}

// How far Ratchet may be from where the level put an enemy for it to be sent to him; one that keeps
// to its ground also comes no farther than that from it. One that is let go of it comes from anywhere.
inline constexpr float kRoamsNear = 80.0f;
inline constexpr float kBoundNear = 30.0f;
inline constexpr float kRoamsLevel = 15.0f;  // The same, up or down.
inline constexpr float kBoundLevel = 8.0f;

// Whether to hold copies of a kind whose copies failed where the level put them: only with All possible,
// and only when it is known what to do to them. The Receiver Bots fight on other levels.
inline bool worth_a_try(int oclass, bool all) {
    return all && (freed(oclass) != nullptr || oclass == 3809);
}

// ---- How they did ----

enum class Outcome {
    Fought,    // Next to him as he was hurt.
    Closed,    // Came at him.
    Shot,      // Hit or killed before it did either: says nothing of its kind.
    Other,     // Went, but not toward him, or stood and did something: he may have run, or it shoots.
    Stood,     // Did nothing.
    Vanished,  // Gone, and nobody killed it.
};

inline const char* outcome_name(Outcome outcome) {
    static const char* const kNames[] = {
        "fought", "came at you", "was shot first", "did something else", "stood still", "vanished by itself"
    };
    return kNames[static_cast<int>(outcome)];
}

struct Report {
    bool there = true;
    bool hurt = false;   // It was next to Ratchet as he lost health.
    bool hit = false;    // By anything, or killed.
    bool stirred = false;  // Its state changed: it did not only stand.
    float went = 0.0f;   // From where it came, up to where it was last,
    float before = 0.0f; // and how far from Ratchet it was then,
    float now = 0.0f;    // and was last.
};

inline Outcome judge(const Report& report) {
    if (report.hurt) {
        return Outcome::Fought;
    }

    // Not when only Ratchet moved.
    if ((report.there || report.hit) && report.went >= 2.0f
        && (report.now < 7.0f || report.now < report.before - 3.0f)) {
        return Outcome::Closed;
    }

    if (report.hit) {
        return Outcome::Shot;
    }

    if (!report.there) {
        return Outcome::Vanished;
    }

    return report.went >= 3.0f || report.stirred ? Outcome::Other : Outcome::Stood;
}

// What each kind did in this session's waves. One that never joined in is no longer sent.
class Tallies {
public:
    struct Tally {
        int oclass = -1;
        std::array<int, 6> times{};  // Of each Outcome.

        int count(Outcome outcome) const { return times[static_cast<std::size_t>(outcome)]; }
        bool given_up() const {
            return count(Outcome::Fought) + count(Outcome::Closed) == 0
                   && count(Outcome::Stood) + count(Outcome::Vanished) >= kGiveUp;
        }
    };

    static constexpr int kGiveUp = 4;

    // Null when there is no room for one more kind.
    const Tally* add(int oclass, Outcome outcome) {
        for (Tally& tally : m_tallies) {
            if (tally.oclass == oclass || tally.oclass == -1) {
                tally.oclass = oclass;
                ++tally.times[static_cast<std::size_t>(outcome)];
                return &tally;
            }
        }

        return nullptr;
    }

    // Whether enough of a kind sent far from their ground came at him: it roams, whatever its data has.
    bool roams(int oclass) const {
        return std::any_of(m_tallies.begin(), m_tallies.end(), [&](const Tally& tally) {
            return tally.oclass == oclass && tally.count(Outcome::Closed) >= 2;
        });
    }

    bool given_up(int oclass) const {
        return std::any_of(m_tallies.begin(), m_tallies.end(), [&](const Tally& tally) {
            return tally.oclass == oclass && tally.given_up();
        });
    }

private:
    std::array<Tally, 40> m_tallies{};
};

}  // namespace dds
