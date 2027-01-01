// SPDX-License-Identifier: GPL-3.0-or-later
//
// Dynamic Difficulty System for Going Commando: feeds the director (director.h) what the player
// does and applies what it answers, through OpenRAC's hook points. The ammo-per-shot rule is after
// OpenRAC's Difficulty mod, the enemy copies after NG++'s (both GPL-3.0-or-later, Copyright (c)
// 2026 the OpenRAC contributors).

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "arena.h"
#include "charge.h"
#include "director.h"
#include "engaged.h"
#include "game.h"
#include "openrac/games/rac2.hpp"
#include "openrac/mod.hpp"
#include "pacer.h"
#include "pose.h"
#include "ranks.h"
#include "floor_map.h"
#include "ground.h"
#include "health_bar.h"
#include "reinforcements.h"
#include "relief.h"
#include "routes.h"
#include "trails.h"

namespace dds {
namespace {

// More spare mobys for the copies, and the free ones the copies leave for the game's own effects.
constexpr int kPoolExtra = 512;
constexpr int kPoolKeepFree = 160;

// An enemy with no other this near where the level put it stands alone.
constexpr float kLoneDistance = 15.0f;

// The enemies held back for the waves: at most this many in a level, and of each enemy.
constexpr int kReservesMost = 48;
constexpr int kReservesEach = 2;
constexpr int kReservesEachMost = 8;  // Where few can be copied.
constexpr int kReservesFirst = 16;  // Made before the extra enemies.

// As they are used up more are copied from the level's living enemies, while nobody fights (top_up): once this many
// are missing, this many at once, no sooner than this after the last, and not when this many tries in a row made none.
constexpr int kTopUp = 8;
constexpr double kTopUpSeconds = 5.0;
constexpr int kTopUpTries = 24;

// The most enemies watched for who is in a fight.
constexpr std::size_t kWatched = 256;

// Where a wave comes from: enemies whose own ground is near (reinforcements.h), to spots this level
// with Ratchet,
constexpr float kLevelWith = 3.0f;
// to spots this far from him and from each other,
constexpr float kSpotNear = 9.0f;
constexpr float kSpotFar = 18.0f;
constexpr float kSpotClose = 6.0f;  // (the last tries for a wave that was asked for)
constexpr float kSpotGap = 2.5f;
// each reached over open ground, looked at in steps this long and high.
constexpr float kStep = 3.0f;
constexpr float kStepHeight = 1.8f;
constexpr int kTriangles = 8192;        // Room for the collision near Ratchet at first, and at most.
constexpr int kTrianglesMost = 65536;
constexpr float kFlat = 0.7f;        // The least a floor's normal points up.
constexpr float kEyeHeight = 1.0f;   // Of the lines that look for walls.
constexpr int kRunMost = 22;         // The most units one charges.
constexpr float kRunWide = 0.8f;     // Half as wide as it is as it runs,
constexpr float kFleeWide = 0.5f;    // and as it flees, where the map has more room than that.
constexpr int kRouteMost = 32;       // Points on a flight.
constexpr float kMapUp = 12.0f;      // The map looks this far up and down.
constexpr double kMapSeconds = 10.0;  // It is kept this long, as crates go and doors open, or until he is
constexpr float kMapMoved = 4.0f;    // this far from its middle.
constexpr double kLeadEach = 0.25;   // From one look at an enemy's way to the next.
constexpr float kLeadFar = 60.0f;    // One farther than this from him is not led.
constexpr int kCornerMost = 16;      // Squares on the map to the next corner at most.
constexpr int kRoutesTold = 40;      // Lines on that in a level.
constexpr int kBackTries = 4;        // Places looked at for one that comes up behind him,
constexpr double kBackSeconds = 2.5; // the warning of it,
constexpr double kBackAgain = 5.0;   // from one to the next at least,
constexpr double kBackAhead = 1.0;   // and how long it is there before the enemy is.
constexpr double kBackIn = 0.08;     // It is read at once, not faded in.
constexpr double kTrailSeconds = 120.0;  // Between lines in the log on the trail.
constexpr float kTurnsTick = 0.3f;   // How fast one that flees turns: radians a tick.
constexpr float kNeverThrown = 1e9f; // As many times its health a hit must take to throw it.
constexpr float kRunHigh = 1.6f;     // and it hits him unless he is this far over it.
constexpr float kDeepest = 6.0f;     // How far under an enemy its floor may be.
constexpr float kRoomWide = 1.6f;    // An enemy comes where this much all round it is free,
constexpr float kRoomHigh = 2.5f;    // and this much over it: times its size for a special one.
constexpr int kSpotTries = 48;       // For one enemy, the first half out of the picture,
constexpr int kTriesPerTick = 2;     // spread over ticks so that no frame waits for them.
constexpr float kHomeReach = 1.5f;   // A place in an enemy's data this near its own is its home.

constexpr double kIncomingSeconds = 2.0;
constexpr double kSpecialSeconds = 4.0;  // The same for a special enemy.
constexpr float kDropNear = 40.0f;       // Only enemies that die this near drop anything more.
constexpr double kDiesAgain = 5.0;       // An enemy that dies again this soon died once.
constexpr double kFallenSeconds = 5.0;   // An enemy with no health that is still there after this is stuck.
constexpr double kReportSeconds = 10.0;  // After a wave enemy came: the log says how it does.

constexpr double kNoticeSeconds = 2.5;
constexpr double kChosenSeconds = 5.0;  // The message after a choice in the menu.
constexpr double kRankSeconds = 4.0;    // The rank's own message.
constexpr float kBarNear = 50.0f;       // A special enemy this close gets the health bar,
constexpr float kBarFar = 70.0f;        // and keeps it up to here.
constexpr double kFadeSeconds = 0.4;    // At each end of it.
constexpr double kSaveSeconds = 1.0;   // Between writes of the level for the save.
constexpr double kLiveSeconds = 0.25;  // Between updates of the live numbers.
constexpr double kSaveChange = 0.001;

// The difficulties to choose in the mod's tab of OpenRAC's menu: the first follows the player, the
// rest hold one level. `value` is the setting's in the manifest.
struct Choice {
    const char* value;
    const char* name;
    double level;
};

constexpr Choice kChoices[] = {
    {"adapt", "Adapts to you", 0.0}, {"very_easy", "Very easy", -1.0}, {"easier", "Easier", -0.5},
    {"normal", "Normal", 0.0},       {"harder", "Harder", 0.5},        {"very_hard", "Very hard", 1.0},
};
constexpr std::uint32_t kChoiceCount = static_cast<std::uint32_t>(std::size(kChoices));
constexpr std::uint32_t kActionDifficulty = 1;
constexpr std::uint32_t kActionWave = 2;
constexpr std::uint32_t kActionSpecial = 3;

enum class Display { Off, Changes, Live };
enum class RankShown { Off, Changes, Always };

struct Place {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// A copy of an enemy made as the level loaded and held out of the game until a wave: not run, drawn,
// touched or aimed at. Its parts (its gun) are held with it.
struct Reserve {
    struct Piece {
        std::uint32_t moby = 0;
        int oclass = -1;
        std::uint32_t bytes = 0;  // Of its data.
        // As the game had them.
        std::uint16_t flags = 0;
        std::uint32_t collision = 0;
    };

    std::vector<Piece> pieces;  // Itself first.
    Place home;                 // Its original's place,
    std::uint32_t original = 0;  // and that one.
    Place at;                   // Its own.
    const Freed* freed = nullptr;  // How it is let go of its ground, if it can be.
    bool bound = false;         // It keeps to its own ground,
    int kept_by = kFree;        // and by what (reinforcements.h).
};

// One that came, until the log has told how it does.
struct Sent {
    std::uint32_t moby = 0;
    int oclass = -1;
    Place from;
    int ticks = 0;
    float before = 0.0f;  // How far from Ratchet it came.
    bool hit = false;     // Since then, or killed.
    std::uint8_t state = 0;  // Its own state as it came,
    bool stirred = false;    // which has changed since.
    bool near = true;        // It belongs near there: else how it does says nothing of its kind.
    bool alive = false;      // Its health was seen over nothing,
    bool died = false;       // and the game has recorded its death.
    int fallen = 0;          // Looks since its health was gone without that.
    std::uint32_t lead = 0;  // The place in its data that it walks to, kept at Ratchet; 0 for none.
    bool freed = false;      // Let go of its ground: some of those have to be kept at him (hunt).
    Place last;              // Where it was last seen,
    float far = 0.0f;        // this far from him.
    bool hurt = false;       // It was next to him as he lost health.
    bool mended = false;     // Its pose was found broken, and said so.
    Follow follow;           // Led round walls to him,
    MapPoint corner;         // by way of this,
    bool by_trail = false;   // on his trail, not the map.
    bool side = false;       // It goes round to his side,
    bool sided = false;      // or has.
    int waited = 0;          // Frames a Protopet has stood next to him.
    int carry = 0;           // Ticks left of the way it is carried,
    float turn = 0.0f;       // this way,
    float rise = 0.0f;       // as steep as this.
};

// An enemy of the level, looked at twice a second for whether it is in a fight with Ratchet.
struct Watched {
    std::uint32_t moby = 0;
    int oclass = -1;
    Place last;
    Foe foe;
    bool fights = false;  // At the last look.
};

// A round of an arena, with the game's own numbers.
struct Round {
    std::uint32_t at = 0;
    bool left_alone = false;  // On a clock, with counted shots or in a cage.
    std::array<int, 6> counts{};
};

struct State {
    openrac::Mod* mod = nullptr;
    const Disc* disc = nullptr;
    Director director;
    Values values;
    Display display = Display::Changes;
    std::uint32_t choice = 0;       // Of kChoices.
    std::uint32_t shown_choice = 0; // The one the menu shows.
    bool all_enemies = false;  // Also the enemies no one has tested copies of.

    // The lone enemies of this level that cannot be copied: tougher instead.
    struct Lone {
        std::uint32_t moby = 0;
        int oclass = -1;
    };

    std::vector<Lone> lone;

    Accumulator damage;
    std::array<Accumulator, kItems> shots;
    std::array<Accumulator, kItems> pickups;

    // The ammo, row and ownership of each item last tick, to see what a pickup gave.
    struct Item {
        std::int32_t ammo = 0;
        int row = -1;
        bool owned = false;
    };

    std::array<Item, kItems> items{};
    bool was_playing = false;  // The last tick was play, in the same level.
    int played_level = -1;

    std::int32_t health = 0;
    bool dead = false;  // This death is counted already.

    int shown_tier = 0;
    int notice_ticks = 0;

    RankShown rank_shown = RankShown::Changes;
    int rank = -1;       // Of kRanks, -1 before the first tick with this save.
    int rank_move = 0;   // 1 up, -1 down, 0 the first one.
    int rank_ticks = 0;  // Left of its message.

    // The waves.
    bool waves = true;
    double wave_rate = 1.0;
    Pacer pacer;
    std::vector<Reserve> reserves;
    std::vector<Sent> sent;

    // The level's own enemies that may be copied for the waves, for as long as they live.
    struct Source {
        int slot = 0;
        int oclass = -1;
        Place home;
    };

    std::vector<Source> sources;
    std::size_t source = 0;        // The next to copy,
    int top_up_ticks = 0;          // not before this,
    int top_up_failed = 0;         // and how many tries in a row made none.
    double top_up_worst = 0.0;     // Milliseconds of the slowest tick of it.
    std::vector<int> used;         // Every slot of the game's pool that had a copy or its part in this level.
    Tallies far_tallies;     // The same for those sent far from their ground.
    Tallies tallies;         // How each kind did, since the game was started.
    std::vector<Watched> watched;  // Never more than it has room for: nothing is allocated in play.
    int look_ticks = 0;            // Until the next look at them.
    int engaged = 0;               // How many were at the last.
    int own_enemies = 0;           // That the level put there,
    int enemies_now = 0;       // and with those this mod added, or less those it left out.
    double pace_chance = 0.0;      // Another each tick, for the pacer.
    bool asked_wave = false;       // One from the menu is due or here: anyone held may come.
    bool told_asked = false;       // Why it can't yet is told.
    bool told_floor = false;       // That he stands on nothing too, for this enemy.
    std::array<int, 7> refused{};  // The spots that were no good for this enemy, by Way,
    std::vector<openrac_collision_triangle> ground;  // The last look at the collision,
    int triangles = 0;             // this many of it, and after them the crates', doors' and others'
    int solids = 0;                // up to here.
    int ground_wait = 0;           // Ticks until the next, while he stands on nothing.
    std::uint32_t ground_for = 0;  // The enemy to be sent that the look was for, 0 for anything else.
    float send_height = 0.0f;      // How high over its floor it was,
    int send_surface = -1;         // and that floor's surface.
    int refused_ground = -1;       // and the last kind of ground that was not.

    // The floor round Ratchet: one map to go by while the next is made.
    std::array<FloorMap<openrac_collision_triangle>, 2> maps;
    int map = -1;                  // To go by, -1 for none.
    bool mapping = false;
    int map_surface = -1;          // He stands on this as it is made,
    int map_ticks = 0;             // for so long.
    int map_wait = 0;              // Ticks until the next.
    double map_worst = 0.0;        // Milliseconds of its slowest tick,
    double map_told = 0.0;         // and the most the log has.
    Flights flights;

    // Where he has walked in this level, for as long as the game runs.
    bool navigation = true;
    Trails trails;
    int trail_level = -1;
    int trail_wait = 0;            // Ticks until the next look for the floor under him.
    std::array<int, 256> off_foot{};  // Ticks in each of his states in which no trail is kept,
    int on_trail = 0;              // in those in which one is,
    int off_floor = 0;             // of those not on the level's floor,
    int trail_breaks = 0;          // points with no clear way from the last,
    int trail_ticks = 0;           // ticks until the log has it again,
    int trail_told = 0;            // and how many points it had then.
    double trail_worst = 0.0;      // Milliseconds of its slowest tick.
    bool trail_read = false;       // Its file was looked for.
    bool trail_warned = false;     // That it can't be kept is told.
    TrailWalks trail_walks;

    // Enemies led to him.
    int lead_turn = 0;             // Counts ticks: each is looked at in its own.
    int route_wanted = 0;          // Ticks the map is still wanted for one.
    Walks him_walks;               // From his square of the map,
    int him_map = -1;              // this one,
    int him_cell = -1;             // and this square.
    TrailWalks him_trail;          // And from his point of the trail,
    int him_point = -1;
    int him_ticks = 0;             // for so many ticks more.
    Walks side_walks;              // From the place at his side that one goes to now,
    int side_map = -1;             // on this map.
    float side_first = 1.0f;       // The left or the right is tried first.
    std::uint32_t sider = 0;       // That one, 0 for none,
    int side_wait = 0;             // and ticks until there may be another.
    double lead_worst = 0.0;       // Milliseconds of the slowest tick of it.
    int routes_told = 0;           // Lines in the log in this level.
    int trail_try = 0;             // Of kBackTries, for the enemy to come next.
    int back_ticks = 0;            // Left of the warning,
    int back_wait = 0;             // until there may be another, and until the one it is about comes.
    int back_hold = 0;

    bool told_none = false;  // The log has why the wave now due does not come.
    int spot_try = 0;        // Of kSpotTries, for the enemy to come next.
    float spot_turn = 0.0f;  // Turns the spots, so that waves differ.
    bool sending = false;    // An enemy is due and its spot is looked for.
    int incoming_ticks = 0;  // Left of the message.

    // The special enemies.
    struct OneSpecial {
        std::uint32_t moby = 0;
        int oclass = -1;
        int kind = 0;
        std::uint32_t block = 0;  // Where its health is, 0 when unknown.
        double full = 0.0;        // The most it had,
        double health = 0.0;      // and has now.
        Stamina stamina{};
        int hits = 0;             // That it read,
        int ticks = 0;            // how long since the first,
        double dealt = 0.0;       // what they would have taken
        double let_through = 0.0; // and did take,
        double counted = 0.0;     // of that up to the last tick,
        double unseen = 0.0;      // and what it lost to anything else.

        // Its own move: from here, this way, with the floor at each unit of it.
        Charge charge{};
        Place from{};
        float turn = 0.0f;
        std::array<float, kRunMost + 1> floors{};
        bool other_side = false;  // The next flight swerves the other way.
        std::array<Place, kRouteMost> route{};  // And a flight: over these,
        std::array<float, kRouteMost> along{};  // so far from its start,
        int points = 0;
        int corners = 0;
        bool by_map = false;
        bool lit = false;         // Drawn white.

        // How it takes a hit: where that is, 0 when unknown, and what it was before the move.
        std::uint32_t react = 0;
        bool braced = false;
        float small_hit = 0.0f;
        float big_hit = 0.0f;
        std::uint8_t no_small = 0;
    };

    // The last hit changed in each place of the game's ring.
    struct Changed {
        std::uint32_t victim = 0;
        float damage = 0.0f;
    };

    std::array<Changed, kHits> changed{};
    int hits_told = 0;

    HealthBar bar;             // Of this one:
    std::uint32_t barred = 0;
    int white = 0;             // The picture its pieces are made of.

    bool special_on = true;
    std::vector<OneSpecial> specials;
    std::vector<std::uint32_t> painted;  // All that wore a special's look since the level began.
    int next_special = -1;  // Comes first in the wave now starting.
    int asked_special = -1; // From the menu; the next press asks for the kind after.
    bool special_due = false;
    int shown_special = -1; // In the message.

    // What enemies drop.
    bool drops = true;
    Accumulator health_drops;
    Accumulator ammo_drops;

    // Who died just now: some enemies die twice, and count once.
    struct Dead {
        std::uint32_t moby = 0;
        int oclass = -1;
        int ticks = 0;
    };

    std::array<Dead, 16> dead_now{};
    std::size_t next_dead = 0;
    double chance = 0.0;          // The last roll().

    // The arena of this level.
    bool arenas = true;
    const Arena* arena = nullptr;
    std::uint32_t arena_moby = 0;
    std::vector<Round> rounds;
    std::array<int, 6> waiting{};  // How many of each kind it has.

