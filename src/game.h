// SPDX-License-Identifier: GPL-3.0-or-later
//
// Going Commando's addresses, records and tested enemies. From OpenRAC's NG++ and Difficulty mods
// (Copyright (c) 2026 the OpenRAC contributors, GPL-3.0-or-later): ng-plus-plus/src/discs.h and
// extra_enemies.cpp, difficulty-mod/src/rac2/discs.h.

#pragma once

#include <cstdint>

namespace dds {

// One disc's globals, each read through Mod::relocate.
struct Disc {
    const char* version;
    std::uint32_t hero;          // The hero record; its fields are kHero*.
    std::uint32_t ammo;          // s32 per item.
    std::uint32_t max_health;    // s32.
    std::uint32_t weapon_table;  // Rows of kRowBytes.
    std::uint32_t item_row;      // u8 per item: its row now.
    std::uint32_t owned;         // u8 per item.
    std::uint32_t moby_table;    // u32: the level's first moby.
    int ticks_per_second;
    const char* place_moby;      // refresh_moby_spatial_bounds(moby): after it is moved.
    const char* spawn_ammo;      // SpawnWeaponAmmoPickup(place, item, rounds or -1, 0).
    const char* make_moby;       // CreateMoby(class): its address, 0 when the pool is full.
};

inline constexpr Disc kDiscs[] = {
    {"ntsc", 0x00189E20u, 0x00139688u, 0x001A7A00u, 0x00239BA0u, 0x00139568u, 0x001A7AF8u, 0x001B1B5Cu, 60, "func_002A0F48", "func_003202E8", "func_0029EFD0"},
    {"pal", 0x00189EA0u, 0x00139708u, 0x001A7A88u, 0x00239BA0u, 0x001395E8u, 0x001A7B80u, 0x001B1B5Cu, 50, "func_002A1928", "func_00321958", "func_0029F968"},
    {"ntsc2", 0x00189E20u, 0x00139688u, 0x001A7A08u, 0x00239B20u, 0x00139568u, 0x001A7B00u, 0x001B1ADCu, 60, "func_002A1D80", "func_003210E0", "func_0029FE08"},
};

inline constexpr int kItems = 56;
inline constexpr std::uint32_t kRamSize = 0x02000000u;
// Past the game's memory: where OpenRAC keeps the data of the copies it makes, when it is over the 0x80
// bytes of a spawned moby (openrac_guest_static_site: all of this is there to read, used or not).
inline constexpr std::uint32_t kPortRoom = 0xE0200000u;
inline constexpr std::uint32_t kPortRoomSize = 0x00400000u;

inline constexpr std::uint32_t kHeroHeld = 0x1248u;    // s32: the item in hand.
inline constexpr std::uint32_t kHeroMoby = 0x2290u;    // u32: his moby.
inline constexpr std::uint32_t kHeroHealth = 0x24CCu;  // s32.

inline constexpr std::uint32_t kRowBytes = 0xE0u;
inline constexpr std::uint32_t kRowAmmoMax = 0x8Eu;  // u16: 0 for no ammo.

inline constexpr std::uint32_t kRowPickup = 0x8Cu;   // u16: rounds in one ammo pickup.
inline constexpr int kNoDrops[] = {31, 44, 45};      // Synthenoid, RYNO II, Shield Charger.

inline constexpr std::uint32_t kMobyBytes = 0x100u;
inline constexpr std::uint32_t kMobyGroup = 0x21u;      // u8: its squad, kNoGroup for none.
inline constexpr int kNoGroup = 0xFF;
inline constexpr std::uint32_t kMobyClassInfo = 0x24u;  // u32: its class record.
inline constexpr std::uint32_t kMobyPvars = 0x68u;      // u32: its class's own data,
inline constexpr std::uint32_t kPvarsMost = 0x800u;     // this long at most,
inline constexpr std::uint32_t kSpawnedPvars = 0x80u;   // and this for one the game spawned.
inline constexpr std::uint32_t kMobyParent = 0xB8u;     // u32: the moby it was made for.
inline constexpr std::uint32_t kMobyClass = 0xAAu;      // u16.
inline constexpr std::uint32_t kMobySphere = 0x0u;      // f32 x, y, z, radius: what it is drawn and hit by,
inline constexpr float kSphereUnits = 1024.0f;          // in this many to a unit.
inline constexpr std::uint32_t kMobyPosition = 0x10u;   // f32 x, y, z.
inline constexpr std::uint32_t kMobyState = 0x20u;      // u8:
inline constexpr std::uint32_t kMobyFreeUntil = 0xA0u;  // s32: one that is gone is not given out again before this frame,
inline constexpr std::uint8_t kStateGone = 0x80u;       // from here on it is not there.
inline constexpr std::uint32_t kMobyStateBefore = 0x94u;  // u8: the last one,
inline constexpr std::uint32_t kMobyBehavior = 0x95u;   // u8: and what its class does with it;
inline constexpr std::uint32_t kMobyStateTime = 0x96u;  // u16: frames in it,
inline constexpr std::uint32_t kMobyStateBits = 0xBEu;  // u8: and these, cleared by a new one.
inline constexpr std::uint8_t kStateStarted = 0x3u;
inline constexpr std::uint32_t kMobyCommand = 0xBCu;    // u8: which step of its state it is in, in most classes.
inline constexpr std::uint32_t kMobyInView = 0x31u;     // u8: drawn last frame.
inline constexpr std::uint32_t kMobyFlags = 0x34u;      // u16:
inline constexpr std::uint16_t kFlagHidden = 0x1u;      // not drawn,
inline constexpr std::uint16_t kFlagNoUpdate = 0x2u;    // left out of the game's list to run,
inline constexpr std::uint16_t kFlagOtherPart = 0x80u;  // in a part of the level that is not loaded, so not drawn,
inline constexpr std::uint16_t kFlagsWaiting = 0x81u;   // hidden in a drop ship or water (OpenRAC Commando),
inline constexpr std::uint16_t kFlagNoAnim = 0x40u;     // its animation stands still,
inline constexpr std::uint16_t kFlagOwnAxes = 0x100u;   // its code sets kMobyAxes, its turns are not used,
inline constexpr std::uint16_t kFlagIsTarget = 0x1000u; // weapons aim at it.
inline constexpr std::uint16_t kFlagsTarget = 0x5000u;  // aimed at, and hit.
inline constexpr std::uint32_t kMobyCollision = 0x98u;  // u32: its shape, 0 for none.
inline constexpr std::uint16_t kFlagHasBlocks = 0x20u;  // its data starts with pointers to blocks,
inline constexpr std::uint32_t kBlockHealth = 0x0u;     // the first's f32 here its health,
inline constexpr std::uint32_t kBlockHealthMost = 0x4u;  // its s16 here the most it has,
inline constexpr std::uint32_t kBlockDamage = 0x14u;    // its u8s here what its hits take:
inline constexpr std::uint32_t kBlockDamages = 3u;      // one for each kind.
inline constexpr std::uint32_t kDataReact = 0x10u;     // the fifth pointer to how it takes a hit, with
inline constexpr std::uint32_t kReactLowest = 0x40u;   // f32: thrown by a hit it dies below this height,
inline constexpr std::uint32_t kReactSmall = 0x58u;    // f32: the part of its health that throws it,
inline constexpr std::uint32_t kReactBig = 0x5Cu;      // f32: and that throws it far,
inline constexpr std::uint32_t kReactNoSmall = 0x77u;  // u8: 1 and it is not thrown by less, now and then,
inline constexpr std::uint32_t kReactPath = 0x7Cu;     // s32: and is kept in this path, or -1,
inline constexpr std::uint32_t kDataMove = 0x18u;      // and the seventh pointer to its movement,
inline constexpr std::uint32_t kMovePath = 0x3Cu;      // whose s32 here is the path it stays in, or -1.
inline constexpr std::uint32_t kMobyScale = 0x2Cu;      // f32.
// Its animation (rac2-decomp: update_moby_animation_state, moby_alloc_object_slot).
inline constexpr std::uint32_t kMobyFrame = 0x40u;      // u8: the frame it leaves,
inline constexpr std::uint32_t kMobyNextFrame = 0x41u;  // u8: and the one it goes to,
inline constexpr std::uint32_t kMobySeq = 0x42u;        // u8: of these sequences;
inline constexpr std::uint32_t kMobyNextSeq = 0x43u;    // u8.
inline constexpr std::uint8_t kSeqKept = 0xFFu;         // It leaves a kept pose, one of 16 the game lends out.
inline constexpr std::uint32_t kMobyAnimTime = 0x44u;   // f32: how far, 0 to 1,
inline constexpr std::uint32_t kMobyAnimRate = 0x4Cu;   // f32: and how much of it a tick.
inline constexpr std::uint32_t kMobyFrameAt = 0x58u;    // u32: where the two frames are,
inline constexpr std::uint32_t kMobyNextFrameAt = 0x5Cu;  // u32: each with its rate first (f32).
inline constexpr std::uint32_t kMobyAnimSpeed = 0x48u;  // f32: 1 as it was made.
inline constexpr std::uint32_t kMobyAnimFlags = 0x60u;  // u8:
inline constexpr std::uint8_t kAnimEnded = 0x2u;
inline constexpr std::uint32_t kMobyLayers = 0x50u;     // u32: poses laid over it, lent by the game,
inline constexpr std::uint32_t kMobyJointTurns = 0x54u; // u32: and the first of its turned joints, kept in its data:
inline constexpr std::uint32_t kJointTurnNext = 0x8u;   // u32: the next one's place.
inline constexpr std::uint32_t kMobyBolts = 0xB4u;      // s16: what it drops.
inline constexpr std::uint32_t kMobyPitch = 0xF4u;      // f32: below 0 is nose up.
inline constexpr std::uint32_t kMobyYaw = 0xF8u;        // f32.
inline constexpr std::uint32_t kClassCollision = 0x10u;  // u32 in the class record.
inline constexpr std::uint32_t kClassJoints = 0x8u;      // u8 in the class record,
inline constexpr std::uint32_t kClassSeqs = 0xCu;        // u8: how many animations it has,
inline constexpr std::uint32_t kClassSeqAt = 0x48u;      // and where each is (u32):
inline constexpr std::uint32_t kSeqFrames = 0x10u;       // u8: how many frames it has,
inline constexpr std::uint32_t kSeqFrameAt = 0x1Cu;      // and where each is (u32).
inline constexpr std::uint32_t kClassScale = 0x24u;      // f32 in the class record: its size.
inline constexpr std::uint32_t kClassKind = 0x46u;      // s16 in the class record: 5 an enemy.
inline constexpr std::int16_t kKindEnemy = 5;

// A hit that waits for a moby, one of a ring of them (rac2-decomp: structs/impact.h).
inline constexpr std::uint32_t kHits = 64u;
inline constexpr std::uint32_t kHitBytes = 0x40u;
inline constexpr std::uint32_t kHitSource = 0x20u;  // u32: the moby that dealt it.
inline constexpr std::uint32_t kHitDamage = 0x2Cu;  // f32.

// What the bite of an enemy is to Ratchet (rac2-decomp: mutant_swamp_beast_update, coll_test_hit_at_bone).
inline constexpr std::uint32_t kBite = 0x4000001u;

// The orb of a nanotech crate: with itself as its parent it floats free, and flies to Ratchet when he
// is hurt and near (rac2-decomp: moby_create_effect_at_position, nanotech_ball_update). It is all sparks
// with no class record in any level, so OpenRAC's moby_spawn refuses it: made by the game's own function.
inline constexpr int kOrb = 0x326;
inline constexpr std::uint32_t kMobyUpdate = 0x64u;       // u32: what runs it, 0 for nothing.
inline constexpr std::uint32_t kMobyAxes = 0xC0u;         // f32: three rows of four.
inline constexpr std::uint8_t kStateFree = 0xFEu;         // A spawned moby given back.
inline constexpr std::uint32_t kMobyUpdateRange = 0x30u;  // u8.
inline constexpr std::uint8_t kOrbRange = 0x40u;
inline constexpr std::uint16_t kOrbFlags = 0x41u;
inline constexpr std::uint32_t kOrbPurple = 0x57u;        // u8 in its data: 1 for one worth four.

inline constexpr int kClankHeroClass = 87;  // The hero's class while you play as Clank.
inline constexpr int kWalloper = 53;        // A melee weapon: its hits come from Ratchet himself.

// The ship levels: their fights have rules of their own, left alone.
inline constexpr int kSpaceLevels[] = {5, 10, 15, 25};

// A face's collision byte: the low five bits are its kind of ground (rac2-decomp: ground_type.h).
inline int ground(int surface) {
    return surface < 0 ? -1 : surface & 0x1F;
}

// Not water, burning, quicksand, deadly or ice water.
inline bool safe_ground(int surface) {
    const int kind = ground(surface);
    return kind >= 0 && kind != 0 && kind != 1 && kind != 3 && kind != 11 && kind != 13;
}

// The mobys through which each gun hits: a hit from one is a gun's, whatever is in hand now.
inline constexpr std::uint16_t kGunSources[] = {
    1490, 3077,        // Lancer, Heavy Lancer
    1489, 2801,        // Blitz Gun, Blitz Cannon
    1481, 4406, 2862,  // Lava Gun, its blobs, the Meteor Gun's meteors
    1486, 1497, 3329,  // Seeker Gun and its shots
    1498,              // Minirocket Tube
    3799,              // RYNO II
    3300, 3070, 3301,  // Gravity Bomb and its blasts
    121,               // Bomb Glove
    3684, 3790,        // Bouncer
    3755,              // Spiderbot Glove
    2652, 4498,        // Shield Charger, Tesla Barrier
    177,               // Tesla Claw
    2715, 2473,        // Plasma Coil, Plasma Storm
    1494,              // Pulse Rifle
    3800,              // Clank Zapper
};

// Enemies whose copies NG++'s authors saw wake, fight, die and go like their originals, and the
// most copies of each.
struct SpawnEntry {
    int level;
    int oclass;
    int most;
};

inline constexpr SpawnEntry kSpawnTable[] = {
    {0, 2460, 3},  {0, 2826, 3},  {0, 2827, 3},                 // Aranos
    {1, 2466, 3},  {1, 2633, 3},  {1, 2859, 3},                 // Oozla
    {2, 2501, 3},  {2, 2638, 3},                                // Maktar Nebula
    {3, 4092, 3},  {3, 4093, 3},                                // Endako
    {4, 2234, 1},  {4, 4022, 2},                                // Barlow
    {6, 3002, 3},  {6, 3504, 3},                                // Notak
    {9, 3306, 1},  {9, 3343, 1},  {9, 3415, 3},  {9, 3472, 3},  // Dobbo
    {11, 3317, 1}, {11, 3335, 1},                               // Joba
    {12, 4020, 3},                                              // Todano
    {13, 4587, 3},                                              // Boldan
    {14, 4395, 1}, {14, 4396, 1},                               // Aranos's prison
    {17, 2952, 3},                                              // Smolg
    {18, 2921, 3},                                              // Damosel
    {20, 2921, 3}, {20, 3809, 3},                               // Yeedil
    {26, 2638, 3},                                              // Jamming array
};

// Enemies whose copies failed NG++'s tests (never woke, or could not be seen to die): never copied,
// though they may be left out.
struct NoCopy {
    int level;  // kAnyLevel for every one.
    int oclass;
};

inline constexpr int kAnyLevel = -1;

inline constexpr NoCopy kNoCopy[] = {
    {3, 4083},          // Endako's Sweeper Bots
    {7, 3357},          // Siberius: dies twice
    {8, 2502},          // Tabora's Dune Crawlers
    {8, 4095},          // Tabora's Sandflies
    {kAnyLevel, 3889},  // Todano's guards
    {kAnyLevel, 3747},  // Boldan, Snivelak
    {kAnyLevel, 3748},
    {14, 2484},         // Aranos's prison
    {18, 4440},         // Damosel
    {11, 3616},         // Joba: a flying shot, no enemy
    {19, 2921},         // Grelbin's Protopets
    {19, 3809},         // Grelbin's Receiver Bots
    {20, 3260},         // Yeedil's Hover Tank
    {20, 4847},         // Yeedil
};

}  // namespace dds