    int live_ticks = 0;
    int save_ticks = 0;
    double saved_level = 0.0;
};

std::unique_ptr<State> g_state;

State& state() {
    return *g_state;
}

// ---- Game memory ----

template <class T>
T read(std::uint32_t at) {
    return state().mod->memory().read<T>(at);
}

template <class T>
void write(std::uint32_t at, T value) {
    state().mod->memory().write<T>(at, value);
}

std::uint32_t at(std::uint32_t address) {
    return state().mod->relocate(address);
}

// The game's memory, or the port's room with the copies' data.
bool in_ram(std::uint32_t address, std::uint32_t size) {
    return (address != 0 && address < kRamSize && size <= kRamSize - address)
           || (address >= kPortRoom && address - kPortRoom < kPortRoomSize
               && size <= kPortRoomSize - (address - kPortRoom));
}

std::uint32_t hero_moby() {
    return read<std::uint32_t>(at(state().disc->hero) + kHeroMoby);
}

std::int32_t hero_health() {
    return read<std::int32_t>(at(state().disc->hero) + kHeroHealth);
}

int moby_class(std::uint32_t moby) {
    return in_ram(moby, kMobyClass + 2u) ? read<std::uint16_t>(moby + kMobyClass) : -1;
}

bool is_enemy(std::uint32_t moby) {
    if (!in_ram(moby, kMobyClass + 2u) || moby == hero_moby()) {
        return false;
    }

    const auto info = read<std::uint32_t>(moby + kMobyClassInfo);
    return in_ram(info, kClassKind + 2u) && read<std::int16_t>(info + kClassKind) == kKindEnemy;
}

bool in_space() {
    const int level = state().mod->loaded_level();
    return std::find(std::begin(kSpaceLevels), std::end(kSpaceLevels), level)
           != std::end(kSpaceLevels);
}

int item_row(int item) {
    return read<std::uint8_t>(at(state().disc->item_row) + static_cast<std::uint32_t>(item));
}

int ammo_max(int row) {
    return read<std::uint16_t>(
        at(state().disc->weapon_table) + static_cast<std::uint32_t>(row) * kRowBytes + kRowAmmoMax
    );
}

std::uint32_t ammo_address(int item) {
    return at(state().disc->ammo) + 4u * static_cast<std::uint32_t>(item);
}

bool owned(int item) {
    return read<std::uint8_t>(at(state().disc->owned) + static_cast<std::uint32_t>(item)) != 0;
}

// How full the owned guns are on average, 0 to 1.
double ammo_reserve() {
    double sum = 0.0;
    int guns = 0;

    for (int item = 0; item < kItems; ++item) {
        const int most = owned(item) ? ammo_max(item_row(item)) : 0;

        if (most > 0) {
            sum += std::clamp(
                static_cast<double>(read<std::int32_t>(ammo_address(item))) / most, 0.0, 1.0
            );
            ++guns;
        }
    }

    return guns > 0 ? sum / guns : 1.0;
}

void refresh_values() {
    state().values = state().director.values(
        state().mod->loaded_level() >= 0 ? ammo_reserve() : 1.0
    );
}

// ---- What the player does ----

// `hit`: by one, and not a fall.
void count_death(bool hit) {
    // One death, however many ways it shows.
    if (state().dead) {
        return;
    }

    state().dead = true;

    if (hit) {
        state().director.died();
    } else {
        state().director.fell();
    }

    state().mod->info(hit ? "death: by a hit" : "death: with no hit (a fall), which counts for less");
    refresh_values();
}

template <class Original>
void take_damage(Original original, std::int32_t amount) {
    // A heal, nothing, or a ship's fight: the game's own.
    if (amount <= 0 || in_space()) {
        original(amount);
        return;
    }

    double scale = state().values.enemy_damage;

    // Clank on his own has four health and only a punch: never hit harder.
    if (scale > 1.0 && moby_class(hero_moby()) == kClankHeroClass) {
        scale = 1.0;
    }

    const std::int32_t points = scale == 1.0 ? amount : state().damage.take(amount * scale);

    // Rounded to nothing this time; the fraction counts toward the next hit.
    if (points <= 0) {
        return;
    }

    const std::int32_t before = hero_health();
    original(points);
    const std::int32_t after = std::max(0, hero_health());

    if (before > after) {
        const std::int32_t most = read<std::int32_t>(at(state().disc->max_health));
        const double share = static_cast<double>(before - after) / std::max({most, before, 1});
        state().director.hurt(share);
        state().pacer.hurt(share);

        for (Watched& one : state().watched) {
            one.foe.hurt_him();
        }

        for (Sent& sent : state().sent) {
            sent.hurt |= sent.ticks > 0 && sent.far < kHurtsNear;
        }

        refresh_values();

        if (after == 0) {
            count_death(true);
        }
    }
}

void watch(std::uint32_t moby);

// An enemy was hit or killed: it is in the fight.
void enemy_hit(std::uint32_t moby) {
    // One that the level made since it loaded is new here.
    watch(moby);

    for (Watched& one : state().watched) {
        if (one.moby == moby) {
            one.foe.fought();
        }
    }

    for (Sent& sent : state().sent) {
        sent.hit |= sent.ticks > 0 && sent.moby == moby;
    }
}

State::OneSpecial* special_at(std::uint32_t moby) {
    for (State::OneSpecial& one : state().specials) {
        if (one.moby == moby && one.oclass == moby_class(moby)) {
            return &one;
        }
    }

    return nullptr;
}

void drop_for(std::uint32_t enemy);
int ticks(double seconds);

// Whether this is an enemy's first death, or its next one a moment later.
bool first_death(std::uint32_t moby) {
    const int oclass = moby_class(moby);

    for (const State::Dead& dead : state().dead_now) {
        if (dead.ticks > 0 && dead.moby == moby && dead.oclass == oclass) {
            return false;
        }
    }

    state().dead_now[state().next_dead] = {moby, oclass, ticks(kDiesAgain)};
    state().next_dead = (state().next_dead + 1) % state().dead_now.size();
    return true;
}

template <class Original>
void record_death(Original original, std::uint32_t moby, std::int32_t flags, std::int32_t arg) {
    // Asked first: the game may clear the moby.
    const bool enemy = !in_space() && is_enemy(moby) && first_death(moby);

    for (Sent& sent : state().sent) {
        sent.died |= sent.moby == moby;
    }

    // Before too: they come from where it is.
    if (enemy) {
        enemy_hit(moby);
        drop_for(moby);
    }

    original(moby, flags, arg);

    if (enemy) {
        state().director.killed();
        state().pacer.killed();
        refresh_values();
    }
}

// ---- What the difficulty changes ----

// Hits told in the log for each level load, to see what each gun's do.
constexpr int kHitsTold = 20;

bool from_gun(std::uint32_t source) {
    const int oclass = moby_class(source);

    if (std::find(std::begin(kGunSources), std::end(kGunSources), oclass) != std::end(kGunSources)) {
        return true;
    }

    const auto held = read<std::int32_t>(at(state().disc->hero) + kHeroHeld);

    // Ratchet's own swing: the Walloper's, or the wrench's.
    if (source == hero_moby()) {
        return held == kWalloper;
    }

    // Anything else (a mine, a robot, a blast not in the table): the gun in hand, if one is.
    return held >= 0 && held < kItems && ammo_max(item_row(held)) > 0 && !is_enemy(source);
}

bool is_lone(std::uint32_t moby) {
    return std::any_of(state().lone.begin(), state().lone.end(), [&](const State::Lone& lone) {
        return lone.moby == moby && lone.oclass == moby_class(moby);
    });
}

// The hit an enemy reads, changed once however often it is read. Not as it is posted: the game's own
// collision code puts a hit straight in the ring (a rocket that flies into an enemy), past post_hit.
template <class Original>
std::uint32_t get_hit(Original original, std::uint32_t victim, std::uint32_t mask, std::int32_t keep) {
    const std::uint32_t hit = original(victim, mask, keep);

    if (hit == 0 || in_space() || !is_enemy(victim)) {
        return hit;
    }

    const float damage = read<float>(hit + kHitDamage);
    State::Changed& changed = state().changed[hit / kHitBytes % kHits];

    // What is there is what was written for this one: read before.
    if (damage <= 0.0f || (changed.victim == victim && changed.damage == damage)) {
        return hit;
    }

    const Values& values = state().values;
    const auto source = read<std::uint32_t>(hit + kHitSource);
    enemy_hit(victim);
    double scale = 1.0 / values.enemy_health;

    if (values.lone_health != 1.0 && is_lone(victim)) {
        scale /= values.lone_health;
    }

    State::OneSpecial* special = special_at(victim);

    if (special != nullptr) {
        scale /= kSpecialKinds[special->kind].health;
    }

    if (values.gun_damage != 1.0 && from_gun(source)) {
        scale *= values.gun_damage;
    }

    if (special != nullptr) {
        ++special->hits;
        special->dealt += damage;

        if (special->full > 0.0) {
            scale = special->stamina.take(damage * scale / special->full) * special->full / damage;
        }

        special->let_through += damage * scale;
    }

    changed = {victim, static_cast<float>(damage * scale)};
    write<float>(hit + kHitDamage, changed.damage);

    if (state().hits_told < kHitsTold) {
        ++state().hits_told;
        char text[120];
        std::snprintf(
            text, sizeof text, "hit: class %d by class %d, %.1f made %.1f%s", moby_class(victim),
            moby_class(source), damage, changed.damage, special != nullptr ? " (special)" : ""
        );
        state().mod->info(text);
    }

    return hit;
}

template <class Original>
std::int32_t take_ammo(Original original, std::int32_t item, std::int32_t amount) {
    const double scale = state().values.ammo_use;
    const std::int32_t id =
        item < 0 ? read<std::int32_t>(at(state().disc->hero) + kHeroHeld) : item;

    if (scale == 1.0 || amount <= 0 || id < 0 || id >= kItems) {
        return original(item, amount);
    }

    const std::int32_t have = read<std::int32_t>(ammo_address(id));

    // Not enough for the game's own shot: it refuses, as it would.
    if (have < amount) {
        return original(item, amount);
    }

    // The last rounds still fire when the shot would take more than is left.
    return original(item, std::min(have, state().shots[static_cast<std::size_t>(id)].take(amount * scale)));
}

// Scales what pickups gave since the last tick. Only from one tick of play to the next, so the
// vendor, a load or a save never counts, nor a new or upgraded gun's first ammo.
void scale_pickups(bool scale_now) {
    const double scale = state().values.ammo_pickup;

    for (int item = 0; item < kItems; ++item) {
        State::Item now{read<std::int32_t>(ammo_address(item)), item_row(item), owned(item)};
        State::Item& last = state().items[static_cast<std::size_t>(item)];
        const std::int32_t gained = now.ammo - last.ammo;

        if (scale_now && gained > 0 && now.owned && last.owned && now.row == last.row
            && scale != 1.0) {
            const int most = ammo_max(now.row);

            // A gun filled to the top may have had more offered: left full.
            if (now.ammo < most) {
                const int give =
                    state().pickups[static_cast<std::size_t>(item)].take(gained * scale);
                now.ammo = std::min(most, last.ammo + std::max(1, give));
                write<std::int32_t>(ammo_address(item), now.ammo);
            }
        }

        last = now;
    }
}

// ---- Enemies, as a level loads ----

const SpawnEntry* spawn_entry(int level, int oclass) {
    for (const SpawnEntry& entry : kSpawnTable) {
        if (entry.level == level && entry.oclass == oclass) {
            return &entry;
        }
    }

    return nullptr;
}

std::uint32_t moby_at(int slot) {
    const auto first = read<std::uint32_t>(at(state().disc->moby_table));
    return first + static_cast<std::uint32_t>(slot) * kMobyBytes;
}

int moby_group(int slot) {
    const std::uint32_t moby = moby_at(slot);
    return in_ram(moby, kMobyBytes) ? read<std::uint8_t>(moby + kMobyGroup) : kNoGroup;
}

bool no_copy(int level, int oclass) {
    return std::any_of(std::begin(kNoCopy), std::end(kNoCopy), [&](const NoCopy& entry) {
        return entry.oclass == oclass && (entry.level == level || entry.level == kAnyLevel);
    });
}

bool pool_has_room() {
    openrac_moby_pool pool{};
    pool.size = sizeof pool;
    return state().mod->api().moby_pool_status(state().mod->handle(), &pool) == OPENRAC_HOOK_OK
           && pool.free >= kPoolKeepFree;
}

// What each moby made for itself as it started (the level's load runs every moby once): a guard's
// gun, a trooper's torso and arms. They are mobys of their own, which only their owner takes away.
class Parts {
public:
    // `copies`: what OpenRAC copied, each with its original. A copy has as much data as that, not
    // the little a spawned moby has.
    explicit Parts(
        const std::vector<openrac_moby>& mobys,
        const std::map<std::uint32_t, std::uint32_t>& copies = {}
    ) {
        std::vector<std::uint32_t> starts;  // Of every moby's data: one's ends where the next begins.

        for (const openrac_moby& moby : mobys) {
            if ((moby.flags & OPENRAC_MOBY_DEAD) != 0) {
                continue;
            }

            const std::uint32_t at = moby_at(moby.slot);

            if (!in_ram(at, kMobyBytes)) {
                continue;
            }

            starts.push_back(read<std::uint32_t>(at + kMobyPvars));

            if (moby.key < 0 && at != hero_moby() && copies.count(at) == 0) {
                m_slots[at] = moby.slot;
            }
        }

        std::sort(starts.begin(), starts.end());

        if (!m_slots.empty()) {
            m_first = m_slots.begin()->first;
            m_last = m_slots.rbegin()->first;
        }

        // The level's own come first in the list, so an original's size is known before its copies'.
        for (const openrac_moby& moby : mobys) {
            const std::uint32_t at = moby_at(moby.slot);

            if ((moby.flags & OPENRAC_MOBY_DEAD) != 0 || !in_ram(at, kMobyBytes)) {
                continue;
            }

            const std::uint32_t data = read<std::uint32_t>(at + kMobyPvars);
            std::uint32_t size = moby.key < 0 ? kSpawnedPvars : kPvarsMost;
            const auto copy = copies.find(at);

            if (copy != copies.end() && !in_slot(data, moby.slot)) {
                size = std::max(size, bytes(copy->second));
            }

            const auto next = std::upper_bound(starts.begin(), starts.end(), data);

            if (next != starts.end()) {
                size = std::min(size, *next - data);
            }

            m_bytes[at] = in_ram(data, size) ? size : 0u;

            for (std::uint32_t off = 0; in_ram(data, size) && off + 4u <= size; off += 4u) {
                name(at, read<std::uint32_t>(data + off));
            }

            // One made for another belongs to it, whether its owner's data names it or not.
            if (m_slots.count(at) != 0) {
                const auto parent = read<std::uint32_t>(at + kMobyParent);

                if (in_ram(parent, kMobyBytes)) {
                    name(parent, at);
                }
            }
        }
    }

    // The slots of the parts of the moby in `slot`, and of their own. False when something else
    // uses one too, so that neither may go.
    bool of(int slot, std::vector<int>& out) const {
        std::vector<std::uint32_t> all{moby_at(slot)};

        for (std::size_t i = 0; i < all.size(); ++i) {
            const auto it = m_named.find(all[i]);

            for (const std::uint32_t part : it != m_named.end() ? it->second : kNone) {
                if (std::find(all.begin(), all.end(), part) == all.end()) {
                    all.push_back(part);
                }
            }
        }

        for (const auto& [owner, parts] : m_named) {
            if (std::find(all.begin(), all.end(), owner) != all.end()) {
                continue;
            }

            for (const std::uint32_t part : parts) {
                if (std::find(all.begin(), all.end(), part) != all.end()) {
                    return false;
                }
            }
        }

        for (std::size_t i = 1; i < all.size(); ++i) {
            out.push_back(m_slots.at(all[i]));
        }

        return true;
    }

    // How long the data of the moby at `moby` may be: it ends where another's begins.
    std::uint32_t bytes(std::uint32_t moby) const {
        const auto it = m_bytes.find(moby);
        return it != m_bytes.end() ? it->second : 0u;
    }

private:
    // Whether `data` is the little that the game keeps for the pool's slot `slot`, going by where
    // the other spawned mobys have theirs: one after the other.
    bool in_slot(std::uint32_t data, int slot) const {
        return std::any_of(m_slots.begin(), m_slots.end(), [&](const auto& other) {
            const std::uint32_t its = read<std::uint32_t>(other.first + kMobyPvars);
            return static_cast<std::int64_t>(data) - its
                   == static_cast<std::int64_t>(slot - other.second) * kSpawnedPvars;
        });
    }

    void name(std::uint32_t owner, std::uint32_t part) {
        // Nearly all of an enemy's data is no moby: told without a search, as this also runs in play.
        if (part >= m_first && part <= m_last && owner != part && m_slots.count(part) != 0) {
            m_named[owner].push_back(part);
        }
    }

    inline static const std::vector<std::uint32_t> kNone{};
    std::uint32_t m_first = 1;
    std::uint32_t m_last = 0;
    std::map<std::uint32_t, int> m_slots;                         // The spawned mobys.
    std::map<std::uint32_t, std::uint32_t> m_bytes;
    std::map<std::uint32_t, std::vector<std::uint32_t>> m_named;  // By who names them.
};

// Whether no other enemy the level placed stands near `moby`.
bool stands_alone(const openrac_moby& moby, const std::vector<openrac_moby>& placed) {
    return std::none_of(placed.begin(), placed.end(), [&](const openrac_moby& other) {
        const float x = other.position[0] - moby.position[0];
        const float y = other.position[1] - moby.position[1];
        const float z = other.position[2] - moby.position[2];
        return other.slot != moby.slot && x * x + y * y + z * z < kLoneDistance * kLoneDistance;
    });
}

// ---- The waves' enemies ----

Place place_of(std::uint32_t moby) {
    return {
        read<float>(moby + kMobyPosition), read<float>(moby + kMobyPosition + 4u),
        read<float>(moby + kMobyPosition + 8u)
    };
}

float flat_distance(const Place& a, const Place& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

int ticks(double seconds) {
    return static_cast<int>(seconds * state().disc->ticks_per_second);
}

bool still_there(std::uint32_t moby, int oclass) {
    return moby_class(moby) == oclass && read<std::uint8_t>(moby + kMobyState) < kStateGone;
}

// Where held enemies wait: this far along x from their places. Out of the level, or one squad's
// attacker, which is its member nearest to Ratchet, could be one that never moves.
constexpr float kParked = 2000.0f;
// Times a level's load looks for ground to copy an enemy on that has none under it.
constexpr int kBorrowTries = 400;
constexpr std::size_t kBorrowEach = 8;  // And for one enemy.
constexpr float kPutThere = 20.0f;

// Adds an enemy to those watched, in the place of one that is gone when there is no more room.
void watch(std::uint32_t moby) {
    auto& watched = state().watched;
    Watched* free = nullptr;

    for (Watched& one : watched) {
        if (one.moby == moby && one.oclass == moby_class(moby)) {
            return;
        }

        if (one.moby == moby || (free == nullptr && !still_there(one.moby, one.oclass))) {
            free = &one;
        }
    }

    const Watched fresh{moby, moby_class(moby), place_of(moby), {}};

    if (free != nullptr) {
        *free = fresh;
    } else if (watched.size() < kWatched) {
        watched.push_back(fresh);
    }
}

// Twice a second: how many enemies are in a fight with Ratchet. False in between.
bool look_around(const Place& hero) {
    if (--state().look_ticks > 0) {
        return false;
    }

    state().look_ticks = ticks(kLookSeconds);
    state().engaged = 0;

    for (Watched& one : state().watched) {
        if (!still_there(one.moby, one.oclass)
            || (read<std::uint16_t>(one.moby + kMobyFlags) & kFlagNoUpdate) != 0) {
            one.fights = false;
            continue;
        }

        const Place now = place_of(one.moby);
        const float went = flat_distance(now, one.last);
        one.last = now;
        // Farther than any enemy runs in that time: it was put there.
        one.fights = one.foe.look(flat_distance(now, hero), now.z - hero.z, went < kPutThere ? went : 0.0f);
        state().engaged += one.fights;
    }

    return true;
}

// Ends the blend that a copy may be in from a kept pose. The game lends such a pose to one moby, by its
// address, so a copy made in the middle of its original's blend names a pose that is soon another enemy's,
// with other joints: started on its next animation then, it crashed the game (0.13.1, Tabora's Crawlers,
// which are all blending as the level loads). It stands at once as it would have at the end.
void end_blend(std::uint32_t moby) {
    const auto next = read<std::uint32_t>(moby + kMobyNextFrameAt);

    if (read<std::uint8_t>(moby + kMobySeq) != kSeqKept || !in_ram(next, 4u)) {
        return;
    }

    write<std::uint8_t>(moby + kMobySeq, read<std::uint8_t>(moby + kMobyNextSeq));
    write<std::uint8_t>(moby + kMobyFrame, read<std::uint8_t>(moby + kMobyNextFrame));
    write<std::uint32_t>(moby + kMobyFrameAt, next);
    write<float>(moby + kMobyAnimRate, read<float>(next));
    write<float>(moby + kMobyAnimTime, 0.0f);
}

// A copy has the original's numbers of what the game lends out, as the poses laid over its own: another
// enemy's as soon as the original gives them back. And joints turned by data that is not its own, if any.
void drop_lent(std::uint32_t moby, std::uint32_t bytes) {
    write<std::uint32_t>(moby + kMobyLayers, 0);
    const auto data = read<std::uint32_t>(moby + kMobyPvars);
    std::uint32_t at = read<std::uint32_t>(moby + kMobyJointTurns);

    for (int i = 0; at != 0 && i < 64; ++i) {
        if (at < data || at + kJointTurnNext + 4u > data + bytes) {
            write<std::uint32_t>(moby + kMobyJointTurns, 0);
            state().mod->warn("class " + std::to_string(moby_class(moby)) + ": turned joints not its own, dropped");
            return;
        }

        at = read<std::uint32_t>(at + kJointTurnNext);
    }
}

// Starts animation `seq` from its first frame, -1 for the one it is in or goes to, with no blend. As the game's
// anim_start_immediate, all from its class: nothing is left of where its copy was made.
void fresh_pose(std::uint32_t moby, int seq) {
    const auto info = read<std::uint32_t>(moby + kMobyClassInfo);
    const int which = seq >= 0 ? seq : read<std::uint8_t>(moby + kMobyNextSeq);

    if (!in_ram(info, kClassSeqAt + 4u * static_cast<std::uint32_t>(which + 1))
        || which >= read<std::uint8_t>(info + kClassSeqs)) {
        return;
    }

    const auto run = read<std::uint32_t>(info + kClassSeqAt + 4u * static_cast<std::uint32_t>(which));

    if (!in_ram(run, kSeqFrameAt + 8u) || read<std::uint8_t>(run + kSeqFrames) == 0) {
        return;
    }

    const std::uint32_t second = read<std::uint8_t>(run + kSeqFrames) > 1 ? 1u : 0u;
    const auto first = read<std::uint32_t>(run + kSeqFrameAt);
    const auto next = read<std::uint32_t>(run + kSeqFrameAt + 4u * second);

    if (!in_ram(first, kPoseHead) || !in_ram(next, kPoseHead)) {
        return;
    }

    write<std::uint8_t>(moby + kMobySeq, static_cast<std::uint8_t>(which));
    write<std::uint8_t>(moby + kMobyNextSeq, static_cast<std::uint8_t>(which));
    write<std::uint8_t>(moby + kMobyFrame, 0);
    write<std::uint8_t>(moby + kMobyNextFrame, static_cast<std::uint8_t>(second));
    write<std::uint32_t>(moby + kMobyFrameAt, first);
    write<std::uint32_t>(moby + kMobyNextFrameAt, next);
    write<float>(moby + kMobyAnimTime, 0.0f);
    write<float>(moby + kMobyAnimSpeed, 1.0f);
    write<float>(moby + kMobyAnimRate, read<float>(first));
    write<std::uint8_t>(
        moby + kMobyAnimFlags, static_cast<std::uint8_t>(read<std::uint8_t>(moby + kMobyAnimFlags) & ~kAnimEnded)
    );
}

bool good_pose(std::uint32_t moby, std::uint32_t frame_at) {
    const auto info = read<std::uint32_t>(moby + kMobyClassInfo);
    const auto frame = read<std::uint32_t>(moby + frame_at);
    return in_ram(info, kClassJoints + 1u) && in_ram(frame, kPoseHead + kPoseMost)
           && pose_fits(read<std::uint8_t>(info + kClassJoints),
                        [&](std::uint32_t off) { return read<std::uint8_t>(frame + off); });
}

void hold(const Reserve::Piece& piece) {
    write<std::uint16_t>(
        piece.moby + kMobyFlags,
        static_cast<std::uint16_t>((piece.flags | kFlagHidden | kFlagNoUpdate) & ~kFlagsTarget)
    );
    write<std::uint8_t>(piece.moby + kMobyInView, 0);
    write<std::uint32_t>(piece.moby + kMobyCollision, 0);
}

// The game's own step after it moves a moby: its matrix, its bounds, and what it may touch.
void settle(std::uint32_t moby) {
    if (void* place = state().mod->api().function(state().disc->place_moby)) {
        reinterpret_cast<void (*)(std::uint32_t)>(place)(moby);
    }
}

// Moves a held enemy to `to`, and every place its data has for its home along, or it would walk
// back to where the level put it.
// Returns how many such places it found.
int move_reserve(const Reserve& reserve, const Place& to) {
    int homes = 0;
    const auto near = [](const Place& a, const Place& b) {
        return flat_distance(a, b) < kHomeReach && std::fabs(a.z - b.z) < kHomeReach;
    };

    for (const Reserve::Piece& piece : reserve.pieces) {
        const Place was = place_of(piece.moby);
        write<float>(piece.moby + kMobyPosition, was.x - kParked + to.x - reserve.at.x);
        write<float>(piece.moby + kMobyPosition + 4u, was.y + to.y - reserve.at.y);
        write<float>(piece.moby + kMobyPosition + 8u, was.z + to.z - reserve.at.z);

        // The ball it is drawn and hit by was left behind when it was parked.
        if (read<float>(piece.moby + kMobySphere + 12u) > 0.0f) {
            const float moved[3] = {to.x - reserve.at.x, to.y - reserve.at.y, to.z - reserve.at.z};

            for (std::uint32_t i = 0; i < 3u; ++i) {
                const std::uint32_t at = piece.moby + kMobySphere + 4u * i;
                write<float>(at, read<float>(at) + moved[i] * kSphereUnits);
            }
        }

        const auto data = read<std::uint32_t>(piece.moby + kMobyPvars);

        for (std::uint32_t off = 0; in_ram(data, piece.bytes) && off + 12u <= piece.bytes; off += 4u) {
            const Place p{
                read<float>(data + off), read<float>(data + off + 4u), read<float>(data + off + 8u)
            };

            if (near(p, reserve.home) || near(p, reserve.at)) {
                write<float>(data + off, to.x);
                write<float>(data + off + 4u, to.y);
                write<float>(data + off + 8u, to.z);
                ++homes;
                off += 8u;  // Past this place.
            }
        }
    }

    return homes;
}

bool whole(const Reserve& reserve) {
    return std::all_of(reserve.pieces.begin(), reserve.pieces.end(), [](const Reserve::Piece& piece) {
        return still_there(piece.moby, piece.oclass);
    });
}

// Takes what is left of a held enemy out of the level, for good.
void discard(const Reserve& reserve) {
    const auto first = read<std::uint32_t>(at(state().disc->moby_table));

    for (const Reserve::Piece& piece : reserve.pieces) {
        if (still_there(piece.moby, piece.oclass)) {
            state().mod->api().moby_kill(
                state().mod->handle(), static_cast<int>((piece.moby - first) / kMobyBytes)
            );
        }
    }
}

void put_place(std::uint32_t at, const Place& place) {
    write<float>(at, place.x);
    write<float>(at + 4u, place.y);
    write<float>(at + 8u, place.z);
}

// How the enemy is let go of its ground, if its kind can be and its data is as expected.
const Freed* freed_of(const Reserve::Piece& self) {
    const Freed* how = freed(self.oclass);
    return how != nullptr && self.bytes >= how->bytes
                   && in_ram(read<std::uint32_t>(self.moby + kMobyPvars), self.bytes)
               ? how : nullptr;
}

Wake wake_of(const Reserve& reserve) {
    const std::uint32_t moby = reserve.pieces[0].moby;
    return reserve.freed != nullptr
               ? wake(reserve.pieces[0].oclass, read<std::uint8_t>(moby + kMobyState),
                      read<std::uint8_t>(moby + kMobyBehavior))
               : Wake{};
}

// Where a block that its data points to is, 0 when it has none, or not `bytes` of it.
std::uint32_t block_of(const Reserve::Piece& self, std::uint32_t pointer, std::uint32_t bytes) {
    const auto data = read<std::uint32_t>(self.moby + kMobyPvars);

    if ((self.flags & kFlagHasBlocks) == 0 || self.bytes < pointer + 4u || !in_ram(data, self.bytes)) {
        return 0;
    }

    const auto at = read<std::uint32_t>(data + pointer);
    return at >= data && at + bytes <= data + self.bytes ? at : 0u;
}

// As the game's moby_set_state.
void start_state(std::uint32_t moby, int next, int behavior) {
    write<std::uint8_t>(moby + kMobyStateBefore, read<std::uint8_t>(moby + kMobyState));
    write<std::uint8_t>(moby + kMobyState, static_cast<std::uint8_t>(next));
    write<std::uint8_t>(moby + kMobyBehavior, static_cast<std::uint8_t>(behavior));
    write<std::uint16_t>(moby + kMobyStateTime, 0);
    write<std::uint8_t>(
        moby + kMobyStateBits,
        static_cast<std::uint8_t>(read<std::uint8_t>(moby + kMobyStateBits) & ~kStateStarted)
    );
}

// Takes what ties it to its ground out of its data, and ends its waiting. After it is moved and shown.
void free_it(const Reserve& reserve, const Place& to) {
    const Freed& how = *reserve.freed;
    const std::uint32_t moby = reserve.pieces[0].moby;
    const auto data = read<std::uint32_t>(moby + kMobyPvars);

    for (const std::uint32_t off : how.none) {
        if (off != 0) {
            write<std::int32_t>(data + off, -1);
        }
    }

    for (const std::uint32_t off : how.zero) {
        if (off != 0) {
            write<std::int32_t>(data + off, 0);
        }
    }

    // Where it may walk, and where a hit may throw it.
    for (const auto& [block, path] : {std::pair{kDataMove, kMovePath}, std::pair{kDataReact, kReactPath}}) {
        if (const std::uint32_t at = block_of(reserve.pieces[0], block, path + 4u)) {
            write<std::int32_t>(at + path, -1);
        }
    }

    if (how.ground != 0) {
        write<float>(data + how.ground, to.z);
    }

    if (how.chase != 0) {
        write<std::int32_t>(data + how.chase, kChase);
    }

    if (how.alarm != 0) {
        write<std::uint8_t>(data + how.alarm, static_cast<std::uint8_t>(kAlarm));
    }

    if (how.bold != 0) {
        write<std::int32_t>(data + how.bold, 1);
    }

    for (const std::uint32_t off : how.homes) {
        if (off != 0) {
            put_place(data + off, to);
        }
    }

    // Also when it is no number.
    for (const std::uint32_t off : how.sight) {
        if (off != 0 && !(read<float>(data + off) >= kSight)) {
            write<float>(data + off, kSight);
        }
    }

    const Wake up = wake_of(reserve);

    if (!up.now) {
        return;
    }

    start_state(moby, up.state, up.behavior);
    // One that waited was not to be seen or touched.
    write<std::uint16_t>(
        moby + kMobyFlags,
        static_cast<std::uint16_t>(read<std::uint16_t>(moby + kMobyFlags) & ~kFlagsWaiting)
    );
    const auto info = read<std::uint32_t>(moby + kMobyClassInfo);

    if (read<std::uint32_t>(moby + kMobyCollision) == 0 && in_ram(info, kClassCollision + 4u)) {
        write<std::uint32_t>(moby + kMobyCollision, read<std::uint32_t>(info + kClassCollision));
    }

    // As its own code does when it is called.
    for (const Reserve::Piece& piece : reserve.pieces) {
        if (up.show) {
            write<std::uint16_t>(
                piece.moby + kMobyFlags,
                static_cast<std::uint16_t>(
                    (read<std::uint16_t>(piece.moby + kMobyFlags) & ~(kFlagHidden | kFlagNoAnim)) | kFlagIsTarget
                )
            );
        }
    }
}

// A hit that throws an enemy kills it below a height that its kind sets as it starts, 1 under its own
// ground: one sent lower down died of its first hit. As much lower now as it stands lower, and some for its moves.
void lower_floor(const Reserve::Piece& self, float down) {
    const std::uint32_t at = block_of(self, kDataReact, kReactLowest + 4u);

    if (at != 0 && std::isfinite(read<float>(at + kReactLowest)) && down > 0.0f) {
        write<float>(at + kReactLowest, read<float>(at + kReactLowest) - down);
    }
}

int release(const Reserve& reserve, const Place& to, const Place& hero) {
    const int homes = move_reserve(reserve, to);
    lower_floor(reserve.pieces[0], std::max(reserve.at.z, reserve.home.z) - to.z + kLevelWith + 1.0f);
    write<float>(
        reserve.pieces[0].moby + kMobyYaw, std::atan2(hero.y - to.y, hero.x - to.x)
    );

    for (const Reserve::Piece& piece : reserve.pieces) {
        write<std::uint16_t>(piece.moby + kMobyFlags, piece.flags);
        write<std::uint32_t>(piece.moby + kMobyCollision, piece.collision);
        drop_lent(piece.moby, piece.bytes);
        fresh_pose(piece.moby, &piece == &reserve.pieces[0] && reserve.freed != nullptr ? reserve.freed->runs : -1);
    }

    if (reserve.freed != nullptr) {
        free_it(reserve, to);
    }

    for (const Reserve::Piece& piece : reserve.pieces) {
        settle(piece.moby);
    }

    return homes;
}

// Chance, 0 to 1: evenly spread, so that nothing comes in a row for long.
double roll() {
    state().chance = std::fmod(state().chance + 0.6180339887, 1.0);
    return state().chance;
}

// Reads its health. True when a hit took some.
bool read_health(State::OneSpecial& one) {
    const auto now = one.block != 0 ? read<float>(one.block + kBlockHealth) : 0.0f;

    if (!std::isfinite(now) || now > 1e6f) {
        one.block = 0;
        return false;
    }

    const double before = one.health;
    one.health = std::max(0.0, static_cast<double>(now));
    one.full = std::max(one.full, one.health);
    return one.health < before;
}

// What it lost to something other than the hits it read is held to the same limits: the rest is given
// back, while it lives.
void hold_health(State::OneSpecial& one, double before) {
    const double extra = before - one.health - (one.let_through - one.counted);

    if (extra < 0.01) {
        return;
    }

    one.unseen += extra;

    if (one.health <= 0.0 || one.full <= 0.0) {
        return;
    }

    const double share =
        extra / (one.full * kSpecialKinds[one.kind].health * state().values.enemy_health);
    one.health += extra - std::min(extra, one.stamina.take(share) * one.full);
    write<float>(one.block + kBlockHealth, static_cast<float>(one.health));
}

// The health bar: of the special enemy hit last, or the nearest.
void update_bar() {
    HealthBar& bar = state().bar;
    const std::uint32_t moby = hero_moby();
    State::OneSpecial* hit = nullptr;
    State::OneSpecial* nearest = nullptr;
    State::OneSpecial* kept = nullptr;
    float least = kBarNear;

    if (in_ram(moby, kMobyBytes)) {
        const Place hero = place_of(moby);

        for (State::OneSpecial& one : state().specials) {
            const float away = flat_distance(place_of(one.moby), hero);

            const double before = one.health;

            if (read_health(one)) {
                hit = &one;
                hold_health(one, before);
            }

            one.counted = one.let_through;
            one.ticks += one.health < one.full;
            one.stamina.step(
                1.0 / state().disc->ticks_per_second,
                one.full > 0.0 ? std::max(0.0, before - one.health) / one.full : 0.0,
                kSpecialKinds[one.kind].seconds
            );

            if (one.moby == state().barred && away < kBarFar) {
                kept = &one;
            }

            if (away < least) {
                least = away;
                nearest = &one;
            }
        }
    }

    // A hit ends the announcement, which has the name too.
    if (hit != nullptr && state().shown_special >= 0) {
        state().incoming_ticks = std::min(state().incoming_ticks, ticks(kFadeSeconds));
    }

    State::OneSpecial* one = hit != nullptr ? hit : kept != nullptr ? kept : nearest;
    const bool announced = state().incoming_ticks > ticks(kFadeSeconds) && state().shown_special >= 0;

    if (one != nullptr && one != kept && (hit != nullptr || (!announced && !bar.on()))) {
        const SpecialKind& special = kSpecialKinds[one->kind];
        state().barred = one->moby;
        bar.open(special.name, special.colour, one->full > 0.0, 1.0);
        kept = one;
    }

    if (kept != nullptr && bar.on()) {
        const double share = kept->full > 0.0 ? kept->health / kept->full : 1.0;
        bar.known = kept->full > 0.0;

        if (kept == hit) {
            bar.hit(share);
        } else {
            bar.share = share;
        }
    } else if (bar.on()) {
        bar.leave();
        state().barred = 0;
    }

    bar.step(1.0 / state().disc->ticks_per_second);
}

// Makes a released enemy a special one: its size, bolts, hits and look. Its health is in get_hit.
void make_special(const Reserve& reserve, int kind) {
    const SpecialKind& special = kSpecialKinds[kind];
    const Reserve::Piece& self = reserve.pieces[0];

    for (const Reserve::Piece& piece : reserve.pieces) {
        write<float>(
            piece.moby + kMobyScale,
            read<float>(piece.moby + kMobyScale) * static_cast<float>(special.size)
        );
        state().mod->moby_material(
            piece.moby, OPENRAC_MOBY_MATERIAL_ENERGY_AT(8), special.colour
        );
        state().painted.push_back(piece.moby);
    }

    write<std::int16_t>(
        self.moby + kMobyBolts,
        static_cast<std::int16_t>(
            std::min(30000, read<std::int16_t>(self.moby + kMobyBolts) * special.bolts)
        )
    );

    // What its hits take, where its data has it in the usual block.
    const auto data = read<std::uint32_t>(self.moby + kMobyPvars);
    std::uint32_t found = 0;

    if ((self.flags & kFlagHasBlocks) != 0 && in_ram(data, self.bytes) && self.bytes >= 4u) {
        const auto block = read<std::uint32_t>(data);

        if (block >= data && block + kBlockDamage + kBlockDamages <= data + self.bytes) {
            found = block;

            for (std::uint32_t i = 0; i < kBlockDamages; ++i) {
                const std::uint32_t at = block + kBlockDamage + i;
                write<std::uint8_t>(
                    at, static_cast<std::uint8_t>(std::min(
                            255.0, std::ceil(read<std::uint8_t>(at) * special.damage)
                        ))
                );
            }
        }
    }

    state().specials.push_back({self.moby, self.oclass, kind, found});
    state().specials.back().charge = Charge(kind == kBerserker ? kDash : kind == kCourier ? kFlee : kCharge);
    state().specials.back().react = block_of(self, kDataReact, kReactNoSmall + 1u);
    read_health(state().specials.back());
}

// A copy made for the waves.
struct Copy {
    int slot;
    std::uint32_t original;
    Place home;  // Its original's place.
};

// Whether a copy of the enemy in `slot` can be held: not one that waits for the level to wake it,
// nor one that shares a part.
bool can_hold(int slot, const Parts& parts) {
    const std::uint32_t moby = moby_at(slot);
    std::vector<int> slots;
    return in_ram(moby, kMobyBytes)
           && set_up(moby_class(moby), read<std::uint8_t>(moby + kMobyState), read<std::uint8_t>(moby + kMobyBehavior))
           && (read<std::uint16_t>(moby + kMobyFlags) & kFlagNoUpdate) == 0 && parts.of(slot, slots);
}

// Moves an enemy and its parts for as long as this lives. Tabora, Dobbo and Todano have up to three parts with the
// ground of one loaded, and where there is no ground OpenRAC makes no copy: as he started in Tabora's second part
// all 120 tries failed (0.22.0). So such an enemy is copied as if it stood where there is some.
class Borrowed {
public:
    Borrowed(const std::vector<int>& slots, const Place& to) {
        const Place from = place_of(moby_at(slots.front()));
        const float moved[3] = {to.x - from.x, to.y - from.y, to.z - from.z};

        for (const int slot : slots) {
            One& one = m_all.emplace_back();
            one.moby = moby_at(slot);

            for (std::uint32_t i = 0; i < 3u; ++i) {
                one.sphere[i] = read<float>(one.moby + kMobySphere + 4u * i);
                one.place[i] = read<float>(one.moby + kMobyPosition + 4u * i);
                write<float>(one.moby + kMobySphere + 4u * i, one.sphere[i] + moved[i] * kSphereUnits);
                write<float>(one.moby + kMobyPosition + 4u * i, one.place[i] + moved[i]);
            }
        }
    }

    ~Borrowed() {
        for (const One& one : m_all) {
            for (std::uint32_t i = 0; i < 3u; ++i) {
                write<float>(one.moby + kMobySphere + 4u * i, one.sphere[i]);
                write<float>(one.moby + kMobyPosition + 4u * i, one.place[i]);
            }
        }
    }

    Borrowed(const Borrowed&) = delete;
    Borrowed& operator=(const Borrowed&) = delete;

private:
    struct One {
        std::uint32_t moby;
        float sphere[3];
        float place[3];
    };

    std::vector<One> m_all;
};

// What keeps an enemy to its own ground, by its class and the numbers in its data.
int ground_keeper(const Reserve::Piece& self) {
    const auto data = read<std::uint32_t>(self.moby + kMobyPvars);
    const bool known = in_ram(data, self.bytes);
    int path = -1;

    // The path that its movement stays in, where its data has the usual blocks.
    if (known && (self.flags & kFlagHasBlocks) != 0 && self.bytes >= kDataMove + 4u) {
        const auto move = read<std::uint32_t>(data + kDataMove);

        if (move >= data && move + kMovePath + 4u <= data + self.bytes) {
            path = read<std::int32_t>(move + kMovePath);
        }
    }

    return kept_by(self.oclass, path, [&](std::uint32_t off) {
        return known && off + 4u <= self.bytes ? read<std::int32_t>(data + off) : 0;
    });
}

// Holds the copies for the waves.
void keep_reserves(const std::vector<Copy>& copies) {
    if (copies.empty()) {
        return;
    }

    std::map<std::uint32_t, std::uint32_t> originals;

    for (const Copy& copy : copies) {
        originals[moby_at(copy.slot)] = copy.original;
    }

    const Parts parts(state().mod->moby_list(), originals);

    for (const Copy& copy : copies) {
        std::vector<int> slots{copy.slot};

        // Its original could be held and it can't: gone, not one more enemy that no one asked for.
        if (!can_hold(copy.slot, parts) || !parts.of(copy.slot, slots)) {
            state().mod->api().moby_kill(state().mod->handle(), copy.slot);
            state().mod->warn(
                "a copy for the waves could not be held: class "
                + std::to_string(moby_class(copy.original))
            );
            continue;
        }

        Reserve reserve;
        reserve.home = copy.home;
        reserve.original = copy.original;
        reserve.at = place_of(moby_at(copy.slot));

        for (const int part : slots) {
            const std::uint32_t at = moby_at(part);
            reserve.pieces.push_back(
                {at, moby_class(at), parts.bytes(at),
                 // It comes to where he is, which is loaded, wherever its original stands.
                 static_cast<std::uint16_t>(read<std::uint16_t>(at + kMobyFlags) & ~kFlagOtherPart),
                 read<std::uint32_t>(at + kMobyCollision)}
            );
        }

        for (const Reserve::Piece& piece : reserve.pieces) {
            hold(piece);
            const std::uint32_t x = piece.moby + kMobyPosition;
            write<float>(x, read<float>(x) + kParked);
        }

        reserve.kept_by = ground_keeper(reserve.pieces[0]);
        reserve.freed = freed_of(reserve.pieces[0]);
        reserve.bound = reserve.kept_by != kFree && reserve.freed == nullptr
                        && !state().far_tallies.roams(reserve.pieces[0].oclass);
        state().reserves.push_back(std::move(reserve));
    }
}

std::uint32_t health_block(std::uint32_t moby, std::uint32_t bytes);

// Keeps the game from giving out again, for as long as this lives, a place in its pool that had a copy. OpenRAC knows a
// copy by its place: in an earlier one's the death of a new one would not count, or count as its original's
// (enemy_copies.c, copy_index).
class Withdrawn {
public:
    Withdrawn() {
        for (const int slot : state().used) {
            const std::uint32_t moby = moby_at(slot);

            if (in_ram(moby, kMobyBytes) && read<std::uint8_t>(moby + kMobyState) >= kStateGone) {
                m_all.emplace_back(moby + kMobyFreeUntil, read<std::int32_t>(moby + kMobyFreeUntil));
                write<std::int32_t>(m_all.back().first, INT32_MAX);
            }
        }
    }

    ~Withdrawn() {
        for (const auto& [at, was] : m_all) {
            write<std::int32_t>(at, was);
        }
    }

    Withdrawn(const Withdrawn&) = delete;
    Withdrawn& operator=(const Withdrawn&) = delete;

private:
    std::vector<std::pair<std::uint32_t, std::int32_t>> m_all;
};

// Whether an enemy of the level can be copied just now: alive, unhurt, and in no fight. A copy is as its original is.
bool at_rest(const State::Source& source) {
    const std::uint32_t moby = moby_at(source.slot);

    if (!in_ram(moby, kMobyBytes) || !still_there(moby, source.oclass)
        || state().tallies.given_up(source.oclass)) {
        return false;
    }

    for (const Watched& one : state().watched) {
        if (one.moby == moby && one.oclass == source.oclass && one.fights) {
            return false;
        }
    }

    const std::uint32_t block = health_block(moby, kPvarsMost);

    if (block != 0) {
        const float health = read<float>(block + kBlockHealth);
        return health > 0.0f && health >= static_cast<float>(read<std::int16_t>(block + kBlockHealthMost));
    }

    return true;
}

// Copies more enemies for the waves from those of the level that are left. OpenRAC has room for so many in a level, and
// says no after that.
void top_up(const Place& hero) {
    const auto since = std::chrono::steady_clock::now();
    const openrac_api& api = state().mod->api();
    openrac_mod* handle = state().mod->handle();
    auto& sources = state().sources;
    const int missing = std::min(kTopUp, kReservesMost - static_cast<int>(state().reserves.size()));
    state().top_up_ticks = ticks(kTopUpSeconds);

    if (sources.empty() || missing <= 0 || !pool_has_room()
        || std::none_of(sources.begin(), sources.end(), at_rest)) {
        return;
    }

    const std::vector<openrac_moby> mobys = state().mod->moby_list();
    const Parts parts(mobys);
    std::vector<Copy> copies;

    {
        const Withdrawn places;

        for (std::size_t i = 0; i < sources.size() && static_cast<int>(copies.size()) < missing
                                && state().top_up_failed < kTopUpTries;
             ++i) {
            const State::Source& source = sources[state().source++ % sources.size()];
            std::vector<int> slots{source.slot};

            // OpenRAC's answer may be from as the level was loaded.
            if (!at_rest(source) || !can_hold(source.slot, parts) || !parts.of(source.slot, slots)
                || api.moby_copy_check(handle, source.slot) != OPENRAC_COPY_OK) {
                continue;
            }

            int copy = api.moby_copy(handle, source.slot, static_cast<int>(copies.size()));

            if (copy < 0) {
                const Borrowed there(slots, hero);
                copy = api.moby_copy(handle, source.slot, static_cast<int>(copies.size()));
            }

            if (copy >= 0) {
                copies.push_back({copy, moby_at(source.slot), source.home});
                state().top_up_failed = 0;
            } else if (++state().top_up_failed == kTopUpTries) {
                state().mod->info("top-up: OpenRAC makes no more copies in this level");
            }
        }
    }

    if (copies.empty()) {
        return;
    }

    std::vector<bool> before;

    for (const openrac_moby& moby : mobys) {
        if ((moby.flags & OPENRAC_MOBY_DEAD) == 0 && moby.slot >= 0) {
            before.resize(std::max(before.size(), static_cast<std::size_t>(moby.slot) + 1u));
            before[static_cast<std::size_t>(moby.slot)] = true;
        }
    }

    for (const openrac_moby& moby : state().mod->moby_list()) {
        const auto slot = static_cast<std::size_t>(moby.slot);

        if (moby.key < 0 && (moby.flags & OPENRAC_MOBY_DEAD) == 0 && in_ram(moby_at(moby.slot), kMobyBytes)
            && (slot >= before.size() || !before[slot])) {
            end_blend(moby_at(moby.slot));
            write<std::uint32_t>(moby_at(moby.slot) + kMobyLayers, 0);
            state().used.push_back(moby.slot);
        }
    }

    keep_reserves(copies);

    for (const Copy& copy : copies) {
        if (still_there(moby_at(copy.slot), moby_class(copy.original))) {
            watch(moby_at(copy.slot));
        }
    }

    const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
    state().top_up_worst = std::max(state().top_up_worst, took);
    char text[160];
    std::snprintf(
        text, sizeof text, "top-up: %d copied for the waves from living enemies, %d held now (%.2f ms, the slowest %.2f)",
        static_cast<int>(copies.size()), static_cast<int>(state().reserves.size()), took, state().top_up_worst
    );
    state().mod->info(text);
}

// Tells the director how many enemies there are for each of the level's own.
void count_crowd() {
    state().director.set_crowd(
        state().own_enemies > 0 ? static_cast<double>(state().enemies_now) / state().own_enemies : 1.0
    );
}

// The held enemies by kind, and what keeps the first of each to its ground.
void tell_kinds() {
    struct Kind {
        int count;
        int kept_by;  // Of the first one.
        bool freed;
    };

    std::map<int, Kind> kinds;  // By class.

    for (const Reserve& reserve : state().reserves) {
        const Kind fresh{0, reserve.kept_by, reserve.freed != nullptr};
        ++kinds.try_emplace(reserve.pieces[0].oclass, fresh).first->second.count;
    }

    for (const auto& [oclass, kind] : kinds) {
        char by[32];
        std::snprintf(by, sizeof by, "the number at 0x%X", static_cast<unsigned>(kind.kept_by));
        state().mod->info(
            "held: " + std::to_string(kind.count) + " of class " + std::to_string(oclass) + ", "
            + (kind.kept_by == kFree     ? "free to roam"
               : kind.kept_by == kByPath ? "kept to their ground by a path"
               : kind.kept_by == kByKind ? "kept to their ground by their kind"
                                        : std::string("kept to their ground by ") + by)
            + (kind.freed && kind.kept_by != kFree ? ", and let go of it when they come" : "")
        );
    }
}

// What the waves and the drops need of OpenRAC and the game, told as a level loads when it is missing.
void check_calls() {
    const openrac_api& api = state().mod->api();

    if (api.collision_triangles == nullptr) {
        state().mod->warn("no collision_triangles: no waves and no drops");
    }

    for (const char* name : {state().disc->place_moby, state().disc->spawn_ammo,
                             state().disc->make_moby}) {
        if (api.function(name) == nullptr) {
            state().mod->warn(std::string("the game's function ") + name + " was not found");
        }
    }
}

// How the trail of this level stands: points, links, and why it is not more.
void tell_trail() {
    auto& s = state();
    std::string states;

    for (int n = 0; n < 4; ++n) {
        const auto most = std::max_element(s.off_foot.begin(), s.off_foot.end());

        if (*most < ticks(0.5)) {
            break;
        }

        char one[40];
        std::snprintf(one, sizeof one, "%s0x%02X %.0f s", n > 0 ? ", " : "", static_cast<unsigned>(most - s.off_foot.begin()),
                      *most / static_cast<double>(s.disc->ticks_per_second));
        states += one;
        *most = 0;
    }

    char text[300];
    std::snprintf(
        text, sizeof text, "nav: trail of %d points, %d links in level %d (%d breaks; on foot %.0f s, %.0f s of it not on the "
        "level's floor; the slowest tick %.2f ms, and %.2f to lead enemies; most in other states: %s)",
        s.trails.points(), s.trails.links(), s.trail_level, s.trail_breaks,
        s.on_trail / static_cast<double>(s.disc->ticks_per_second),
        s.off_floor / static_cast<double>(s.disc->ticks_per_second), s.trail_worst, s.lead_worst, states.empty() ? "none" : states.c_str()
    );
    s.mod->info(text);
    s.off_foot = {};
    s.on_trail = s.off_floor = s.trail_breaks = 0;
    s.trail_told = s.trails.points();
    s.trail_worst = s.lead_worst = 0.0;
    s.trail_ticks = ticks(kTrailSeconds);
}

// The file of this level's trail, in the mod's own folder; empty without one.
std::filesystem::path trail_file() {
    const std::string folder = state().mod->data_dir();
    return folder.empty() ? std::filesystem::path{}
                          : std::filesystem::u8path(folder)
                                / ("trail-" + std::string(state().disc->version) + "-" + std::to_string(state().trail_level) + ".bin");
}

int disc_number() { return static_cast<int>(state().disc - std::begin(kDiscs)); }

// Keeps the trail for the next visit, if it changed: as play stops, and as another level loads. Nothing that goes
// wrong here matters to the game.
void keep_trail() {
    auto& s = state();

    if (!s.trail_read || !s.trails.changed() || s.trails.points() < 2) {
        return;
    }

    const auto file = trail_file();

    if (file.empty()) {
        return;
    }

    s.trails.kept();  // Not again at once if it fails.
    auto part = file;
    part += ".new";
    const auto bytes = s.trails.encode(disc_number(), s.trail_level);
    bool good = false;

    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.close();
        good = !out.fail();
    }

    std::error_code wrong;

    if (good) {
        std::filesystem::rename(part, file, wrong);
    }

    if ((!good || wrong) && !s.trail_warned) {
        s.trail_warned = true;
        s.mod->warn("nav: the trail can't be kept in the mod's folder: it lasts until the game closes");
    }
}

// The trail of this level from the last visit, if there is one.
void read_trail() {
    auto& s = state();
    s.trail_read = true;
    const auto file = trail_file();
    std::error_code wrong;

    if (file.empty() || !std::filesystem::is_regular_file(file, wrong)) {
        return;
    }

    std::vector<std::uint8_t> bytes(Trails::kHead + Trails::kEach * kTrailMost + 1);  // One more than any good one.
    std::ifstream in(file, std::ios::binary);
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    const auto got = static_cast<std::size_t>(std::max<std::streamsize>(0, in.gcount()));

    if (!s.trails.decode(bytes.data(), got, disc_number(), s.trail_level)) {
        s.mod->warn("nav: the trail kept of level " + std::to_string(s.trail_level) + " is no good, and begins anew");
        return;
    }

    s.trail_told = s.trails.points();
    s.mod->info(
        "nav: trail of level " + std::to_string(s.trail_level) + " from the last visit: " + std::to_string(s.trails.points())
        + " points, " + std::to_string(s.trails.links()) + " links"
    );
}

// A level loads, or he starts again in the same one: that keeps its trail.
void begin_trail(int level) {
    auto& s = state();

    if (s.trail_level >= 0 && s.trails.points() != s.trail_told) {
        tell_trail();
    }

    keep_trail();

    if (level != s.trail_level) {
        s.trails.clear();
        s.trail_read = false;
        s.trail_level = level;
        s.trail_told = 0;
        s.trail_worst = 0.0;
        s.off_foot = {};
        s.on_trail = s.off_floor = s.trail_breaks = 0;
    }

    s.trails.part();
    s.trail_ticks = ticks(kTrailSeconds);
}

void set_enemy_count(int level) {
    const openrac_api& api = state().mod->api();
    openrac_mod* handle = state().mod->handle();
    const Values& values = state().values;

    state().hits_told = 0;
    state().lone.clear();
    state().reserves.clear();
    state().sources.clear();
    state().source = 0;
    state().top_up_ticks = state().top_up_failed = 0;
    state().top_up_worst = 0.0;
    state().used.clear();
    state().sent.clear();
    state().pacer.reset();
    state().sending = false;
    state().told_none = false;
    state().asked_wave = false;
    state().incoming_ticks = 0;
    state().specials.clear();

    // As he starts again after a death OpenRAC keeps a moby's look, and the next enemy in its place wore it: an
    // ordinary one in a special's colour (0.21.0 on Tabora).
    for (const std::uint32_t moby : state().painted) {
        state().mod->moby_material(moby, OPENRAC_MOBY_MATERIAL_NONE, 0xFFFFFFu);
    }

    state().painted.clear();
    state().map = -1;
    state().mapping = false;
    state().map_wait = 0;
    state().map_told = 0.0;
    state().back_ticks = state().back_wait = state().back_hold = 0;
    state().route_wanted = state().routes_told = 0;
    state().him_map = state().him_point = state().side_map = -1;
    state().sider = 0;
    state().side_wait = 0;
    begin_trail(level);
    state().bar = HealthBar{};
    state().barred = 0;
    state().next_special = -1;
    state().special_due = false;
    state().dead_now = {};
    state().own_enemies = state().enemies_now = 0;
    count_crowd();
    state().watched.clear();
    state().watched.reserve(kWatched);
    state().look_ticks = 0;
    state().engaged = 0;

    if (!state().waves && !state().director.settings().enemy_count) {
        return;
    }

    struct Enemy {
        int slot;
        int most;  // Copies, 0 for an enemy that may only be left out.
        int held;  // The same with those held back for the waves, which do nothing until they come.
        int group;
        Place home;
    };

    std::vector<Enemy> enemies;
    std::vector<openrac_moby> placed;  // Every enemy, as the level put it.
    std::vector<int> fixed;            // The slots of those that stay as many as they are.
    int untested = 0;
    int scripted = 0;
    int special = 0;

    // Every enemy the level placed, by what OpenRAC says of it.
    const std::vector<openrac_moby> mobys = state().mod->moby_list();

    for (const openrac_moby& moby : mobys) {
        if (moby.key < 0 || (moby.flags & OPENRAC_MOBY_DEAD) != 0) {
            continue;
        }

        if (is_enemy(moby_at(moby.slot))) {
            placed.push_back(moby);
        }

        const int verdict = api.moby_copy_check(handle, moby.slot);

        // Needed by a script, a door, a wave or an arena; or a boss, a turret or a spawner.
        if (verdict == OPENRAC_COPY_SCRIPTED) {
            ++scripted;

            // Only the level's ordinary enemies: never an arena's or an unknown one.
            if (spawn_entry(level, moby.oclass) != nullptr) {
                fixed.push_back(moby.slot);
            }
        } else if (verdict == OPENRAC_COPY_LISTED || verdict == OPENRAC_COPY_NO_ROOM) {
            ++special;
        }

        if (verdict != OPENRAC_COPY_OK) {
            continue;
        }

        const SpawnEntry* entry = spawn_entry(level, moby.oclass);

        if (entry == nullptr) {
            ++untested;

            if (!state().all_enemies) {
                continue;
            }
        }

        const int most = entry != nullptr ? entry->most : no_copy(level, moby.oclass) ? 0 : 1;
        const int held = most > 0 ? most + 1 : worth_a_try(moby.oclass, state().all_enemies) ? kReservesEach : 0;
        enemies.push_back({moby.slot, most, held, moby_group(moby.slot),
                           {moby.position[0], moby.position[1], moby.position[2]}});
    }

    int made = 0;
    int left_out = 0;
    Accumulator share;
    std::vector<int> got(enemies.size(), 0);  // Copies of each so far,
    std::vector<int> kept(enemies.size(), 0); // and those of them for the waves.

    // Copies for the waves, each enemy's first before anyone's second. Some are made before the extras,
    // which would leave no room for any in a full level.
    std::vector<Copy> copies;
    std::vector<bool> holds;
    int refused = 0;
    std::vector<Place> grounds;  // Where there may be ground, when an original has none under it: where he is,
    std::size_t ground = 0;      // and his part's enemies. The one that worked last,
    int borrowed = 0;            // and the copies made so.
    int tries = kBorrowTries;
    int unheld = 0;
    int asleep = 0;
    int unfit = 0;
    const auto find_reserves = [&] {
        if (!state().waves || in_space()) {
            return;
        }

        const Parts parts(mobys);

        for (const Enemy& enemy : enemies) {
            const int oclass = moby_class(moby_at(enemy.slot));
            const bool fits = enemy.held > 0 && may_be_sent(oclass, state().all_enemies)
                              && !state().tallies.given_up(oclass);
            holds.push_back(fits && can_hold(enemy.slot, parts));

            // Also one that is not awake yet: it may be later.
            if (fits) {
                state().sources.push_back({enemy.slot, oclass, enemy.home});
            }

            unfit += !fits;
            unheld += fits && !holds.back();
            asleep += fits && !holds.back()
                      && ((read<std::uint16_t>(moby_at(enemy.slot) + kMobyFlags) & kFlagNoUpdate) != 0
                          || read<std::uint8_t>(moby_at(enemy.slot) + kMobyState) == 0);
        }

    };
    const auto copy_elsewhere = [&](const Enemy& enemy, int index) {
        if (grounds.empty()) {
            if (const std::uint32_t him = hero_moby(); in_ram(him, kMobyBytes)) {
                grounds.push_back(place_of(him));
            }

            for (const openrac_moby& moby : placed) {
                if ((read<std::uint16_t>(moby_at(moby.slot) + kMobyFlags) & kFlagOtherPart) == 0) {
                    grounds.push_back({moby.position[0], moby.position[1], moby.position[2]});
                }
            }
        }

        std::vector<int> slots;

        if (!Parts(mobys).of(enemy.slot, slots)) {
            return OPENRAC_HOOK_UNKNOWN;
        }

        slots.insert(slots.begin(), enemy.slot);

        // From the one that worked last. A few each: some kinds OpenRAC copies nowhere.
        for (std::size_t i = 0; i < std::min(grounds.size(), kBorrowEach) && tries > 0; ++i) {
            const std::size_t which = (ground + i) % grounds.size();
            const Borrowed there(slots, grounds[which]);
            const int copy = api.moby_copy(handle, enemy.slot, index);

            if (copy >= 0) {
                ground = which;
                ++borrowed;
                return copy;
            }

            --tries;
        }

        return OPENRAC_HOOK_UNKNOWN;
    };
    // Up to `most` of them in all, spread over the level.
    const auto make_reserves = [&](int most) {
        const auto wanted = static_cast<std::size_t>(std::count(holds.begin(), holds.end(), true));
        const std::size_t apart = std::max<std::size_t>(1, wanted / static_cast<std::size_t>(most));

        for (std::size_t pass = 0; pass < apart * kReservesEach; ++pass) {
            std::size_t place = 0;

            for (std::size_t i = 0; i < holds.size() && pool_has_room()
                                    && copies.size() < static_cast<std::size_t>(most);
                 ++i) {
                if (!holds[i] || place++ % apart != pass % apart || got[i] >= enemies[i].held
                    || kept[i] > static_cast<int>(pass / apart)) {
                    continue;
                }

                int copy = api.moby_copy(handle, enemies[i].slot, got[i]);

                if (copy < 0) {
                    copy = copy_elsewhere(enemies[i], got[i]);
                }

                if (copy >= 0) {
                    copies.push_back({copy, moby_at(enemies[i].slot), enemies[i].home});
                    ++got[i];
                    ++kept[i];
                } else {
                    ++refused;
                }
            }
        }
    };

    find_reserves();

    // The easy way all are made first, while every original is there.
    make_reserves(values.fewer_enemies > 0.0 ? kReservesMost : kReservesFirst);

    if (values.fewer_enemies > 0.0) {
        std::array<int, 256> gone{};
        const Parts all_parts(mobys);

        for (const Enemy& enemy : enemies) {
            if (share.take(values.fewer_enemies) == 0) {
                continue;
            }

            // A squad always keeps someone.
            const bool last = enemy.group != kNoGroup
                              && std::count_if(
                                     enemies.begin(), enemies.end(),
                                     [&](const Enemy& other) { return other.group == enemy.group; }
                                 ) - gone[static_cast<std::size_t>(enemy.group)] <= 1;

            std::vector<int> parts;

            // Its gun goes with it, or it would hang in the air.
            if (!last && all_parts.of(enemy.slot, parts)
                && api.moby_kill(handle, enemy.slot) == OPENRAC_HOOK_OK) {
                for (const int part : parts) {
                    api.moby_kill(handle, part);
                }

                ++gone[static_cast<std::size_t>(enemy.group)];
                ++left_out;
            }
        }
    } else if (values.extra_enemies > 0.0) {
        std::vector<int> wanted;
        int rounds = 0;

        for (const Enemy& enemy : enemies) {
            wanted.push_back(std::min(enemy.most, share.take(values.extra_enemies)));
            rounds = std::max(rounds, wanted.back());
        }

        // Everyone's first copy before anyone's second, while there is room.
        for (int index = 0; index < rounds; ++index) {
            for (std::size_t i = 0; i < enemies.size() && pool_has_room(); ++i) {
                if (index < wanted[i] && got[i] < enemies[i].held
                    && api.moby_copy(handle, enemies[i].slot, got[i]) >= 0) {
                    ++made;
                    ++got[i];
                }
            }
        }

        // Allowed, but with no clear spot beside it (in water, on a ledge).
        for (std::size_t i = 0; i < enemies.size(); ++i) {
            if (wanted[i] > 0 && got[i] == kept[i]) {
                fixed.push_back(enemies[i].slot);
            }
        }
    }

    if (values.fewer_enemies <= 0.0) {
        make_reserves(kReservesMost);

        // Few kinds can be copied in some levels: on Todano 17 were held, and after two waves nobody was left (0.24.0).
        // Those that worked are copied again until there are as many as elsewhere.
        for (int each = kReservesEach; each < kReservesEachMost; ++each) {
            for (std::size_t i = 0; i < holds.size() && pool_has_room()
                                    && copies.size() < static_cast<std::size_t>(kReservesMost);
                 ++i) {
                if (!holds[i] || kept[i] == 0 || kept[i] > each) {
                    continue;
                }

                int copy = api.moby_copy(handle, enemies[i].slot, got[i]);

                if (copy < 0) {
                    copy = copy_elsewhere(enemies[i], got[i]);
                }

                if (copy >= 0) {
                    copies.push_back({copy, moby_at(enemies[i].slot), enemies[i].home});
                    ++got[i];
                    ++kept[i];
                }
            }
        }
    }

    // Every copy, and what was copied with it.
    std::vector<int> before;

    for (const openrac_moby& moby : mobys) {
        if ((moby.flags & OPENRAC_MOBY_DEAD) == 0) {
            before.push_back(moby.slot);
        }
    }

    std::sort(before.begin(), before.end());

    for (const openrac_moby& moby : state().mod->moby_list()) {
        if (moby.key < 0 && (moby.flags & OPENRAC_MOBY_DEAD) == 0 && in_ram(moby_at(moby.slot), kMobyBytes)
            && !std::binary_search(before.begin(), before.end(), moby.slot)) {
            end_blend(moby_at(moby.slot));
            write<std::uint32_t>(moby_at(moby.slot) + kMobyLayers, 0);
            state().used.push_back(moby.slot);
        }
    }

    keep_reserves(copies);
    state().top_up_ticks = ticks(kTopUpSeconds);

    state().own_enemies = static_cast<int>(placed.size());
    state().enemies_now = state().own_enemies + made - left_out;
    count_crowd();

    // The copies too: those held back are far off until they come.
    if (state().waves && !in_space()) {
        for (const openrac_moby& moby : state().mod->moby_list()) {
            const std::uint32_t at = moby_at(moby.slot);

            if ((moby.flags & OPENRAC_MOBY_DEAD) == 0 && in_ram(at, kMobyBytes) && is_enemy(at)) {
                watch(at);
            }
        }
    }

    for (const openrac_moby& moby : placed) {
        const bool stays = std::find(fixed.begin(), fixed.end(), moby.slot) != fixed.end();

        if (stays && stands_alone(moby, placed)) {
            state().lone.push_back({moby_at(moby.slot), moby.oclass});
            const bool by_script =
                api.moby_copy_check(handle, moby.slot) == OPENRAC_COPY_SCRIPTED;
            char text[160];
            std::snprintf(
                text, sizeof text, "lone enemy made tougher: class %d at %.0f %.0f %.0f (%s)",
                moby.oclass, moby.position[0], moby.position[1], moby.position[2],
                by_script ? "scripted" : "no room for a copy"
            );
            state().mod->info(text);
        }
    }

    state().mod->info(
        "level " + std::to_string(level) + ": " + std::to_string(enemies.size())
        + " enemies can change (" + std::to_string(made) + " added, " + std::to_string(left_out)
        + " left out); " + std::to_string(untested) + " untested"
        + (state().all_enemies ? " included" : " left alone") + ", " + std::to_string(scripted)
        + " scripted, " + std::to_string(special) + " bosses and special, "
        + std::to_string(state().lone.size()) + " alone and tougher, "
        + std::to_string(state().reserves.size()) + " held back for waves ("
        + std::to_string(std::count_if(
            state().reserves.begin(), state().reserves.end(),
            [](const Reserve& reserve) { return reserve.bound; }
        ))
        + " keep to their own ground), " + std::to_string(unheld) + " can't be ("
        + std::to_string(asleep) + " not awake yet, the rest share a part), "
        + std::to_string(unfit) + " of kinds that aren't sent"
    );
    openrac_moby_pool pool{};
    pool.size = sizeof pool;

    if (borrowed > 0) {
        state().mod->info(
            "copies: " + std::to_string(borrowed) + " for the waves made where there is ground, their own has none loaded"
        );
    }

    if (refused > 0 || !pool_has_room()) {
        api.moby_pool_status(handle, &pool);
        state().mod->info(
            "copies: " + std::to_string(refused) + " for the waves refused by OpenRAC; "
            + std::to_string(pool.free) + " of the level's " + std::to_string(pool.capacity) + " spare places left"
        );
    }

    tell_kinds();
}

// ---- The arenas ----

// Finds the level's arena and its rounds, and what the game has in them.
void find_arena(int level) {
    state().arena = nullptr;
    state().rounds.clear();
    state().waiting = {};
    const Arena* arena = nullptr;

    for (const Arena& one : kArenas) {
        if (one.level == level) {
            arena = &one;
        }
    }

    if (arena == nullptr) {
        return;
    }

    const std::vector<openrac_moby> mobys = state().mod->moby_list();
    std::uint32_t controller = 0;

    for (const openrac_moby& moby : mobys) {
        if (moby.oclass == arena->controller && (moby.flags & OPENRAC_MOBY_DEAD) == 0) {
            controller = moby_at(moby.slot);
        }
    }

    const auto data = in_ram(controller, kMobyBytes) ? read<std::uint32_t>(controller + kMobyPvars) : 0u;

    if (!in_ram(data, arena->wave + 2u)) {
        state().mod->warn("the arena was not found: its rounds stay as they are");
        return;
    }

    // The table is somewhere else on each disc, and known by its challenges' numbers of rounds.
    const std::uint32_t about = state().mod->relocate_level(level, arena->table);
    std::uint32_t table = 0;

    for (std::uint32_t off = 0; table == 0 && off <= kTableSearch; off += 4u) {
        for (const std::uint32_t at : {about + off, about - off}) {
            bool all = in_ram(at, 4u * static_cast<std::uint32_t>(arena->challenges));

            for (int i = 0; all && i < arena->challenges; ++i) {
                const auto challenge = read<std::uint32_t>(at + 4u * static_cast<std::uint32_t>(i));
                all = in_ram(challenge, 0x18u) && read<std::int16_t>(challenge) == arena->rounds[i]
                      && in_ram(
                          read<std::uint32_t>(challenge + kChallengeRounds),
                          arena->round_bytes * static_cast<std::uint32_t>(arena->rounds[i])
                      );
            }

            if (all) {
                table = at;
                break;
            }
        }
    }

    if (table == 0) {
        state().mod->warn("the arena's rounds were not found: they stay as they are");
        return;
    }

    for (int i = 0; i < arena->challenges; ++i) {
        const auto challenge = read<std::uint32_t>(table + 4u * static_cast<std::uint32_t>(i));
        const auto rounds = read<std::uint32_t>(challenge + kChallengeRounds);

        for (int r = 0; r < arena->rounds[i]; ++r) {
            Round round;
            round.at = rounds + arena->round_bytes * static_cast<std::uint32_t>(r);
            round.left_alone = (arena->limited >> i & 1u) != 0
                               || (arena->cage != 0 && read<std::uint8_t>(round.at + arena->cage) != 0);

            for (int kind = 0; kind < arena->kinds; ++kind) {
                round.counts[static_cast<std::size_t>(kind)] =
                    read<std::int16_t>(round.at + 2u * static_cast<std::uint32_t>(kind));
            }

            state().rounds.push_back(round);
        }
    }

    const int group = read<std::int32_t>(data + arena->group);
    std::string text;

    for (int kind = 0; kind < arena->kinds; ++kind) {
        for (const openrac_moby& moby : mobys) {
            state().waiting[static_cast<std::size_t>(kind)] +=
                moby.oclass == arena->classes[kind] && (moby.flags & OPENRAC_MOBY_DEAD) == 0
                && moby_group(moby.slot) == group;
        }

        text += (kind > 0 ? ", " : "") + std::to_string(state().waiting[static_cast<std::size_t>(kind)]);
    }

    state().arena = arena;
    state().arena_moby = controller;
    state().mod->info(
        "arena: " + std::to_string(state().rounds.size()) + " rounds; the most of each kind at once: "
        + text
    );
}

bool arena_fights() {
    if (state().arena == nullptr || !still_there(state().arena_moby, state().arena->controller)) {
        return false;
    }

    const int now = read<std::uint8_t>(state().arena_moby + kMobyState);
    return now == kArenaFights || now == kArenaCageFights;
}

// Puts the difficulty's numbers in every round but the one being fought: the game ends a round when
// exactly as many came as it says.
void set_rounds() {
    const Arena* arena = state().arena;

    if (arena == nullptr || !still_there(state().arena_moby, arena->controller)) {
        return;
    }

    std::uint32_t fought = 0;

    if (arena_fights()) {
        const auto data = read<std::uint32_t>(state().arena_moby + kMobyPvars);
        const int challenge = read<std::int16_t>(data + arena->challenge);
        const int wave = read<std::int16_t>(data + arena->wave);
        int first = 0;

        // Not known which: none is touched.
        if (challenge < 0 || challenge >= arena->challenges || wave < 0
            || wave >= arena->rounds[challenge]) {
            return;
        }

        for (int i = 0; i < challenge; ++i) {
            first += arena->rounds[i];
        }

        fought = state().rounds[static_cast<std::size_t>(first + wave)].at;
    }

    const bool change = state().arenas && state().director.settings().enemy_count;
    const double extra = change ? state().values.extra_enemies : 0.0;
    const double fewer = change ? state().values.fewer_enemies : 0.0;

    for (const Round& round : state().rounds) {
        if (round.at == fought || round.left_alone) {
            continue;
        }

        for (int kind = 0; kind < arena->kinds; ++kind) {
            const auto k = static_cast<std::size_t>(kind);
            const auto count = static_cast<std::int16_t>(
                arena_count(round.counts[k], state().waiting[k], extra, fewer)
            );
            const std::uint32_t at = round.at + 2u * static_cast<std::uint32_t>(kind);

            if (read<std::int16_t>(at) != count) {
                write<std::int16_t>(at, count);
            }
        }
    }
}

// Another save, or a new game: its own difficulty, or the original game's.
void save_changed() {
    double level = 0.0;
    decode_level(state().mod->save_data(), level);
    const Settings settings = state().director.settings();
    state().director = Director{};
    state().director.configure(settings);
    state().director.set_level(level);
    state().saved_level = state().director.own_level();
    state().shown_tier = state().director.tier();
    state().rank = -1;
    refresh_values();
}

template <class Original>
std::int32_t level_load(Original original, std::int32_t load, std::int32_t resume) {
    const std::int32_t next = original(load, resume);
    const int level = state().mod->loaded_level();

    if (level < 0) {
        return next;
    }

    // From the title: the save's difficulty, before its first enemies are counted.
    if (state().played_level < 0) {
        save_changed();
    }

    // The same level again from play: a death the health did not show (a fall).
    if (load == 0 && resume != 0 && level == state().played_level) {
        count_death(false);
    }

    state().played_level = level;
    state().was_playing = false;
    state().dead = false;
    state().health = 0;
    refresh_values();
    find_arena(level);
    set_rounds();
    check_calls();
    set_enemy_count(level);
    return next;
}

// ---- Each tick ----

// ---- The waves ----

// Reads the collision round `middle`, as far as `reach` along and `up` up and down, for the lines
// that follow. Into memory that is kept: it only grows, and seldom.
void look_at_ground(const Place& middle, float reach, float up) {
    const float low[3] = {middle.x - reach, middle.y - reach, middle.z - up};
    const float high[3] = {middle.x + reach, middle.y + reach, middle.z + up};
    auto& ground = state().ground;
    state().ground_for = 0;
    const auto read_it = [&] {
        return state().mod->api().collision_triangles(
            low, high, ground.data(), static_cast<int>(ground.size())
        );
    };

    if (ground.empty()) {
        ground.resize(kTriangles);
    }

    int count = read_it();

    if (count > static_cast<int>(ground.size()) && count <= kTrianglesMost) {
        ground.resize(static_cast<std::size_t>(count));
        count = read_it();
    }

    count = std::clamp(count, 0, static_cast<int>(ground.size()));
    // The mobys' (crates, doors) are not ground to stand on, and most of them go away.
    const auto end = std::partition(ground.begin(), ground.begin() + count, [](const auto& one) {
        return one.moby == OPENRAC_COLLISION_LEVEL;
    });
    state().solids = count;
    state().triangles = static_cast<int>(end - ground.begin());
}

// The floor under (or just over) `at`, put in `at`, where look_at_ground looked. False for none or a
// steep one.
bool floor_at(Place& at, float reach, int& surface) {
    const float from[3] = {at.x, at.y, at.z + reach};
    const float to[3] = {at.x, at.y, at.z - reach};
    float along = 0.0f;
    const auto* face = first_on_line(state().ground.data(), state().triangles, from, to, along);

    // From above, so a face is a floor whichever way it is wound.
    if (face == nullptr || std::fabs(face->normal[2]) < kFlat) {
        return false;
    }

    at.z = from[2] + along * (to[2] - from[2]);
    surface = static_cast<int>(face->type & 0xFFu);
    return true;
}

enum class Way { Open, NoFloor, BadGround, Wall, OtherHeight, Taken, Tight };

// The way from Ratchet's floor `from` out to `far` units along the turn `turn`: floor all along, none
// that hurts or drowns unless he or the enemy's own `home` is on that kind, and no wall. Its end is put
// in `out`.
Way open_way(const Place& from, int surface, int home, float turn, float far, Place& out) {
    const int steps = std::max(1, static_cast<int>(std::ceil(far / kStep)));
    const float along = far / static_cast<float>(steps);
    Place last = from;

    for (int i = 0; i < steps; ++i) {
        Place next{last.x + along * std::cos(turn), last.y + along * std::sin(turn), last.z};
        int kind = -1;

        if (!floor_at(next, kStepHeight, kind)) {
            return Way::NoFloor;
        }

        if (!safe_ground(kind) && ground(kind) != ground(surface) && ground(kind) != ground(home)) {
            state().refused_ground = ground(kind);
            return Way::BadGround;
        }

        const float a[3] = {last.x, last.y, last.z + kEyeHeight};
        const float b[3] = {next.x, next.y, next.z + kEyeHeight};
        float along_it = 0.0f;

        if (first_on_line(state().ground.data(), state().triangles, a, b, along_it) != nullptr) {
            return Way::Wall;
        }

        last = next;
    }

    out = last;
    return std::fabs(out.z - from.z) <= kLevelWith ? Way::Open : Way::OtherHeight;
}

// Whether an arena challenge with a clock or counted shots runs: nothing is given in one.
bool arena_limits() {
    if (!arena_fights()) {
        return false;
    }

    const int challenge = read<std::int16_t>(
        read<std::uint32_t>(state().arena_moby + kMobyPvars) + state().arena->challenge
    );
    return challenge >= 0 && challenge < state().arena->challenges
           && (state().arena->limited >> challenge & 1u) != 0;
}

// Makes `count` health orbs around `at`. Returns how many there were room for.
int drop_orbs(const Place& at, int count, bool purple) {
    void* make = state().mod->api().function(state().disc->make_moby);
    int made = 0;

    for (int i = 0; make != nullptr && i < count && pool_has_room(); ++i) {
        const auto orb = reinterpret_cast<std::uint32_t (*)(std::int32_t)>(make)(kOrb);

        if (!in_ram(orb, kMobyBytes)) {
            break;
        }

        const auto data = read<std::uint32_t>(orb + kMobyPvars);

        // Nothing to run it in this level: given back.
        if (read<std::uint32_t>(orb + kMobyUpdate) == 0 || !in_ram(data, kSpawnedPvars)) {
            write<std::uint8_t>(orb + kMobyState, kStateFree);
            break;
        }

        const float turn = 6.2831853f * static_cast<float>(i) / static_cast<float>(count);
        const float out = count > 1 ? 0.8f : 0.0f;
        write<float>(orb + kMobyPosition, at.x + out * std::cos(turn));
        write<float>(orb + kMobyPosition + 4, at.y + out * std::sin(turn));
        write<float>(orb + kMobyPosition + 8, at.z + 0.6f);

        for (std::uint32_t row = 0; row < 3; ++row) {
            write<float>(orb + kMobyAxes + row * 0x14u, 1.0f);
        }

        write<std::uint32_t>(orb + kMobyParent, orb);
        write<std::uint32_t>(orb + kMobyCollision, 0);
        write<std::uint8_t>(orb + kMobyUpdateRange, kOrbRange);
        write<std::uint16_t>(
            orb + kMobyFlags,
            static_cast<std::uint16_t>(read<std::uint16_t>(orb + kMobyFlags) | kOrbFlags)
        );
        write<std::uint8_t>(data + kOrbPurple, purple ? 1 : 0);
        ++made;
    }

    if (made < count) {
        state().mod->warn(
            make == nullptr     ? "nanotech: the game's function was not found"
            : !pool_has_room()  ? "nanotech: the level has no room for more orbs"
                                : "nanotech: the game made no orb"
        );
    }

    return made;
}

// Which gun to drop ammo for: the emptier, the likelier. -1 when all are full.
int emptiest_gun() {
    std::array<double, kItems> want{};
    double sum = 0.0;

    for (int item = 0; item < kItems; ++item) {
        const int row = item_row(item);
        const int most = owned(item) ? ammo_max(row) : 0;
        const bool never = std::find(std::begin(kNoDrops), std::end(kNoDrops), item)
                           != std::end(kNoDrops);

        if (most <= 0 || never
            || read<std::uint16_t>(
                   at(state().disc->weapon_table) + static_cast<std::uint32_t>(row) * kRowBytes
                   + kRowPickup
               ) == 0) {
            continue;
        }

        const double empty =
            1.0 - std::clamp(static_cast<double>(read<std::int32_t>(ammo_address(item))) / most, 0.0, 1.0);
        want[static_cast<std::size_t>(item)] = empty * empty;
        sum += empty * empty;
    }

    double left = roll() * sum;
    int last = -1;

    for (int item = 0; item < kItems; ++item) {
        const double one = want[static_cast<std::size_t>(item)];

        if (one > 0.0) {
            last = item;
            left -= one;

            if (left < 0.0) {
                break;
            }
        }
    }

    return last;
}

// What an enemy drops besides its bolts, as it dies: by how badly it is needed, and always
// something from a special one.
void drop_for(std::uint32_t enemy) {
    const std::uint32_t moby = hero_moby();
    int special = -1;

    if (const State::OneSpecial* one = special_at(enemy)) {
        special = one->kind;
        float fell = 0.0f;  // One thrown off an edge dies of the fall, whatever health it has left.

        for (const Sent& sent : state().sent) {
            if (sent.moby == enemy) {
                fell = std::max(0.0f, sent.from.z - place_of(enemy).z);
            }
        }

        char text[200];
        std::snprintf(
            text, sizeof text,
            "special down: %s, health %.0f, after %d hits in %.1f s (%.0f damage made %.0f, %.0f unseen), "
            "%.0f lower than it came",
            kSpecialKinds[special].name, one->full, one->hits,
            static_cast<double>(one->ticks) / state().disc->ticks_per_second, one->dealt,
            one->let_through, one->unseen, fell
        );
        state().mod->info(text);

        if (one->moby == state().barred) {
            state().bar.beaten(kSpecialKinds[special].last);
            state().barred = 0;
        }

        state().specials.erase(
            state().specials.begin() + (one - state().specials.data())
        );
    }

    if ((!state().drops && special < 0) || !in_ram(moby, kMobyBytes) || hero_health() <= 0 || arena_limits()) {
        return;
    }

    const int max_health = std::max(1, read<std::int32_t>(at(state().disc->max_health)));
    const double health = std::clamp(static_cast<double>(hero_health()) / max_health, 0.0, 1.0);
    const double ammo = ammo_reserve();
    const double ease =
        drop_ease(state().director.level(), state().director.settings().strength);
    int health_drops = 0;
    int ammo_drops = 0;

    if (state().drops) {
        health_drops = state().health_drops.take(drop_rate(health, kHealthFrom, kHealthMost, ease));
        ammo_drops = state().ammo_drops.take(drop_rate(ammo, kAmmoFrom, kAmmoMost, ease));
    }

    if (special >= 0) {
        health_drops += health < 1.0 ? special == kCourier ? 2 : 1 : 0;
        ammo_drops += special == kCourier ? 3 : 1;
    }

    const bool clank = moby_class(moby) == kClankHeroClass;
    Place place = place_of(enemy);
    Place floor = place;
    int surface = -1;

    // Too far off, or over nothing: lost.
    if ((health_drops <= 0 && ammo_drops <= 0) || flat_distance(place, place_of(moby)) > kDropNear
        || (look_at_ground(place, 1.0f, kDeepest), !floor_at(floor, kDeepest, surface))) {
        return;
    }

    const Orb orb = orb_of(state().mod->loaded_level());
    const int due = orbs_made(orb, health_drops <= 0 ? 0 : clank ? 1 : health_drops * orbs(max_health));
    const int made = due > 0 ? drop_orbs(floor, due, orb == Orb::Purple) : 0;
    std::string guns;
    void* spawn = clank ? nullptr : state().mod->api().function(state().disc->spawn_ammo);

    for (int i = 0; spawn != nullptr && i < ammo_drops && pool_has_room(); ++i) {
        const int item = emptiest_gun();

        // Its own place, where the game's crates have theirs.
        if (item >= 0
            && reinterpret_cast<std::uint32_t (*)(std::uint32_t, std::int32_t, std::int32_t, std::int32_t)>(
                   spawn
               )(enemy + kMobyPosition, item, -1, 0) != 0) {
            guns += " " + std::to_string(item);
        }
    }

    char text[160];
    std::snprintf(
        text, sizeof text, "drop: %d %shealth orbs of %d, ammo for items%s (health %.0f%%, ammo %.0f%%)",
        made, orb == Orb::Purple ? "purple " : "", due, guns.empty() ? " none" : guns.c_str(),
        100.0 * health, 100.0 * ammo
    );
    state().mod->info(text);
}

// Whether the code of this kind does nothing just now: an original still there tells, the game marks them.
bool sleeps_now(int oclass) {
    if (!sleeps_elsewhere(oclass)) {
        return false;
    }

    for (const Reserve& reserve : state().reserves) {
        if (reserve.pieces[0].oclass == oclass && still_there(reserve.original, oclass)) {
            return (read<std::uint16_t>(reserve.original + kMobyFlags) & kFlagOtherPart) != 0;
        }
    }

    return false;
}

// Whether this one belongs near enough to Ratchet to be sent to him by itself.
bool in_reach(const Reserve& reserve, const Place& hero) {
    return std::fabs(reserve.home.z - hero.z) <= (reserve.bound ? kBoundLevel : kRoamsLevel)
           && flat_distance(reserve.home, hero) < (reserve.bound ? kBoundNear : kRoamsNear)
           && !state().tallies.given_up(reserve.pieces[0].oclass);
}

// Whether it may come by itself: also from anywhere, if it is let go of its ground. Crawlers sent 170 units from
// theirs fought as well as any (0.21.0), while waves waited for minutes wherever none belonged near.
bool may_come(const Reserve& reserve, const Place& hero) {
    const int oclass = reserve.pieces[0].oclass;
    return in_reach(reserve, hero)
           || (reserve.freed != nullptr && !state().tallies.given_up(oclass) && !state().far_tallies.given_up(oclass));
}

// The held enemy to send: the nearest that may come. For a wave that was asked for anyone will do: then
// the nearest that roams, and last the nearest that may only stand there. -1 for none.
int nearest_reserve(const Place& hero) {
    int best = -1;
    float least = 1e9f;

    for (std::size_t i = 0; i < state().reserves.size(); ++i) {
        const Reserve& reserve = state().reserves[i];
        float away = flat_distance(reserve.home, hero);

        if (sleeps_now(reserve.pieces[0].oclass)) {
            continue;
        }

        if (!may_come(reserve, hero)) {
            if (!state().asked_wave) {
                continue;
            }

            away += reserve.bound || state().tallies.given_up(reserve.pieces[0].oclass) ? 2e6f : 1e6f;
        }

        if (away < least) {
            least = away;
            best = static_cast<int>(i);
        }
    }

    return best;
}

// A message on the screen for a moment, and in the log.
void tell(const std::string& text) {
    state().mod->info(text);

    if (state().display != Display::Live) {
        state().mod->play_notice(text);
        state().notice_ticks = ticks(kChosenSeconds);
    }
}

// No spot was good: says why.
void tell_refused() {
    const auto& n = state().refused;
    char text[240];
    std::snprintf(
        text, sizeof text,
        "wave: no open spot near you (%d without floor, %d on bad ground (kind %d), %d behind a wall, "
        "%d too high or low, %d taken or off its ground, %d too tight)",
        n[1], n[2], state().refused_ground, n[3], n[4], n[5], n[6]
    );
    state().mod->info(text);

    if (state().asked_wave && state().pacer.sent() == 0) {
        tell("No room for a wave here: try a more open place.");
    }
}

// Look at the ground for a run: enemies, the one that runs too, are not in the way.
void look_for_run(const Place& from, float reach, float up = kLevelWith + 3.0f) {
    look_at_ground(from, reach, up);
    const auto first = state().ground.begin();
    const auto end = std::remove_if(
        first + state().triangles, first + state().solids,
        [](const auto& one) { return is_enemy(moby_at(one.moby)); }
    );
    state().solids = static_cast<int>(end - first);
}

// Whether one can walk straight from one place to another, where look_for_run looked: a wall or bad ground in
// the way is one thing, no floor another, as levels may load in parts.
enum class Stretch { Clear, Shut, NoFloor };

Stretch stretch(const MapPoint& from, const MapPoint& to) {
    const float far = Trails::flat(from, to);
    const int steps = std::max(1, static_cast<int>(std::ceil(far)));
    const float turn = std::atan2(to.y - from.y, to.x - from.x);
    const float ahead[2] = {std::cos(turn), std::sin(turn)};
    const float each = far / static_cast<float>(steps);
    Place last{from.x, from.y, from.z};
    int surface = -1;

    if (!floor_at(last, kStepHeight, surface)) {
        return Stretch::NoFloor;
    }

    for (int i = 0; i < steps; ++i) {
        Place next{last.x + each * ahead[0], last.y + each * ahead[1], last.z};
        int kind = -1;

        if (!floor_at(next, kStepHeight, kind)) {
            return Stretch::NoFloor;
        }

        if (!safe_ground(kind)) {
            return Stretch::Shut;
        }

        for (const float side : {-kFleeWide, kFleeWide}) {
            const float a[3] = {last.x - side * ahead[1], last.y + side * ahead[0], last.z + kEyeHeight};
            const float b[3] = {next.x - side * ahead[1], next.y + side * ahead[0], next.z + kEyeHeight};
            float along = 0.0f;

            if (first_on_line(state().ground.data(), state().solids, a, b, along) != nullptr) {
                return Stretch::Shut;
            }
        }

        last = next;
    }

    return std::fabs(last.z - to.z) < kStepHeight ? Stretch::Clear : Stretch::NoFloor;
}

// The one held at `which` comes, at `spot`. `near`: it belongs near there.
void bring(int which, const Place& spot, const Place& hero, bool near, const char* note) {
    const Reserve reserve = std::move(state().reserves[static_cast<std::size_t>(which)]);
    state().reserves.erase(state().reserves.begin() + which);
    const int homes = release(reserve, spot, hero);
    const Reserve::Piece& self = reserve.pieces[0];
    state().sent.push_back({self.moby, self.oclass, spot, ticks(kReportSeconds),
                            flat_distance(spot, hero), false,
                            read<std::uint8_t>(self.moby + kMobyState), false, near, false, false, 0,
                            reserve.freed != nullptr ? reserve.freed->lead : 0u,
                            reserve.freed != nullptr, spot, flat_distance(spot, hero), false, false, {}, {}, false, false, false});
    watch(self.moby);
    state().spot_turn = std::fmod(state().spot_turn + 0.27f, 1.0f);

    if (state().pacer.sent() == 0) {
        const int kind = state().next_special;
        state().next_special = -1;
        state().shown_special = kind;
        state().incoming_ticks = ticks(kind >= 0 ? kSpecialSeconds : kIncomingSeconds);

        if (kind >= 0) {
            make_special(reserve, kind);
            char text[120];
            std::snprintf(
                text, sizeof text, "special: %s, health %.0f%s", kSpecialKinds[kind].name,
                state().specials.back().full,
                state().specials.back().block == 0 ? " (unknown: no health bar)" : ""
            );
            state().mod->info(text);
        }
    }

    state().pacer.came(state().pace_chance);
    ++state().enemies_now;
    count_crowd();
    char text[240];
    std::snprintf(
        text, sizeof text, "wave: enemy %d, class %d%s, at %.0f %.0f %.0f, %.0f from you and %.0f from its own ground, "
        "%d of its places moved, state %d/%d%s",
        state().pacer.sent(), self.oclass, reserve.bound ? " (keeps to its ground)" : "", spot.x, spot.y, spot.z, flat_distance(spot, hero),
        flat_distance(spot, reserve.home), homes, read<std::uint8_t>(self.moby + kMobyState),
        read<std::uint8_t>(self.moby + kMobyBehavior), note
    );
    state().mod->info(text);
}

// Whether the way between two linked points of the trail is not shut now, where look_for_run looked. The trail is told.
bool check_way(int a, int b) {
    auto& trails = state().trails;
    const Stretch is = stretch(trails.point(a).at, trails.point(b).at);

    if (is == Stretch::NoFloor) {
        return true;  // Not loaded, or out of what was looked at: that says nothing.
    }

    trails.tell(a, b, is == Stretch::Shut);
    return is == Stretch::Clear;
}

// Whether the camera looks away from `at`.
bool out_of_view(const Place& at, const Place& hero) {
    float eye[3] = {hero.x, hero.y, hero.z};
    state().mod->camera_position(eye);
    return behind({hero.x, hero.y, hero.z}, std::atan2(hero.y - eye[1], hero.x - eye[0]), {at.x, at.y, at.z});
}

void warn_back() {
    state().back_ticks = ticks(kBackSeconds);
    state().back_wait = ticks(kBackAgain);
}

// One is about to come up behind him: says so first. True when it has to wait, as he has to read it.
bool warn_first() {
    if (state().back_wait > 0) {
        return false;
    }

    warn_back();
    state().back_hold = ticks(kBackAhead);
    return true;
}

// Another enemy due that is to come up behind him: looks at one place on his trail. True once it came.
bool bring_behind(int which, const Place& floor, const Place& hero, float ahead, float height) {
    auto& s = state();
    const MapPoint him{floor.x, floor.y, floor.z};
    const int start = s.trails.under(him);

    if (start < 0) {
        s.trail_try = kBackTries;
        return false;
    }

    const Reserve& reserve = s.reserves[static_cast<std::size_t>(which)];
    const bool finds = reserve.freed != nullptr && steer(reserve.pieces[0].oclass) != nullptr;
    s.trail_walks.from(s.trails, start, finds ? kRoundFar : kBackFar);
    const int point = behind_him(s.trails, s.trail_walks, him, ahead,
                                 std::fmod(s.spot_turn + 0.618034f * static_cast<float>(s.trail_try), 1.0f), finds);

    if (point < 0) {
        s.trail_try = kBackTries;
        return false;
    }

    // With room there, and over floor all the way with no wall in it: straight at him, as its own code goes, or along the
    // trail for one that is led.
    const MapPoint at = s.trails.point(point).at;
    const Place spot{at.x, at.y, at.z};
    const bool near = in_reach(reserve, hero);

    if ((reserve.bound && near && flat_distance(reserve.home, spot) > kBoundNear)
        || std::any_of(s.sent.begin(), s.sent.end(), [&](const Sent& other) {
               return other.ticks > 0 && flat_distance(other.from, spot) < kSpotGap;
           })) {
        return false;
    }

    const float place[3] = {at.x, at.y, at.z};
    look_for_run({0.5f * (at.x + him.x), 0.5f * (at.y + him.y), 0.5f * (at.z + him.z)},
                 0.5f * (finds ? s.trail_walks.to(point) : Trails::flat(at, him)) + 3.0f, 0.5f * std::fabs(at.z - him.z) + kLevelWith + 3.0f);

    // The way along the trail is looked at as well: one kept from before may be shut by now.
    bool open = true;

    for (int i = point; i != start && open; i = s.trail_walks.before(i)) {
        const int next = s.trail_walks.before(i);
        open = check_way(i, next);
    }

    const bool back = behind(him, ahead, at);
    const bool straight = stretch(at, him) == Stretch::Clear;
    bool hidden = back;

    if (!back) {
        const float a[3] = {him.x, him.y, him.z + 2.0f * kEyeHeight};
        const float b[3] = {at.x, at.y, at.z + 2.0f * kEyeHeight};
        float along = 0.0f;
        hidden = first_on_line(s.ground.data(), s.triangles, a, b, along) != nullptr;
    }

    if (!open || !hidden || (!straight && !finds)
        || !room_for(s.ground.data(), s.solids, s.triangles, place, kRoomWide, kRoomHigh, kFlat)) {
        return false;
    }

    if (back && warn_first()) {
        --s.trail_try;
        return false;
    }

    bring(which, {at.x, at.y, at.z + height}, hero, near,
          back ? " (behind you, on your trail)" : " (out of sight, on your trail)");

    if (!straight) {
        s.sent.back().follow.ask(true);
    }

    return true;
}

// Looks at a few spots for the next enemy of the wave. True once it came or none is left to try.
bool send_one(const Place& hero) {
    const int which = nearest_reserve(hero);
    Place floor = hero;
    int surface = -1;

    if (which < 0) {
        state().pacer.nobody();
        return true;
    }

    if (state().ground_wait > 0) {
        --state().ground_wait;
        return false;
    }

    // He has run on meanwhile: looks anew once it may come.
    if (state().back_hold > 0) {
        --state().back_hold;
        state().ground_for = 0;
        return false;
    }

    // Once for each enemy, and not for each tick of its tries.
    const Reserve::Piece& next = state().reserves[static_cast<std::size_t>(which)].pieces[0];

    if (state().ground_for != next.moby || state().spot_try == 0) {
        // One that flies comes as high over the floor as the level had it.
        const Place own = state().reserves[static_cast<std::size_t>(which)].at;
        Place below = own;
        state().send_surface = -1;
        look_at_ground(own, 1.0f, kDeepest);
        state().send_height = floor_at(below, kDeepest, state().send_surface)
                                  ? std::clamp(own.z - below.z, 0.0f, kDeepest)
                                  : 0.0f;
        // And a little more, for how far he runs meanwhile.
        look_at_ground(hero, kSpotFar + 4.0f, kLevelWith + 6.0f);
        state().ground_for = next.moby;

        // One that waited in the water or on its way stands on the floor.
        if (wake_of(state().reserves[static_cast<std::size_t>(which)]).now) {
            state().send_height = 0.0f;
        }
    }

    const float height = state().send_height;
    const int special = state().pacer.sent() == 0 ? state().next_special : -1;
    const float size = special >= 0 ? std::max(1.0f, static_cast<float>(kSpecialKinds[special].size)) : 1.0f;
    const int home_surface = state().send_surface;

    // In the air, over a gap, on a lift: once he stands on the level again.
    if (!floor_at(floor, kLevelWith, surface)) {
        state().ground_wait = ticks(0.25);

        if (!state().told_floor) {
            state().told_floor = true;
            state().mod->info("wave: waits until you stand on the level's floor ("
                + std::to_string(state().triangles) + " faces near you)");
        }

        return false;
    }

    const Place home = state().reserves[static_cast<std::size_t>(which)].home;
    const bool keeps = state().reserves[static_cast<std::size_t>(which)].bound;
    const bool near = in_reach(state().reserves[static_cast<std::size_t>(which)], hero);

    float eye[3] = {hero.x, hero.y, hero.z};
    state().mod->camera_position(eye);
    const float ahead = std::atan2(hero.y - eye[1], hero.x - eye[0]);

    // On Harder and up every other one comes up behind him, where he has walked.
    if (state().navigation && state().director.tier() >= kBackTier && special < 0 && state().pacer.sent() % 2 == 1
        && state().trail_try < kBackTries) {
        ++state().trail_try;
        return bring_behind(which, floor, hero, ahead, height);
    }

    for (int n = 0; n < kTriesPerTick; ++n) {
        const int attempt = state().spot_try++;

        if (attempt >= kSpotTries) {
            tell_refused();
            state().pacer.nobody();
            return true;
        }

        // The first half behind the camera, the rest all round him; near and far by turns.
        const bool behind = attempt < kSpotTries / 2;
        const float share = std::fmod(state().spot_turn + 0.618034f * static_cast<float>(attempt), 1.0f);
        const float turn = behind ? ahead + 3.14159265f + (share - 0.5f) * 1.6f : share * 6.2831853f;
        const bool close = state().asked_wave && attempt >= kSpotTries * 2 / 3;
        const float least = close ? kSpotClose : kSpotNear;
        const float far = least
                          + ((close ? kSpotNear : kSpotFar) - least)
                                * std::fmod(static_cast<float>(attempt) * 0.381966f, 1.0f);
        Place spot;

        Way way = open_way(floor, surface, home_surface, turn, far, spot);

        if (way == Way::Open
            && ((keeps && near && flat_distance(home, spot) > kBoundNear)
            || std::any_of(state().sent.begin(), state().sent.end(), [&](const Sent& other) {
                   return other.ticks > 0 && flat_distance(other.from, spot) < kSpotGap;
               }))) {
            way = Way::Taken;
        }

        const float place[3] = {spot.x, spot.y, spot.z};

        if (way == Way::Open
            && !room_for(state().ground.data(), state().solids, state().triangles, place, kRoomWide * size,
                         kRoomHigh * size, kFlat)) {
            way = Way::Tight;
        }

        if (way != Way::Open) {
            ++state().refused[static_cast<std::size_t>(way)];
            continue;
        }

        // A special one makes its move soon after.
        if (special >= 0 && out_of_view(spot, hero) && warn_first()) {
            state().spot_try = 0;
            return false;
        }

        spot.z += height;
        bring(which, spot, hero, near, behind ? "" : " (perhaps in view)");
        return true;
    }

    return false;
}

// How far one can run from `from` along `turn`, up to `far` units: over safe floor, to a wall or a crate.
// The height of the floor at each unit is put in `floors`. Where look_at_ground looked.
int run_way(
    const Place& from, float turn, int far, std::array<float, kRunMost + 1>& floors, float wide = kRunWide
) {
    const float ahead[2] = {std::cos(turn), std::sin(turn)};
    Place last = from;
    int surface = -1;

    if (!floor_at(last, kStepHeight, surface)) {
        return 0;
    }

    floors[0] = last.z;

    for (int i = 1; i <= std::min(far, kRunMost); ++i) {
        Place next{last.x + ahead[0], last.y + ahead[1], last.z};
        int kind = -1;

        if (!floor_at(next, kStepHeight, kind)
            || (!safe_ground(kind) && ground(kind) != ground(surface))) {
            return i - 1;
        }

        for (const float side : {-wide, wide}) {
            const float a[3] = {last.x - side * ahead[1], last.y + side * ahead[0], last.z + kEyeHeight};
            const float b[3] = {
                a[0] + (1.0f + wide) * ahead[0], a[1] + (1.0f + wide) * ahead[1], next.z + kEyeHeight
            };
            float along = 0.0f;

            if (first_on_line(state().ground.data(), state().solids, a, b, along) != nullptr) {
                return i - 1;
            }
        }

        floors[static_cast<std::size_t>(i)] = next.z;
        last = next;
    }

    return std::min(far, kRunMost);
}

// During a move no hit throws it, short of one that kills it: the game's own numbers for that, put back after.
void brace(State::OneSpecial& one, bool on) {
    if (one.react == 0 || one.braced == on) {
        return;
    }

    one.braced = on;

    if (on) {
        one.small_hit = read<float>(one.react + kReactSmall);
        one.big_hit = read<float>(one.react + kReactBig);
        one.no_small = read<std::uint8_t>(one.react + kReactNoSmall);
    }

    write<float>(one.react + kReactSmall, on ? kNeverThrown : one.small_hit);
    write<float>(one.react + kReactBig, on ? kNeverThrown : one.big_hit);
    write<std::uint8_t>(one.react + kReactNoSmall, on ? std::uint8_t{1} : one.no_small);
}

// How far one can flee from `from` along `turn`: not up to the very edge or wall that ends it.
int flee_way(const Place& from, float turn, std::array<float, kRunMost + 1>& floors) {
    const int room = run_way(from, turn, kFleeRun + 1, floors);
    return std::max(0, room - 1);
}

// The way to flee, with Ratchet `to_him`: the first with room for all of it, or else the one with the most.
// False when it is cornered.
bool choose_flight(State::OneSpecial& one, const Place& here, float to_him) {
    const float side = one.other_side ? -1.0f : 1.0f;
    int most = kFleeLeast - 1;

    for (const double off : kFleeTurns) {
        const float turn = to_him + 3.14159265f + side * static_cast<float>(off);
        const int room = flee_way(here, turn, one.floors);

        if (room > most) {
            most = room;
            one.turn = turn;
        }

        if (most >= kFleeRun) {
            break;
        }
    }

    one.other_side = !one.other_side;
    return most >= kFleeLeast;
}

// One more straight piece of a flight, `far` units along `turn`, over the floors run_way found.
void add_piece(State::OneSpecial& one, float turn, float far) {
    const Place from = one.route[static_cast<std::size_t>(one.points - 1)];
    const float before = one.along[static_cast<std::size_t>(one.points - 1)];

    for (int i = 1; one.points < kRouteMost && static_cast<float>(i - 1) < far; ++i) {
        const float run = std::min(far, static_cast<float>(i));
        const float part = run - static_cast<float>(i - 1);
        const float low = one.floors[static_cast<std::size_t>(i - 1)];
        const float high = one.floors[static_cast<std::size_t>(i)];
        const auto at = static_cast<std::size_t>(one.points++);
        one.route[at] = {from.x + run * std::cos(turn), from.y + run * std::sin(turn),
                         from.z + low + part * (high - low) - one.floors[0]};
        one.along[at] = before + run;
    }
}

// Where it is after `run` units of its flight, and the way it goes there in `turn`.
Place on_route(const State::OneSpecial& one, float run, float& turn) {
    int next = 1;

    while (next + 1 < one.points && one.along[static_cast<std::size_t>(next)] < run) {
        ++next;
    }

    const Place& a = one.route[static_cast<std::size_t>(next - 1)];
    const Place& b = one.route[static_cast<std::size_t>(next)];
    const float start = one.along[static_cast<std::size_t>(next - 1)];
    const float part = std::clamp((run - start) / (one.along[static_cast<std::size_t>(next)] - start), 0.0f, 1.0f);
    turn = std::atan2(b.y - a.y, b.x - a.x);
    return {a.x + part * (b.x - a.x), a.y + part * (b.y - a.y), a.z + part * (b.z - a.z)};
}

// The Vendor's flight, in its `route`: by the map, each piece looked at again as doors and crates are now;
// or straight on, as long as there is no map or it is off it. False when it is cornered.
bool plan_flight(State::OneSpecial& one, const Place& here, const Place& hero, float to_him) {
    const auto start = [&] {
        one.route[0] = here;
        one.along[0] = 0.0f;
        one.points = 1;
        one.corners = 0;
    };
    const auto length = [&] { return one.along[static_cast<std::size_t>(one.points - 1)]; };
    one.by_map = false;
    look_for_run(here, kFleeWay + 3.0f);

    if (state().map >= 0) {
        Flight flight;
        const auto way = state().flights.choose(
            state().maps[static_cast<std::size_t>(state().map)], {here.x, here.y, here.z}, {hero.x, hero.y, hero.z},
            static_cast<float>(kFleeLeast), kFleeWay, static_cast<float>(state().pace_chance), flight
        );

        if (way == Flights::Way::Cornered) {
            return false;
        }

        start();

        for (int i = 0; i < flight.count; ++i) {
            const Place from = one.route[static_cast<std::size_t>(one.points - 1)];
            const MapPoint& to = flight.corners[static_cast<std::size_t>(i)];
            const float far = flat_distance(from, {to.x, to.y, to.z});
            const int whole = static_cast<int>(std::ceil(far));

            if (far < 0.1f) {
                continue;
            }

            const float turn = std::atan2(to.y - from.y, to.x - from.x);
            const int room = run_way(from, turn, whole, one.floors, kFleeWide);

            if (room < whole) {
                add_piece(one, turn, static_cast<float>(std::max(0, room - 1)));
                break;
            }

            add_piece(one, turn, far);
            one.corners += i > 0;
        }

        if (length() >= static_cast<float>(kFleeLeast) - 1.0f) {
            one.by_map = true;
            return true;
        }

        state().map_wait = 0;  // Something is in the way that was not: a new map.
    }

    if (!choose_flight(one, here, to_him)) {
        return false;
    }

    start();
    add_piece(one, one.turn, static_cast<float>(flee_way(here, one.turn, one.floors)));
    return true;
}

// Each tick while a Vendor is here or an enemy is led: a few more squares of the map round Ratchet.
void update_map(const Place& hero) {
    const auto& specials = state().specials;

    state().route_wanted -= state().route_wanted > 0;

    if (!state().navigation || (state().route_wanted == 0 && std::none_of(specials.begin(), specials.end(), [](const State::OneSpecial& one) {
            return one.kind == kCourier && charger(one.oclass) != nullptr
                   && (read<std::uint16_t>(one.moby + kMobyFlags) & kFlagOwnAxes) == 0;
        }))) {
        state().map = -1;
        state().mapping = false;
        state().map_wait = 0;
        return;
    }

    const int making = state().map == 0 ? 1 : 0;
    auto& map = state().maps[static_cast<std::size_t>(making)];
    const auto since = std::chrono::steady_clock::now();
    const auto time = [&] {
        state().map_worst = std::max(
            state().map_worst,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count()
        );
    };

    if (!state().mapping) {
        state().map_wait -= state().map_wait > 0;

        if (state().map >= 0 && state().map_wait > 0) {
            const MapPoint& middle = state().maps[static_cast<std::size_t>(state().map)].middle();

            if (flat_distance(hero, {middle.x, middle.y, middle.z}) < kMapMoved) {
                return;
            }
        } else if (state().map_wait > 0) {
            return;
        }

        // Not while he is over nothing: a little later.
        look_for_run(hero, static_cast<float>(kMapSide / 2 + 1), kMapUp);
        Place floor = hero;
        state().map_surface = -1;

        if (!floor_at(floor, kLevelWith, state().map_surface)) {
            state().map_wait = ticks(0.25);
            return;
        }

        map.begin({floor.x, floor.y, floor.z}, state().ground.data(), state().solids, state().triangles);
        state().mapping = true;
        state().map_ticks = 0;
        state().map_worst = 0.0;
        time();
        return;
    }

    ++state().map_ticks;
    const bool done = map.step(kMapEachTick, [](int surface) {
        return safe_ground(surface) || ground(surface) == ground(state().map_surface);
    });
    time();

    if (!done) {
        return;
    }

    state().map = making;
    state().him_map = state().side_map = -1;
    state().mapping = false;
    state().map_wait = ticks(kMapSeconds);

    // The first in a level, and any much slower one.
    if (state().map_told == 0.0 || (state().map_worst > 1.0 && state().map_worst > 1.5 * state().map_told)) {
        state().map_told = std::max(0.001, state().map_worst);
        char text[120];
        std::snprintf(
            text, sizeof text, "nav: map of %d squares in %d ticks, the slowest %.2f ms", map.reached(),
            state().map_ticks, state().map_worst
        );
        state().mod->info(text);
    }
}

// Each tick: his trail grows as he walks over the level's floor on his own feet. By OpenRAC's word for what
// he does (hero_pose); without that, none is kept.
void update_trail(const Place& hero) {
    auto& s = state();
    openrac_pose pose{};
    pose.size = sizeof pose;

    if (!s.navigation || s.dead || moby_class(hero_moby()) == kClankHeroClass || !s.mod->hero_pose(pose)) {
        s.trails.part();
        return;
    }

    if (!s.trail_read) {
        read_trail();
    }

    if (--s.trail_ticks <= 0) {
        s.trail_ticks = ticks(kTrailSeconds);

        if (s.trails.points() != s.trail_told || s.trails.points() == 0) {
            tell_trail();
        }
    }

    if (!on_foot(pose.state)) {
        ++s.off_foot[static_cast<std::size_t>(pose.state & 0xFF)];
        return;
    }

    ++s.on_trail;
    const MapPoint here{hero.x, hero.y, hero.z};
    const int last = s.trails.last();

    if (last >= 0 && Trails::flat(s.trails.point(last).at, here) < kTrailStep
        && std::fabs(s.trails.point(last).at.z - here.z) < kTrailLevel) {
        return;
    }

    // Not each tick while he stands on no floor of the level, such as a lift.
    if (s.trail_wait > 0) {
        --s.trail_wait;
        ++s.off_floor;
        return;
    }

    const auto since = std::chrono::steady_clock::now();
    const float back = last >= 0 ? std::min(Trails::flat(s.trails.point(last).at, here), kTrailGap) : 0.0f;
    look_for_run(hero, back + 3.0f);
    Place floor = hero;
    int surface = -1;

    if (!floor_at(floor, kStepHeight, surface) || std::fabs(floor.z - hero.z) > kTrailTold || !safe_ground(surface)) {
        s.trail_wait = ticks(0.1);
        ++s.off_floor;
        return;
    }

    s.trail_breaks += s.trails.walk({floor.x, floor.y, floor.z}, [](const MapPoint& from, const MapPoint& to) {
        return stretch(from, to) == Stretch::Clear;
    }) == Trails::Step::Broke;
    s.trail_worst = std::max(
        s.trail_worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count()
    );
}

// The Bodyguard's charge, the Intern's dash or the Vendor's flight: this tick of it. The game's own code goes on meanwhile, so that it is hit and
// animated as ever; where it is and how it leans are the mod's.
void charge(State::OneSpecial& one, const Charger& how, const Place& hero) {
    Charge& charge = one.charge;
    const int now = read<std::uint8_t>(one.moby + kMobyState);
    const int behavior = read<std::uint8_t>(one.moby + kMobyBehavior);
    const Stance can = stance(one.oclass, now, behavior);
    // Kept in the state it runs in, or let out of it.
    const auto keep = [&](bool running) {
        const bool runs = read<std::uint8_t>(one.moby + kMobyState) == how.runs;

        if (how.runs >= 0 && runs != running) {
            start_state(one.moby, running ? how.runs : how.after, behavior);
        }
    };
    const auto paint = [&](bool lit) {
        if (one.lit != lit) {
            one.lit = lit;
            state().mod->moby_material(
                one.moby, OPENRAC_MOBY_MATERIAL_ENERGY_AT(lit ? OPENRAC_MOBY_MATERIAL_ENERGY_TOP : 8),
                lit ? 0xFFFFFFu : kSpecialKinds[one.kind].colour
            );
        }
    };

    // Knocked down, dying or dead; or he is.
    if (!can.goes || (one.full > 0.0 && one.health <= 0.0)
        || hero_health() <= 0) {
        if (charge.busy()) {
            charge.end();

            if (can.goes) {
                keep(false);
            }

            if (how.levels[0] == 0) {
                write<float>(one.moby + kMobyPitch, 0.0f);
            }

            char text[120];
            std::snprintf(
                text, sizeof text, "%s: broken off (%s, state %d/%d)", charge.move().name,
                hero_health() <= 0                          ? "you died"
                : one.full > 0.0 && one.health <= 0.0 ? "it died"
                                                            : "it does something else",
                now, behavior
            );
            state().mod->info(text);
        }

        charge.thrown(1.0 / state().disc->ticks_per_second);
        brace(one, false);
        paint(false);
        return;
    }

    const Place here = place_of(one.moby);
    const float away = flat_distance(here, hero);
    const float to_him = std::atan2(hero.y - here.y, hero.x - here.x);
    const Charge::Do next = charge.step(1.0 / state().disc->ticks_per_second, away);
    Place at = one.from;

    switch (next) {
    case Charge::Do::Nothing:
        brace(one, false);
        paint(false);
        return;
    case Charge::Do::AskWay:
        if (charge.move().flees) {
            if (!can.starts || std::fabs(hero.z - here.z) > kLevelWith || !plan_flight(one, here, hero, to_him)) {
                charge.wait();
                return;
            }

            charge.start();
            one.from = at = here;
            one.turn = read<float>(one.moby + kMobyYaw);
            break;
        }

        look_for_run(here, static_cast<float>(charge.move().far));

        // All the way to him, or not at all.
        if (!can.starts || std::fabs(hero.z - here.z) > kLevelWith
            || static_cast<float>(run_way(here, to_him, static_cast<int>(away), one.floors)) < away - 2.0f) {
            charge.wait();
            return;
        }

        charge.start();

        // Also one that got behind him since.
        if (state().back_ticks <= 0 && out_of_view(here, hero)) {
            warn_back();
        }

        one.from = at = here;
        one.turn = to_him;
        break;
    case Charge::Do::Aim:
        one.turn = to_him;
        break;
    case Charge::Do::Launch: {
        if (charge.move().flees) {
            charge.launch(one.along[static_cast<std::size_t>(one.points - 1)]);
            break;
        }

        look_for_run(at, static_cast<float>(charge.hopping() ? kHop : kRunMost) + 2.0f);

        // To one side and then the other, or whichever there is room on.
        if (charge.hopping()) {
            const float side = charge.hops() % 2 == 0 ? 1.0f : -1.0f;
            const float turn = static_cast<float>(kHopTurn);
            one.turn = to_him + side * turn;
            int room = run_way(at, one.turn, kHop, one.floors);

            if (room < kHop) {
                one.turn = to_him - side * turn;
                room = run_way(at, one.turn, kHop, one.floors);
            }

            charge.launch(room);
            break;
        }

        const int far = run_way(
            at, one.turn, static_cast<int>(std::ceil(away + charge.move().past)), one.floors
        );
        charge.launch(far);
        break;
    }
    case Charge::Do::Hold:
    case Charge::Do::Move:
    case Charge::Do::Land:
    case Charge::Do::Stop:
        break;
    }

    // Round its corners, turning as it goes.
    if (charge.move().flees && charge.phase() != Charge::Phase::Recover) {
        float turn = one.turn;
        on_route(one, charge.phase() == Charge::Phase::Run ? static_cast<float>(charge.run()) : 0.0f, turn);
        one.turn += std::clamp(std::remainder(turn - one.turn, 6.2831853f), -kTurnsTick, kTurnsTick);
    }

    if (next == Charge::Do::Move || next == Charge::Do::Land || next == Charge::Do::Stop) {
        const auto run = static_cast<float>(charge.run());
        const int whole = std::min(static_cast<int>(run), kRunMost - 1);
        const float part = run - static_cast<float>(whole);
        const float floor = one.floors[static_cast<std::size_t>(whole)];
        const float after = static_cast<float>(whole) + 1.0f <= std::ceil(run)
                                ? one.floors[static_cast<std::size_t>(whole) + 1] : floor;
        at.x += run * std::cos(one.turn);
        at.y += run * std::sin(one.turn);
        at.z += floor + part * (after - floor) - one.floors[0];

        if (charge.move().flees) {
            float turn = 0.0f;
            at = on_route(one, run, turn);
        }

        // Into him, unless he is over it.
        if (!charge.hopping() && !charge.move().flees && !charge.struck()
            && flat_distance(at, hero) < static_cast<float>(charge.move().reach)
            && std::fabs(hero.z - at.z) < kRunHigh) {
            charge.strike();
            openrac_hit hit{};
            hit.size = sizeof hit;
            hit.victim = state().mod->api().moby_slot_of(hero_moby());
            hit.attacker = state().mod->api().moby_slot_of(one.moby);
            hit.mask = kBite;
            hit.damage = one.block != 0
                             ? std::max(1.0f, static_cast<float>(read<std::uint8_t>(one.block + kBlockDamage)))
                             : 1.0f;
            // In Going Commando OpenRAC gives the game this as the way it pushes, not the place.
            hit.position[0] = std::cos(one.turn);
            hit.position[1] = std::sin(one.turn);
            hit.position[2] = 1.0f;
            state().mod->api().moby_hit(state().mod->handle(), &hit);
        }

        if (next != Charge::Do::Move) {
            one.from = at;
        }

        if (next == Charge::Do::Stop) {
            char text[120];

            if (charge.move().flees) {
                std::snprintf(
                    text, sizeof text, "flee: ran %.0f, %.0f from you, %d corners%s", charge.run(),
                    flat_distance(at, hero), one.corners, one.by_map ? "" : ", no map"
                );
            } else {
                std::snprintf(
                    text, sizeof text, "%s: %d hops, ran %.0f, %s", charge.move().name, charge.hops(),
                    charge.run(), charge.struck() ? "hit you" : "missed"
                );
            }

            state().mod->info(text);
        }
    }

    brace(one, true);
    paint(charge.lit());
    // Before it gets its breath back.
    keep(charge.phase() != Charge::Phase::Recover);
    put_place(one.moby + kMobyPosition, at);
    write<float>(one.moby + kMobyPitch, static_cast<float>(charge.lean()));
    // It looks at him as it hops.
    write<float>(
        one.moby + kMobyYaw,
        std::remainder((charge.hopping() ? to_him : one.turn) + static_cast<float>(charge.jitter()), 6.2831853f)
    );

    const auto data = read<std::uint32_t>(one.moby + kMobyPvars);

    for (const unsigned level : how.levels) {
        if (level != 0 && in_ram(data + level, 4u)) {
            write<float>(data + level, 0.0f);
        }
    }

    settle(one.moby);
}

void update_charges(const Place& hero) {
    for (State::OneSpecial& one : state().specials) {
        const Charger* how = still_there(one.moby, one.oclass) ? charger(one.oclass) : nullptr;

        if (how == nullptr) {
            continue;
        }

        // Its own code would bring it back to the size of the others.
        const auto info = read<std::uint32_t>(one.moby + kMobyClassInfo);

        if (how->grows > 0.0f && in_ram(info, kClassScale + 4u)) {
            write<float>(
                one.moby + kMobyScale,
                read<float>(info + kClassScale) * how->grows * static_cast<float>(kSpecialKinds[one.kind].size)
            );
        }

        // On Jamming array's small planet it is turned another way, and runs are not over level ground.
        if ((read<std::uint16_t>(one.moby + kMobyFlags) & kFlagOwnAxes) == 0) {
            charge(one, *how, hero);
        }
    }
}

// Where an enemy's health is, 0 when its data has not the usual blocks in its first `bytes`.
std::uint32_t health_block(std::uint32_t moby, std::uint32_t bytes) {
    const auto data = read<std::uint32_t>(moby + kMobyPvars);

    if ((read<std::uint16_t>(moby + kMobyFlags) & kFlagHasBlocks) == 0 || bytes < 4u || !in_ram(data, bytes)) {
        return 0;
    }

    const auto block = read<std::uint32_t>(data);
    return block >= data && block + kBlockDamage + kBlockDamages <= data + bytes ? block : 0u;
}

// Twice a second: one sent that has no health left, but that the game does not take away, is taken away
// here, as a kill. With look_around.
void end_fallen() {
    for (std::size_t i = 0; i < state().sent.size(); ++i) {
        Sent& sent = state().sent[i];

        if (sent.died || !still_there(sent.moby, sent.oclass)) {
            continue;
        }

        const std::uint32_t block = health_block(sent.moby, kPvarsMost);

        if (block == 0) {
            continue;
        }

        const float health = read<float>(block + kBlockHealth);
        sent.alive |= health > 0.0f;
        sent.fallen = sent.alive && health <= 0.0f ? sent.fallen + 1 : 0;

        if (sent.fallen * kLookSeconds < kFallenSeconds) {
            continue;
        }

        sent.died = true;
        state().mod->warn(
            "class " + std::to_string(sent.oclass) + " had no health left but stayed (state "
            + std::to_string(read<std::uint8_t>(sent.moby + kMobyState)) + ", behavior "
            + std::to_string(read<std::uint8_t>(sent.moby + kMobyBehavior)) + "): taken away"
        );

        if (first_death(sent.moby)) {
            enemy_hit(sent.moby);
            drop_for(sent.moby);
            state().director.killed();
            state().pacer.killed();
            refresh_values();
        }

        const auto first = read<std::uint32_t>(at(state().disc->moby_table));
        state().mod->api().moby_kill(
            state().mod->handle(), static_cast<int>((sent.moby - first) / kMobyBytes)
        );
    }
}

// Those sent that would stay where they came come to Ratchet instead: where they walk to with nobody in
// sight is kept at him. Twice a second, with look_around.
void lead_sent(const Place& hero) {
    for (const Sent& sent : state().sent) {
        if (sent.lead != 0 && !sent.follow.led() && still_there(sent.moby, sent.oclass)
            && std::fabs(read<float>(sent.moby + kMobyPosition + 8u) - hero.z) < kLevelWith) {
            put_place(read<std::uint32_t>(sent.moby + kMobyPvars) + sent.lead, hero);
        }
    }
}

// The way from `here` to him, by the map or else by his trail.
struct Route {
    MapPoint corner;
    float left = 0.0f;
    bool clear = false;  // Nothing stands between.
    bool by_trail = false;
};

bool find_route(const Place& here, const Place& hero, Route& out) {
    auto& s = state();

    if (s.map >= 0) {
        const auto& map = s.maps[static_cast<std::size_t>(s.map)];
        const int his = map.nearest({hero.x, hero.y, hero.z});
        // Not a square on the other side of the wall it stands at.
        look_for_run(here, 4.0f);
        const int own = map.nearest({here.x, here.y, here.z}, [&](const MapPoint& there) {
            const float a[3] = {here.x, here.y, here.z + kEyeHeight}, b[3] = {there.x, there.y, there.z + kEyeHeight};
            float along = 0.0f;
            return first_on_line(s.ground.data(), s.solids, a, b, along) == nullptr;
        });

        if (his >= 0 && own >= 0) {
            if (s.him_map != s.map || s.him_cell != his) {
                s.him_map = s.map;
                s.him_cell = his;
                s.him_walks.from(map, his, kNoWay, [](int, float) { return true; });
            }

            if (s.him_walks.to(own) < kNoWay) {
                out = {map.point(next_corner(map, s.him_walks, own, kCornerMost)), s.him_walks.to(own), map.straight(own, his), false};
                return true;
            }
        }
    }

    const int his = s.trails.under({hero.x, hero.y, hero.z});
    const int own = s.trails.nearest({here.x, here.y, here.z}, kTrailReach, kTrailLevel);

    if (his < 0 || own < 0) {
        return false;
    }

    if (s.him_point != his || s.him_ticks <= 0) {
        s.him_point = his;
        s.him_ticks = ticks(1.0);
        s.him_trail.from(s.trails, his, kLeadFar * 2.0f);
    }

    if (!(s.him_trail.to(own) < kNoWay)) {
        return false;
    }

    // On to the first point that is not under its feet, each way looked at as it is now.
    look_for_run(here, kTrailGap + kTrailReach + 2.0f);
    int to = own;

    while (s.him_trail.before(to) >= 0 && Trails::flat(s.trails.point(to).at, {here.x, here.y, here.z}) < kTrailStep) {
        const int next = s.him_trail.before(to);

        if (!check_way(to, next)) {
            s.him_point = -1;  // Another way, the next time.
            return false;
        }

        to = next;
    }

    out = {s.trails.point(to).at, s.him_trail.to(own), false, true};
    return true;
}

// The way to a place at his side, for the one that goes there; false when there is none. A new map has a new place.
bool find_side(const Place& here, const Place& hero, Route& out) {
    auto& s = state();

    if (s.map < 0) {
        return false;
    }

    const auto& map = s.maps[static_cast<std::size_t>(s.map)];
    Route ahead;  // Which also sees to him_walks.

    if (!find_route(here, hero, ahead) || ahead.by_trail) {
        return false;
    }

    const int own = map.nearest({here.x, here.y, here.z});

    if (s.side_map != s.map) {
        const MapPoint him{hero.x, hero.y, hero.z}, self{here.x, here.y, here.z};
        const int cell = side_cell(map, s.him_walks, him, self, s.side_first);

        if (cell < 0) {
            return false;
        }

        s.side_map = s.map;
        s.side_walks.from(map, cell, kSideFar * 2.0f, [&](int at, float) { return s.him_walks.to(at) >= kSideKeep; });
    }

    if (own < 0 || !(s.side_walks.to(own) < kNoWay)) {
        return false;
    }

    out = {map.point(next_corner(map, s.side_walks, own, kCornerMost)), s.side_walks.to(own), false, false};
    out.clear = out.left <= kSideThere;
    return true;
}

// It goes by its own code again, in the state its kind goes on with.
void stop_leading(Sent& sent, const Steer& how) {
    if (sent.side) {
        sent.side = false;
        sent.sided = true;
        state().sider = 0;
        state().side_first = -state().side_first;
        state().side_wait = ticks(kSideAgain);
    }

    if (!still_there(sent.moby, sent.oclass)) {
        return;
    }

    if (how.ends != 0) {
        write<std::int32_t>(read<std::uint32_t>(sent.moby + kMobyPvars) + how.ends, 0);
    }

    if (how.after >= 0 && read<std::uint8_t>(sent.moby + kMobyState) == how.state) {
        start_state(sent.moby, how.after, how.behavior);
    }
}

// On towards its corner: this tick of it.
void lead_on(const Sent& sent, const Steer& how) {
    const auto data = read<std::uint32_t>(sent.moby + kMobyPvars);

    if (how.state >= 0) {
        if (read<std::uint8_t>(sent.moby + kMobyState) != how.state
            || read<std::uint8_t>(sent.moby + kMobyBehavior) != how.behavior) {
            start_state(sent.moby, how.state, how.behavior);
        }

        write<std::uint16_t>(sent.moby + kMobyStateTime, 1);  // Or it would stop for a rest.
    }

    if (how.seq >= 0 && read<std::uint8_t>(sent.moby + kMobyNextSeq) != how.seq) {
        fresh_pose(sent.moby, how.seq);
    }

    for (const std::uint32_t at : how.holds) {
        if (at != 0) {
            write<std::int32_t>(data + at, std::max(read<std::int32_t>(data + at), kHeldFrames));
        }
    }

    for (const std::uint32_t goal : how.goals) {
        if (goal != 0) {
            put_place(data + goal, {sent.corner.x, sent.corner.y, sent.corner.z});
        }
    }
}

void tell_route(const Sent& sent, const char* what, double took, float away) {
    if (++state().routes_told > kRoutesTold) {
        return;
    }

    char text[140];

    if (took > 0.0) {
        std::snprintf(text, sizeof text, "route: class %d %s after %.1f s, %.0f from you", sent.oclass, what, took, away);
    } else {
        std::snprintf(text, sizeof text, "route: class %d %s, %.0f from you", sent.oclass, what, away);
    }

    state().mod->info(text);
}

// Each tick: those sent that their own code can't bring to him, for a wall or for any other reason, are led: the
// place they walk to becomes the next corner of the way.
void lead_enemies(const Place& hero) {
    auto& s = state();
    const int every = ticks(kLeadEach);
    const double tick = 1.0 / s.disc->ticks_per_second;
    s.him_ticks -= s.him_ticks > 0;
    ++s.lead_turn;
    s.side_wait -= s.side_wait > 0;
    const bool sides = s.director.tier() >= kSideTier;

    // The one that went round is gone, or no longer looked at.
    if (s.sider != 0 && std::none_of(s.sent.begin(), s.sent.end(), [&](const Sent& one) {
            return one.side && one.moby == s.sider && !one.died && still_there(one.moby, one.oclass);
        })) {
        s.sider = 0;
    }


    for (std::size_t i = 0; i < s.sent.size(); ++i) {
        Sent& sent = s.sent[i];
        const Steer* how = sent.freed && !sent.died ? steer(sent.oclass) : nullptr;

        if (how == nullptr) {
            continue;
        }

        if (!s.navigation || s.dead || hero_health() <= 0 || !still_there(sent.moby, sent.oclass)
            || (read<std::uint16_t>(sent.moby + kMobyFlags) & kFlagOwnAxes) != 0) {
            if (sent.follow.led()) {
                stop_leading(sent, *how);
            }

            if (sent.follow.wants()) {
                sent.follow.end(kOnItsOwn);
            }

            continue;
        }

        // Not as it makes a move of its own, and not one that runs from him.
        const State::OneSpecial* special = special_at(sent.moby);

        if ((special != nullptr && (special->charge.busy() || special->charge.move().flees))
            || !may_lead(sent.oclass, read<std::uint8_t>(sent.moby + kMobyState), read<std::uint8_t>(sent.moby + kMobyBehavior))) {
            continue;
        }

        const Place here = place_of(sent.moby);
        const float away = flat_distance(here, hero);
        const bool turn = (s.lead_turn + static_cast<int>(i) * 5) % every == 0;
        const bool was_led = sent.follow.led(), wanted = sent.follow.wants();
        const double took = sent.follow.time();
        sent.follow.step(tick, away);

        if (turn && sent.follow.looks() && away <= kLeadFar) {
            if (sent.follow.stuck()) {
                sent.follow.ask(false);
            } else if (away <= static_cast<float>(kRunMost)) {
                look_for_run({0.5f * (here.x + hero.x), 0.5f * (here.y + hero.y), 0.5f * (here.z + hero.z)},
                             0.5f * away + 2.0f, 0.5f * std::fabs(here.z - hero.z) + kLevelWith + 3.0f);
                Place floor = hero;
                int surface = -1;

                // He may be in the air, or on nothing.
                if (floor_at(floor, kLevelWith, surface)
                    && stretch({here.x, here.y, here.z}, {floor.x, floor.y, floor.z}) == Stretch::Shut) {
                    sent.follow.ask(true);
                }
            }
        }

        // On Harder and up one at a time that could come straight goes round to his side first.
        if (sides && !sent.sided && !sent.follow.wants() && away >= kSideNear && away <= kSideFar) {
            s.route_wanted = std::max(s.route_wanted, ticks(1.0));
            Route route;
            s.side_map = turn && s.sider == 0 && s.side_wait == 0 ? -1 : s.side_map;

            if (turn && s.sider == 0 && s.side_wait == 0 && sent.follow.looks() && find_side(here, hero, route)) {
                sent.side = true;
                s.sider = sent.moby;
                sent.corner = route.corner;
                sent.follow.ask(true);
                sent.follow.lead(route.left);
                tell_route(sent, "led round to your side", 0.0, away);
                lead_on(sent, *how);
                continue;
            }
        }

        if (sent.follow.wants()) {
            s.route_wanted = ticks(3.0);

            if (turn) {
                Route route;
                const bool found = sent.side ? find_side(here, hero, route) : find_route(here, hero, route);

                if (found && !sent.follow.led()) {
                    sent.follow.lead(route.left);
                }

                if (found && sent.follow.led()) {
                    sent.corner = route.corner;
                    sent.by_trail = route.by_trail;
                    sent.follow.on(every * tick, route.left, route.clear);
                } else if (sent.follow.led()) {
                    sent.follow.on(every * tick, 1e9f, false);  // None just now: on to the last corner for a while.
                }
            }
        }

        if (sent.side && (sent.follow.time() > kSideMost || away < kFights)) {
            sent.follow.end(kOnItsOwn);
        }

        if (was_led && !sent.follow.led()) {
            stop_leading(sent, *how);
        }

        if (!was_led && sent.follow.led()) {
            tell_route(sent, sent.by_trail ? "led, by your trail" : "led, by the map", 0.0, away);
        } else if (wanted && !sent.follow.wants() && (was_led || sent.follow.gave_up())) {
            tell_route(sent, !was_led ? "found no way" : sent.follow.gave_up() ? "given up" : "let go", took, away);
        }

        if (!sent.follow.led()) {
            continue;
        }

        lead_on(sent, *how);
    }
}

// Keeps a Protopet at him, and lets it do what it was about to do. The steps of its chase are its own.
void hunt_pet(Sent& sent, std::uint32_t data, float far, float up) {
    const std::uint32_t moby = sent.moby;
    const std::uint32_t blocked = data + 0x180u;
    const bool waits = read<std::uint8_t>(moby + kMobyCommand) == 1;
    const Pet next = pet(read<std::uint8_t>(moby + kMobyState), read<std::uint8_t>(moby + kMobyStateBefore),
                         read<std::int32_t>(blocked), sent.waited, far, up);

    // After five seconds against a wall it would end itself.
    if (read<std::int32_t>(blocked) > 240) {
        write<std::int32_t>(blocked, kPetBlocked);
    }

    if (next.state < 0) {
        return;
    }

    if (next.anew) {
        start_state(moby, next.state, read<std::uint8_t>(moby + kMobyBehavior));
        // What it goes back to.
        write<std::uint8_t>(moby + kMobyStateBefore, 12);
        sent.waited = 0;
        return;
    }

    write<std::uint8_t>(moby + kMobyState, static_cast<std::uint8_t>(next.state));
    write<std::uint8_t>(
        moby + kMobyStateBits, static_cast<std::uint8_t>(read<std::uint8_t>(moby + kMobyStateBits) | kStateStarted)
    );
    sent.waited = waits ? sent.waited + 1 : 0;
}

// Takes one that does not move by itself nearer to him: over the floor, to a wall or an edge, and round it as far as a
// turn of 50 degrees does.
void carry(Sent& sent, const Place& here, const Place& hero, float away) {
    const float step = kCarriedSpeed / static_cast<float>(state().disc->ticks_per_second);

    if (sent.carry <= 0) {
        // Not each tick, also when there is no way.
        sent.carry = ticks(0.3);
        sent.turn = -100.0f;

        if (away > kCarriedTo) {
            std::array<float, kRunMost + 1> floors{};
            const float to_him = std::atan2(hero.y - here.y, hero.x - here.x);
            look_for_run(here, 4.0f);

            for (const float aside : {0.0f, 0.87f, -0.87f}) {
                if (run_way(here, to_him + aside, 2, floors) == 2) {
                    sent.turn = to_him + aside;
                    sent.rise = 0.5f * (floors[2] - floors[0]);
                    break;
                }
            }
        }
    }

    --sent.carry;

    if (sent.turn > -99.0f) {
        put_place(sent.moby + kMobyPosition, {here.x + step * std::cos(sent.turn), here.y + step * std::sin(sent.turn),
                                              here.z + step * sent.rise});
        settle(sent.moby);
    }
}

// Every tick: those let go of their ground that see nobody without it are kept at Ratchet (hunt).
void hunt_sent(const Place& hero) {
    if (state().dead || hero_health() <= 0) {
        return;
    }

    for (Sent& sent : state().sent) {
        if (!sent.freed || sent.died || !still_there(sent.moby, sent.oclass)) {
            continue;
        }

        const auto data = read<std::uint32_t>(sent.moby + kMobyPvars);
        const std::uint32_t bytes = freed(sent.oclass)->bytes;
        const std::uint32_t block = health_block(sent.moby, bytes);

        if (block == 0 || !(read<float>(block + kBlockHealth) > 0.0f)) {
            continue;
        }

        const Place now = place_of(sent.moby);

        if (sent.oclass == 2921) {
            hunt_pet(sent, data, flat_distance(now, hero), now.z - hero.z);
            continue;
        }

        if (carried(sent.oclass)) {
            carry(sent, now, hero, flat_distance(now, hero));
        }

        const Hunt next = hunt(sent.oclass, read<std::uint8_t>(sent.moby + kMobyState),
                               read<std::uint8_t>(sent.moby + kMobyBehavior), flat_distance(now, hero),
                               now.z - hero.z, read<std::uint16_t>(sent.moby + kMobyStateTime));

        if (next.state >= 0) {
            start_state(sent.moby, next.state, next.behavior);
        } else if (next.behavior >= 0) {
            write<std::uint8_t>(sent.moby + kMobyBehavior, static_cast<std::uint8_t>(next.behavior));
        }

        if (next.timer != 0 && next.word) {
            write<std::int32_t>(data + next.timer, next.frames);
        } else if (next.timer != 0) {
            write<std::int16_t>(data + next.timer, static_cast<std::int16_t>(next.frames));
        }
    }
}

// Every tick: one sent whose pose can't be its class's would crash the game at its next change of animation.
// It starts the animation it is in anew, and the log says what was wrong.
void mend_poses() {
    for (Sent& sent : state().sent) {
        if (!still_there(sent.moby, sent.oclass) || good_pose(sent.moby, kMobyFrameAt)
            || !good_pose(sent.moby, kMobyNextFrameAt)) {
            continue;
        }

        if (!sent.mended) {
            sent.mended = true;
            const auto frame = read<std::uint32_t>(sent.moby + kMobyFrameAt);
            const bool there = in_ram(frame, kPoseHead);
            char text[200];
            std::snprintf(
                text, sizeof text, "pose: class %d had a broken one, mended: animation %d to %d, frame %d at 0x%X (size %d, %d, %d), "
                "state %d/%d",
                sent.oclass, read<std::uint8_t>(sent.moby + kMobySeq), read<std::uint8_t>(sent.moby + kMobyNextSeq),
                read<std::uint8_t>(sent.moby + kMobyFrame), static_cast<unsigned>(frame),
                there ? read<std::int16_t>(frame + 6u) : 0, there ? read<std::int16_t>(frame + 10u) : 0,
                there ? read<std::int16_t>(frame + 14u) : 0, read<std::uint8_t>(sent.moby + kMobyState),
                read<std::uint8_t>(sent.moby + kMobyBehavior)
            );
            state().mod->warn(text);
        }

        fresh_pose(sent.moby, -1);
    }
}

void report_sent(const Place& hero) {
    for (Sent& sent : state().sent) {
        if (sent.ticks <= 0) {
            continue;
        }

        const bool there = still_there(sent.moby, sent.oclass);

        if (there) {
            sent.stirred |= read<std::uint8_t>(sent.moby + kMobyState) != sent.state;
            sent.last = place_of(sent.moby);
            sent.far = flat_distance(sent.last, hero);
        }

        if (--sent.ticks > 0) {
            continue;
        }

        Report report;
        report.there = there;
        report.hurt = sent.hurt;
        report.hit = sent.hit;
        report.stirred = sent.stirred;
        report.before = sent.before;
        report.went = flat_distance(sent.last, sent.from);
        report.now = sent.far;
        const float fell = std::max(0.0f, sent.from.z - sent.last.z);

        const Outcome outcome = judge(report);

        if (!sent.near) {
            state().far_tallies.add(sent.oclass, outcome);

            if (state().far_tallies.roams(sent.oclass)) {
                for (Reserve& reserve : state().reserves) {
                    reserve.bound &= reserve.pieces[0].oclass != sent.oclass;
                }
            }

            state().mod->info(
                "wave: class " + std::to_string(sent.oclass) + " from far off " + outcome_name(outcome)
                + " within 10 s"
            );
            continue;
        }

        const Tallies::Tally* tally = state().tallies.add(sent.oclass, outcome);

        if (tally == nullptr) {
            continue;
        }

        char text[300];
        std::snprintf(
            text, sizeof text,
            "wave: class %d %s within 10 s (%s, went %.0f, %.0f down, %.0f from you); so far %d fought, %d came "
            "at you, %d shot first, %d did something else, %d stood, %d vanished%s",
            sent.oclass, outcome_name(outcome), report.there ? "there" : "gone", report.went, fell, report.now,
            tally->count(Outcome::Fought), tally->count(Outcome::Closed), tally->count(Outcome::Shot), tally->count(Outcome::Other),
            tally->count(Outcome::Stood), tally->count(Outcome::Vanished),
            tally->given_up() ? ": not sent any more" : ""
        );
        state().mod->info(text);
    }
}

// Says once why the wave that is due does not come, when it is for want of enemies: `none`.
void tell_none(const Place& hero, bool none) {
    if (state().pacer.phase() != Pacer::Phase::Build || state().pacer.wait() > 0.0) {
        state().told_none = false;
        return;
    }

    if (!none || state().told_none) {
        return;
    }

    state().told_none = true;
    int bound = 0;
    float least = 1e9f;

    for (const Reserve& reserve : state().reserves) {
        bound += reserve.bound;
        least = std::min(least, flat_distance(reserve.home, hero));
    }

    char text[200];
    std::snprintf(
        text, sizeof text,
        "wave: due, but nobody can come: %d held in the level, %d of them keep to their ground",
        static_cast<int>(state().reserves.size()), bound
    );
    std::string line = text;

    if (!state().reserves.empty()) {
        std::snprintf(text, sizeof text, "; the nearest belongs %.0f away", least);
        line += text;
    }

    state().mod->info(line);
}

void update_waves() {
    if (state().incoming_ticks > 0) {
        --state().incoming_ticks;
    }

    state().back_ticks -= state().back_ticks > 0;
    state().back_wait -= state().back_wait > 0;

    for (State::Dead& dead : state().dead_now) {
        dead.ticks -= dead.ticks > 0;
    }

    auto& specials = state().specials;
    specials.erase(
        std::remove_if(
            specials.begin(), specials.end(),
            [](const State::OneSpecial& one) { return !still_there(one.moby, one.oclass); }
        ),
        specials.end()
    );

    update_bar();

    // One the level woke or took away meanwhile, whole or in part.
    auto& reserves = state().reserves;
    reserves.erase(
        std::remove_if(
            reserves.begin(), reserves.end(),
            [](const Reserve& reserve) {
                if (whole(reserve)) {
                    return false;
                }

                discard(reserve);
                return true;
            }
        ),
        reserves.end()
    );

    for (const Reserve& reserve : reserves) {
        for (const Reserve::Piece& piece : reserve.pieces) {
            if ((read<std::uint16_t>(piece.moby + kMobyFlags) & kFlagNoUpdate) == 0) {
                hold(piece);
            }
        }
    }

    if (!state().waves || in_space()) {
        return;
    }

    const std::uint32_t moby = hero_moby();

    if (!in_ram(moby, kMobyBytes)) {
        return;
    }

    const Place hero = place_of(moby);
    update_trail(hero);
    {
        const auto since = std::chrono::steady_clock::now();
        lead_enemies(hero);
        state().lead_worst = std::max(
            state().lead_worst,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count()
        );
    }

    update_map(hero);
    update_charges(hero);
    hunt_sent(hero);
    mend_poses();
    report_sent(hero);

    if (look_around(hero)) {
        lead_sent(hero);
        end_fallen();
    }

    state().pace_chance = std::fmod(state().pace_chance + 0.6180339887, 1.0);

    Pacer::Now now;
    now.engaged = state().engaged;
    now.chance = state().pace_chance;
    now.level = state().director.level();
    now.strength = state().director.settings().strength;
    now.rate = state().wave_rate;
    now.health = static_cast<double>(hero_health())
                 / std::max(1, read<std::int32_t>(at(state().disc->max_health)));
    const bool open = !state().dead && moby_class(moby) != kClankHeroClass && !arena_fights();

    // Between waves, and while nobody fights him: it takes longer than a tick should.
    if (--state().top_up_ticks <= 0 && open && state().engaged == 0 && state().pacer.phase() != Pacer::Phase::Wave
        && static_cast<int>(state().reserves.size()) <= kReservesMost - kTopUp && state().top_up_failed < kTopUpTries) {
        top_up(hero);
    }

    now.ready = open && nearest_reserve(hero) >= 0;

    // Asked for, and can't come: says why, once.
    if (state().asked_wave && !now.ready && !state().told_asked
        && state().pacer.phase() != Pacer::Phase::Wave) {
        state().told_asked = true;
        tell(
            std::string("The wave waits: ")
            + (state().dead                               ? "you are dead."
               : moby_class(moby) == kClankHeroClass      ? "none come while you play as Clank."
               : arena_fights()                           ? "none come in an arena challenge."
                                                          : "nobody is left for it just now.")
        );
    }

    tell_none(hero, open && !now.ready && now.level > Pacer::kNoWaves);

    if (state().pacer.phase() == Pacer::Phase::Wave) {
        const auto first = state().sent.size()
                           - std::min<std::size_t>(
                               state().sent.size(), static_cast<std::size_t>(state().pacer.sent())
                           );

        for (std::size_t i = first; i < state().sent.size(); ++i) {
            now.alive += still_there(state().sent[i].moby, state().sent[i].oclass);
        }
    }

    const Pacer::Phase before = state().pacer.phase();
    const double spent = state().pacer.spent();
    const bool fresh = before != Pacer::Phase::Wave;
    const bool due = state().pacer.step(1.0 / state().disc->ticks_per_second, now);

    if (state().pacer.phase() != before) {
        static const char* const kPhases[] = {"build-up", "wave", "rest"};
        char text[160];
        std::snprintf(
            text, sizeof text, "pace: %s after %.0f s of %s (%d enemies engaged, tension %.2f, health %.0f%%)",
            kPhases[static_cast<int>(state().pacer.phase())], spent, kPhases[static_cast<int>(before)],
            now.engaged, state().pacer.tension(), 100.0 * now.health
        );
        state().mod->info(text);
    }

    if (before == Pacer::Phase::Wave && state().pacer.phase() != before) {
        state().asked_wave = false;
    }

    // A wave starts: with a special one, or not.
    if (due && fresh) {
        const double first = roll();
        state().next_special =
            state().special_due ? state().asked_special
            : state().special_on
                ? special_for(now.level, now.health, ammo_reserve(), first, roll())
                : -1;
        state().special_due = false;
    }

    if (!due) {
        state().sending = false;
        return;
    }

    if (!state().sending) {
        state().sending = true;
        state().spot_try = 0;
        state().trail_try = 0;
        state().refused = {};
        state().told_floor = false;
    }

    if (send_one(hero)) {
        state().sending = false;
    }
}

std::string live_text() {
    const Values& v = state().values;
    char text[300];
    std::snprintf(
        text, sizeof text,
        "DDS %+.2f %s%s | enemy dmg x%.2f hp x%.2f | guns x%.2f | ammo use x%.2f pickup x%.2f | "
        "enemies %+d%% | wave %s %.0fs, %d held | fight %d, tension %.1f",
        state().director.level(), tier_name(state().shown_tier),
        state().choice != 0 ? " (fixed)" : "", v.enemy_damage, v.enemy_health,
        v.gun_damage, v.ammo_use, v.ammo_pickup,
        static_cast<int>(std::lround(100.0 * (v.extra_enemies - v.fewer_enemies))),
        !state().waves                                        ? "off"
        : state().pacer.phase() == Pacer::Phase::Wave         ? "NOW"
        : state().pacer.phase() == Pacer::Phase::Rest         ? "rest"
                                                              : "in",
        state().pacer.wait(), static_cast<int>(state().reserves.size()), state().engaged,
        state().pacer.tension()
    );
    return text;
}

void update_display() {
    const int before = state().shown_tier;
    const int tier = state().director.tier();
    state().shown_tier = tier;

    if (state().display == Display::Live) {
        if (--state().live_ticks <= 0) {
            state().live_ticks = ticks(kLiveSeconds);
            state().mod->play_notice(live_text());
        }

        return;
    }

    if (tier != before) {
        state().mod->info(std::string("difficulty: ") + tier_name(tier));

        if (state().display == Display::Changes) {
            state().mod->play_notice(std::string("Difficulty: ") + tier_name(tier));
            state().notice_ticks = ticks(kNoticeSeconds);
        }
    } else if (state().notice_ticks > 0 && --state().notice_ticks == 0) {
        state().mod->play_notice("");
    }
}

bool rank_waits() {
    return state().incoming_ticks > 0 && state().bar.on();
}

void update_rank() {
    // It waits while a special enemy is announced: the health bar takes its room.
    if (state().rank_ticks > 0 && !rank_waits()) {
        --state().rank_ticks;
    }

    const int before = state().rank;
    const int rank = rank_for(state().director.form(), before);

    if (rank == before) {
        return;
    }

    state().rank = rank;
    state().rank_move = before < 0 ? 0 : rank > before ? 1 : -1;
    state().rank_ticks = ticks(kRankSeconds);
    state().mod->info(std::string("rank: ") + kRanks[rank].name);
}

// One line of the overlay in the middle of the picture, with a shadow, made to fit across it.
void draw_line(
    const openrac_overlay& o, float y, float height, std::uint32_t rgb, double alpha,
    const char* text
) {
    constexpr float kWidth = 512.0f, kMost = 470.0f;
    const float wide = o.text_width(o.context, height, text);

    if (wide > kMost) {
        height *= kMost / wide;
    }

    const float x = (kWidth - std::min(wide, kMost)) / 2.0f;
    const auto a = static_cast<std::uint32_t>(std::lround(255.0 * std::clamp(alpha, 0.0, 1.0)));
    const float off = std::max(1.0f, height / 14.0f);
    o.text(o.context, x + off, y + off, height, a * 3 / 4, text);
    o.text(o.context, x, y, height, rgb << 8 | a, text);
}

// The rank over the game: a message when it changes, and with Always its name in the corner.
void draw_rank(void*, const openrac_overlay* overlay) {
    if (g_state == nullptr || overlay == nullptr
        || overlay->size < offsetof(openrac_overlay, text_width) + sizeof(void*)) {
        return;
    }

    const State& s = state();

    if (s.incoming_ticks > 0 && s.mod->loaded_level() >= 0) {
        const double left = s.incoming_ticks / static_cast<double>(s.disc->ticks_per_second);
        const double whole = s.shown_special >= 0 ? kSpecialSeconds : kIncomingSeconds;
        const double alpha = std::min(left, whole - left) / kFadeSeconds;

        if (s.shown_special >= 0) {
            const SpecialKind& special = kSpecialKinds[s.shown_special];
            draw_line(*overlay, 126.0f, 11.0f, 0xFFFFFF, alpha, "INCOMING!");
            draw_line(*overlay, 139.0f, 24.0f, special.colour, alpha, special.name);
            draw_line(*overlay, 167.0f, 12.0f, 0xFFFFFF, alpha, special.quip);
        } else {
            draw_line(*overlay, 130.0f, 20.0f, 0xFF5A3C, alpha, "INCOMING!");
        }
    }

    if (s.back_ticks > 0 && s.mod->loaded_level() >= 0) {
        const double left = s.back_ticks / static_cast<double>(s.disc->ticks_per_second);
        const double alpha = std::min(left / kFadeSeconds, (kBackSeconds - left) / kBackIn);
        draw_line(*overlay, 186.0f, 15.0f, 0xFF5A3C, alpha, "WATCH YOUR BACK!");
    }

    if (s.mod->loaded_level() >= 0) {
        draw_health_bar(*overlay, s.bar, openrac::overlay_has_images(overlay) ? s.white : 0);
    }

    if (s.rank_shown == RankShown::Off || s.rank < 0 || s.mod->loaded_level() < 0 || in_space()) {
        return;
    }

    const Rank& rank = kRanks[s.rank];

    if (s.rank_ticks > 0) {
        const double left = s.rank_ticks / static_cast<double>(s.disc->ticks_per_second);
        const double alpha = std::min(left, kRankSeconds - left) / kFadeSeconds;
        const char* head =
            s.rank_move > 0 ? "RANK UP!" : s.rank_move < 0 ? "RANK DOWN..." : "YOUR RANK";
        // Under the game's health panel, and under a special enemy's bar.
        const float y = s.bar.on() ? 108.0f : 68.0f;

        if (!rank_waits()) {
            draw_line(*overlay, y, 11.0f, 0xFFFFFF, alpha, head);
            draw_line(*overlay, y + 13.0f, 28.0f, rank.colour, alpha, rank.name);
            draw_line(*overlay, y + 45.0f, 12.0f, 0xFFFFFF, alpha, rank.quip);
        }
    } else if (s.rank_shown == RankShown::Always) {
        overlay->text(overlay->context, 21.0f, 425.0f, 12.0f, 0x000000C0, rank.name);
        overlay->text(overlay->context, 20.0f, 424.0f, 12.0f, rank.colour << 8 | 0xE0, rank.name);
    }
}

// Keeps the level with the save, so loading one brings back the difficulty it had.
void keep_level() {
    if (--state().save_ticks > 0) {
        return;
    }

    state().save_ticks = ticks(kSaveSeconds);

    if (std::fabs(state().director.own_level() - state().saved_level) >= kSaveChange) {
        state().saved_level = state().director.own_level();
        state().mod->save_data_set(encode_level(state().saved_level));
    }
}

void on_frame() {
    const int phase = state().mod->play_status().phase;

    // At the title: whatever is loaded next is no death.
    if (phase == OPENRAC_PLAY_FRONT_END) {
        state().played_level = -1;
    }

    if (phase != OPENRAC_PLAY_PLAYING || state().mod->loaded_level() < 0) {
        if (state().was_playing) {
            keep_trail();
        }

        state().was_playing = false;
        return;
    }

    if (!in_space()) {
        const std::int32_t health = hero_health();

        // Down to nothing with no hit (a fall, a crusher).
        if (health <= 0 && state().health > 0) {
            count_death(false);
        } else if (health > 0) {
            state().dead = false;
        }

        state().health = health;
        scale_pickups(state().was_playing);
    }

    state().was_playing = true;
    refresh_values();
    set_rounds();
    update_waves();
    update_display();
    update_rank();
    keep_level();
}

// ---- Load ----

void read_settings() {
    const openrac::Mod& mod = *state().mod;
    Settings s;
    const std::string style = mod.setting<std::string>("style");
    const std::string pace = mod.setting<std::string>("pace");
    const std::string display = mod.setting<std::string>("display");
    s.style = style == "relaxed" ? Style::Relaxed : style == "tough" ? Style::Tough : Style::Balanced;
    s.pace = pace == "slow" ? Pace::Slow : pace == "fast" ? Pace::Fast : Pace::Normal;
    s.strength = std::clamp(mod.setting<double>("strength"), 0.25, 2.0);
    s.allow_easier = mod.setting<bool>("allow_easier");
    s.allow_harder = mod.setting<bool>("allow_harder");
    s.enemy_strength = mod.setting<bool>("enemy_strength");
    s.gun_power = mod.setting<bool>("gun_power");
    s.ammo = mod.setting<bool>("ammo");
    s.enemy_count = mod.setting<bool>("enemy_count");
    const std::string difficulty = mod.setting<std::string>("difficulty");
    state().choice = 0;

    for (std::uint32_t i = 0; i < kChoiceCount; ++i) {
        if (difficulty == kChoices[i].value) {
            state().choice = i;
        }
    }

    s.fixed = state().choice != 0;
    s.fixed_level = kChoices[state().choice].level;
    const std::string waves = mod.setting<std::string>("waves");
    state().waves = waves != "off";
    state().wave_rate = waves == "rare" ? 1.6 : waves == "often" ? 0.6 : 1.0;
    state().arenas = mod.setting<bool>("arenas");
    state().special_on = mod.setting<bool>("specials");
    state().drops = mod.setting<bool>("drops");
    state().navigation = mod.setting<bool>("navigation");
    state().all_enemies = mod.setting<std::string>("enemy_reach") == "all";
    state().director.configure(s);
    const std::string rank = mod.setting<std::string>("rank");
    state().rank_shown = rank == "off"      ? RankShown::Off
                         : rank == "always" ? RankShown::Always
                                            : RankShown::Changes;
    state().display =
        display == "changes" ? Display::Changes : display == "live" ? Display::Live : Display::Off;
}

void show_choice() {
    const char* names[kChoiceCount];

    for (std::uint32_t i = 0; i < kChoiceCount; ++i) {
        names[i] = kChoices[i].name;
    }

    if (state().mod->menu_choice(kActionDifficulty, names, kChoiceCount, state().choice)) {
        state().shown_choice = state().choice;
    }
}

// The difficulty chosen in the menu, kept as the mod's setting so the next start has it too.
void choose(std::uint32_t choice) {
    if (choice >= kChoiceCount || choice == state().choice) {
        return;
    }

    openrac::Mod& mod = *state().mod;

    if (!mod.set_setting("difficulty", std::string(kChoices[choice].value))) {
        mod.warn("the difficulty chosen in the menu was refused");
        return;
    }

    read_settings();
    refresh_values();
    state().shown_tier = state().director.tier();
    state().live_ticks = 0;
    mod.info(std::string("difficulty chosen: ") + kChoices[choice].name);

    if (mod.play_status().phase == OPENRAC_PLAY_PLAYING && state().display != Display::Live) {
        mod.play_notice(
            std::string("Difficulty: ") + kChoices[choice].name
            + ". Enemy numbers follow at the next level or respawn."
        );
        state().notice_ticks = ticks(kChosenSeconds);
    }
}

// A wave from the menu.
void ask_wave() {
    // None left: more now, if there can be.
    if (state().waves && !in_space() && state().reserves.empty() && in_ram(hero_moby(), kMobyBytes) && !arena_fights()) {
        top_up(place_of(hero_moby()));
    }

    const char* never = !state().waves                 ? "Waves are off in the mod's settings."
                        : in_space()                   ? "No waves in ship levels."
                        : state().reserves.empty() && !state().sent.empty()
                            ? "No enemies left for a wave: all that can be copied are dead or fighting."
                        : state().reserves.empty()     ? "This level has no enemies that can come in a wave."
                                                       : nullptr;

    if (never != nullptr) {
        state().special_due = false;
        tell(never);
        return;
    }

    state().pacer.ask();
    state().asked_wave = true;
    state().told_asked = false;
    const std::uint32_t moby = hero_moby();
    int near = 0;
    float least = 1e9f;

    if (in_ram(moby, kMobyBytes)) {
        const Place hero = place_of(moby);

        for (const Reserve& reserve : state().reserves) {
            near += in_reach(reserve, hero);
            least = std::min(least, flat_distance(reserve.home, hero));
        }
    }

    char text[160];
    std::snprintf(
        text, sizeof text, "wave asked for: %d held back in this level, %d of them in reach, the nearest belongs %.0f away",
        static_cast<int>(state().reserves.size()), near, least
    );
    state().mod->info(text);
}

void on_tick_boundary() {
    bool chosen = false;

    while (const std::uint32_t action = state().mod->take_developer_menu_action()) {
        chosen |= action == kActionDifficulty;

        if (action == kActionSpecial) {
            state().asked_special = (state().asked_special + 1) % kSpecials;
            state().special_due = true;
        }

        if (action == kActionWave || action == kActionSpecial) {
            ask_wave();
        }
    }

    if (chosen) {
        const int value = state().mod->menu_value(kActionDifficulty);
        state().shown_choice = value >= 0 ? static_cast<std::uint32_t>(value) : 0;

        if (value >= 0) {
            choose(static_cast<std::uint32_t>(value));
        }
    }

    // Changed in the launcher, or refused: the menu follows.
    if (state().shown_choice != state().choice) {
        show_choice();
    }
}

void load(openrac::Mod& mod) {
    g_state = std::make_unique<State>();
    state().mod = &mod;

    for (const Disc& disc : kDiscs) {
        if (mod.version() == disc.version) {
            state().disc = &disc;
        }
    }

    if (mod.game() != "rac2" || state().disc == nullptr) {
        throw openrac::Error(
            "Dynamic Difficulty System does not know this disc: " + std::string(mod.game()) + " "
            + std::string(mod.version())
        );
    }

    read_settings();

    mod.hook<openrac::rac2::Hero_TakeDamage>([](auto original, std::int32_t amount) {
        take_damage(original, amount);
    });
    mod.hook<openrac::rac2::Moby_GetHitMessage>(
        [](auto original, std::uint32_t victim, std::uint32_t mask, std::int32_t keep) {
            return get_hit(original, victim, mask, keep);
        }
    );
    mod.hook<openrac::rac2::Weapon_TakeAmmo>(
        [](auto original, std::int32_t item, std::int32_t amount) {
            return take_ammo(original, item, amount);
        }
    );
    mod.hook<openrac::rac2::Moby_RecordDeath>(
        [](auto original, std::uint32_t moby, std::int32_t flags, std::int32_t arg) {
            record_death(original, moby, flags, arg);
        }
    );
    mod.hook<openrac::rac2::Level_Load>(
        [](auto original, std::int32_t load, std::int32_t resume) {
            return level_load(original, load, resume);
        }
    );

    const openrac_developer_menu_item rows[] = {
        {"Difficulty", nullptr, kActionDifficulty, nullptr},
        {"Send a wave", nullptr, kActionWave, nullptr},
        {"Send a special enemy", nullptr, kActionSpecial, nullptr},
    };

    if (mod.developer_menu("Dynamic Difficulty", rows, 3)) {
        show_choice();
        mod.on_tick_boundary([](auto...) { on_tick_boundary(); });
    } else {
        mod.warn("no tab in OpenRAC's menu: choose the difficulty in the mod's settings");
    }

    // Angled pieces need a picture to stretch: one white dot, on ports that have them.
    const std::uint8_t dot[4] = {255, 255, 255, 255};
    state().white = mod.overlay_image_create(1, 1, dot, false);

    if (!mod.on_overlay(draw_rank)) {
        mod.warn("nothing can be drawn over the game here: no ranks on screen");
    }

    mod.on_frame(on_frame);
    mod.on_settings([] {
        read_settings();
        refresh_values();
        state().mod->play_notice("");
        state().live_ticks = 0;
    });
    mod.on_save_data(save_changed);
    mod.api().moby_pool_raise(mod.handle(), kPoolExtra);
    mod.info("ready on the " + std::string(mod.version()) + " disc");
}

}  // namespace
}  // namespace dds

OPENRAC_MOD_CPP("dynamic-difficulty", "0.26.0", dds::load)
