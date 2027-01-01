// SPDX-License-Identifier: GPL-3.0-or-later
// The library as OpenRAC loads it, against a pretend host and game memory on each disc: it takes
// its five hook points, and each does to the game what the director says. Not the real game.
// Run with the library's path.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "arena.h"
#include "game.h"
#include "openrac/openrac_mod.h"
#include "reinforcements.h"
#include "relief.h"

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#undef near
#undef far
static void* open_library(const char* p) { return (void*)LoadLibraryA(p); }
static void* symbol(void* l, const char* n) { return (void*)GetProcAddress((HMODULE)l, n); }
// The 4 GB of addresses that the game's code can name, of which only what is laid out takes memory.
static std::uint8_t* reserve_memory() { return (std::uint8_t*)VirtualAlloc(nullptr, 0x100000000ull, MEM_RESERVE, PAGE_NOACCESS); }
static void lay_memory(std::uint8_t* at, std::size_t n) { if (!VirtualAlloc(at, n, MEM_COMMIT, PAGE_READWRITE)) std::exit(1); }
#else
#include <dlfcn.h>
#include <sys/mman.h>
static std::uint8_t* reserve_memory() {
    void* p = mmap(nullptr, 0x100000000ull, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    return p == MAP_FAILED ? nullptr : (std::uint8_t*)p;
}
static void lay_memory(std::uint8_t* at, std::size_t n) { if (mprotect(at, n, PROT_READ | PROT_WRITE) != 0) std::exit(1); }
static void* open_library(const char* p) { return dlopen(p, RTLD_NOW | RTLD_LOCAL); }
static void* symbol(void* l, const char* n) { return dlsym(l, n); }
#endif

#define CHECK(c) \
    do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

using namespace dds;

namespace {

constexpr std::uint32_t kMemory = 0x01000000u;
constexpr std::uint32_t kEnemyInfo = 0x500000u, kCrateInfo = 0x500100u, kMobys = 0x600000u;
constexpr std::uint32_t kCrate = 0x700000u, kHeroAt = 0x700100u, kShot = 0x700200u;
constexpr std::uint32_t kStack = 0xE0000000u;
constexpr int kEnemies = 10, kGun = 22, kRow = 7;

std::uint8_t* g_mem;
bool g_unset = false;  // The game has not set the level's enemies up yet.
int g_kind = 2466;  // The class of the level's enemies: one that is let go of its ground in a wave.
const Disc* g_disc;
int g_level = 1, g_phase = OPENRAC_PLAY_PLAYING;
std::string g_reach = "tested", g_difficulty = "adapt";
std::string g_failed, g_notice, g_display = "changes", g_rank = "changes", g_waves = "off";
std::map<std::string, void*> g_hooks;
std::vector<std::uint8_t> g_save;
openrac_frame_fn g_frame, g_on_save;
void *g_frame_user, *g_save_user;
int g_most_pool = 400, g_copies, g_kills, g_pool_free, g_untested = 9999, g_untested_copies;
bool g_bare = false, g_bottomless = false;  // He starts in another part of the level than its enemies, whose ground is not loaded.
int g_far = -1, g_walled = -1;  // One the level puts far from the rest; one with no spot for a copy.

template <class T> T get(std::uint32_t a) { T v; std::memcpy(&v, g_mem + a, sizeof v); return v; }
template <class T> void put(std::uint32_t a, T v) { std::memcpy(g_mem + a, &v, sizeof v); }

// The game's own functions.
std::int32_t g_damage;
int g_rounds;
void game_take_damage(std::int32_t n) {
    g_damage = n;
    put<std::int32_t>(g_disc->hero + kHeroHealth, get<std::int32_t>(g_disc->hero + kHeroHealth) - n);
}
// The hit that waits, in the next place of the game's ring: put there by whatever means.
constexpr std::uint32_t kRing = 0x1BF200u;
std::uint32_t g_waiting;
std::uint32_t game_get_hit(std::uint32_t, std::uint32_t mask, std::int32_t) { return mask == 0x10000u ? g_waiting : 0; }
std::int32_t game_take_ammo(std::int32_t, std::int32_t n) { g_rounds = n; return 1; }
void game_record_death(std::uint32_t, std::int32_t, std::int32_t) {}
std::int32_t game_level_load(std::int32_t, std::int32_t) { return 77; }

int host_hook(openrac_mod*, const char* id, const char* signature, void* replacement, void** original) {
    static const std::map<std::string, std::pair<const char*, void*>> kGame = {
        {"rac2.player.take_damage", {"void(i32)", (void*)game_take_damage}},
        {"rac2.combat.get_hit", {"u32(u32,u32,i32)", (void*)game_get_hit}},
        {"rac2.weapon.take_ammo", {"i32(i32,i32)", (void*)game_take_ammo}},
        {"rac2.moby.record_death", {"void(u32,i32,i32)", (void*)game_record_death}},
        {"rac2.level.load", {"i32(i32,i32)", (void*)game_level_load}},
    };
    const auto it = kGame.find(id);
    if (it == kGame.end() || std::strcmp(it->second.first, signature) != 0) return OPENRAC_HOOK_UNKNOWN;
    g_hooks[id] = replacement;
    *original = it->second.second;
    return OPENRAC_HOOK_OK;
}

std::string g_log;
void host_log(openrac_mod*, int, const char* t) { std::printf("  %s\n", t); g_log += t; g_log += "\n"; }
void host_fail(openrac_mod*, const char* t) { g_failed = t; }
bool g_drops_on, g_specials_on, g_navigation = true;
int s_bool(openrac_mod*, const char* k) { return !std::strcmp(k, "drops") ? g_drops_on : !std::strcmp(k, "specials") ? g_specials_on : !std::strcmp(k, "navigation") ? g_navigation : 1; }
std::int64_t s_int(openrac_mod*, const char*) { return 0; }
double s_float(openrac_mod*, const char*) { return 1.0; }
const char* s_string(openrac_mod*, const char* key) {
    return !std::strcmp(key, "waves") ? g_waves.c_str() : !std::strcmp(key, "rank") ? g_rank.c_str() : !std::strcmp(key, "display") ? g_display.c_str() : !std::strcmp(key, "difficulty") ? g_difficulty.c_str() : !std::strcmp(key, "enemy_reach") ? g_reach.c_str() : !std::strcmp(key, "style") ? "balanced" : "normal";
}
int host_on_frame(openrac_mod*, openrac_frame_fn f, void* u) { g_frame = f; g_frame_user = u; return 0; }
// The overlay: what is drawn over the game, all of it on the picture.
openrac_overlay_fn g_draw;
std::string g_drawn;
int host_on_overlay(openrac_mod*, openrac_overlay_fn f, void*) { g_draw = f; return OPENRAC_HOOK_OK; }
float text_width(void*, float h, const char* t) { return 0.6f * h * (float)std::strlen(t); }
void draw_text(void*, float x, float y, float h, std::uint32_t, const char* t) {
    CHECK(x >= 0 && y >= 0 && y + h <= 448 && x + text_width(nullptr, h, t) <= 512);
    g_drawn += std::string(t) + "|";
}
float g_trail_at, g_trail_wide;  // What the last hit took, in the health bar.
int g_rects;
void draw_rect(void*, float x, float y, float w, float h, std::uint32_t rgba) {
    CHECK(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= 512 && y + h <= 448);
    ++g_rects;
    if (rgba >> 8 == 0xFFF4D0) g_trail_at = x, g_trail_wide = w;
}
std::string drawn() {
    g_rects = 0;
    g_trail_at = g_trail_wide = 0;
    openrac_overlay o{};
    o.size = sizeof o;
    o.text = draw_text;
    o.rect = draw_rect;
    o.text_width = text_width;
    g_drawn.clear();
    g_draw(nullptr, &o);
    return g_drawn;
}
bool shows(const char* text) { return drawn().find(text) != std::string::npos; }
openrac_tick_boundary_fn g_tick;
void* g_tick_user;
std::vector<std::string> g_choices;
int g_choice = -1, g_pressed, g_asked, g_asked_special;
int host_on_tick(openrac_mod*, openrac_tick_boundary_fn f, void* u) { g_tick = f; g_tick_user = u; return OPENRAC_HOOK_OK; }
int host_menu(openrac_mod*, const char*, const openrac_developer_menu_item* i, std::uint32_t n) { CHECK(n == 3 && i[0].action == 1 && i[1].action == 2 && i[2].action == 3); return OPENRAC_HOOK_OK; }
std::uint32_t host_take(openrac_mod*) { if (g_asked_special > 0) { --g_asked_special; return 3u; } if (g_asked > 0) { --g_asked; return 2u; } return g_pressed > 0 ? (--g_pressed, 1u) : 0u; }
int host_choice(openrac_mod*, std::uint32_t a, const char* const* v, std::uint32_t n, std::uint32_t i) {
    CHECK(a == 1 && i < n);
    g_choices.assign(v, v + n);
    g_choice = (int)i;
    return OPENRAC_HOOK_OK;
}
int host_value(openrac_mod*, std::uint32_t) { return g_choice; }
int host_set_string(openrac_mod*, const char* key, const char* v) { CHECK(!std::strcmp(key, "difficulty")); g_difficulty = v; return OPENRAC_HOOK_OK; }
void press(int index) { g_choice = index; ++g_pressed; g_tick(g_tick_user, 0); }
openrac_frame_fn g_settings;
void* g_settings_user;
int host_on_settings(openrac_mod*, openrac_frame_fn f, void* u) { g_settings = f; g_settings_user = u; return OPENRAC_HOOK_OK; }
int host_on_save(openrac_mod*, openrac_frame_fn f, void* u) { g_on_save = f; g_save_user = u; return OPENRAC_HOOK_OK; }
int host_save_set(openrac_mod*, const void* b, std::uint32_t n) {
    g_save.assign((const std::uint8_t*)b, (const std::uint8_t*)b + n);
    return OPENRAC_HOOK_OK;
}
std::uint32_t host_save_get(openrac_mod*, void* out, std::uint32_t n) {
    if (out && n >= g_save.size() && !g_save.empty()) std::memcpy(out, g_save.data(), g_save.size());
    return (std::uint32_t)g_save.size();
}
int host_play_status(openrac_play_status* s) { s->phase = g_phase; s->level = g_level; return OPENRAC_HOOK_OK; }
int host_notice(openrac_mod*, const char* t) { g_notice = t ? t : ""; return OPENRAC_HOOK_OK; }
openrac_gaddr identity(openrac_gaddr a) { return a; }
openrac_gaddr identity_level(int, openrac_gaddr a) { return a; }
int loaded_level() { return g_level; }
// Mobys the enemies made as the level loaded, listed from slot kParts on when g_armed: each enemy's
// gun, which its data names (the gun of slot 2 has a light of its own), and a banner slots 4 and 6
// share.
constexpr int kParts = 20, kLight = kParts + kEnemies, kBanner = kLight + 1;
bool g_armed;
std::vector<int> g_killed;
std::uint32_t moby_address(int slot) { return kMobys + (std::uint32_t)slot * kMobyBytes; }
void arm() {
    for (int slot = 0; slot <= kBanner; ++slot) put<std::uint32_t>(moby_address(slot) + kMobyPvars, 0x680000u + slot * 0x100u);
    for (int i = 0; i < kEnemies; ++i) put<std::uint32_t>(0x680000u + i * 0x100u + 0x70u, moby_address(kParts + i));
    put<std::uint32_t>(moby_address(kLight) + kMobyParent, moby_address(kParts + 2));
    for (int i : {4, 6}) put<std::uint32_t>(0x680000u + i * 0x100u + 0x74u, moby_address(kBanner));
}
// A world for the waves: a flat floor and water farther than g_shore from the middle, and a wall at y = g_wall.
bool g_world;
float g_shore = 1e9f, g_wall = 1e9f, g_wall_to = 1e9f;  // The wall ends at x = g_wall_to.
int g_body = -1;  // One with faces of its own, all about it.
std::uint32_t moby_address(int slot);
int g_lines, g_settled;
// Laid out as the game's: an original's data is large, a copy's as large, in the port's room, and a
// spawned moby has 0x80 bytes, slot after slot. An enemy's home and its gun are far into its data.
constexpr std::uint32_t kDataBytes = 0x600u, kHomeAt = 0x200u, kGunAt = 0x1F0u;
std::uint32_t original_data(int slot) { return 0x720000u + (std::uint32_t)slot * kDataBytes; }
std::uint32_t copy_data(int copy) { return kPortRoom + 0x1000u + (std::uint32_t)(copy - 100) * kDataBytes; }
std::uint32_t part_data(int slot) { return 0x690000u + (std::uint32_t)slot * 0x80u; }
std::uint32_t g_tie = 0;  // Where every enemy's data names an area of the level, 0 for none.
int g_shared = -1;  // A copy whose gun another moby uses too.
std::vector<int> g_copy_slots, g_sources;  // And what was copied.
// As OpenRAC's: every triangle whose bounds meet the box; a few of a moby's among them. The game has no
// collision_line, and neither has this.
int g_most_faces;
int host_triangles(const float lo[3], const float hi[3], openrac_collision_triangle* out, int max) {
    ++g_lines;
    int count = 0;
    const auto add = [&] (float ax, float ay, float az, float bx, float by, float bz, float cx, float cy, float cz, int type, int moby) {
        const float c[3][3] = {{ax, ay, az}, {bx, by, bz}, {cx, cy, cz}};
        for (int k = 0; k < 3; ++k) if (std::max({c[0][k], c[1][k], c[2][k]}) < lo[k] || std::min({c[0][k], c[1][k], c[2][k]}) > hi[k]) return;
        if (count < max) {
            auto& t = out[count];
            std::memcpy(t.corners, c, sizeof c);
            t.normal[0] = t.normal[1] = t.normal[2] = 0;
            t.normal[az == bz && bz == cz ? 2 : 1] = -1;  // Wound the other way round.
            t.type = (std::uint32_t)type;
            t.moby = moby;
        }
        ++count;
    };
    for (int x = (int)std::floor(lo[0] / 4) * 4; x <= hi[0]; x += 4) {
        for (int y = (int)std::floor(lo[1] / 4) * 4; y <= hi[1]; y += 4) {
            const float l = (float)x, r = l + 4, n = (float)y, f = n + 4;
            const int type = std::max(std::fabs(l + 2), std::fabs(n + 2)) > g_shore && l < 16 ? 0x20 : 0x25;  // Water, or safe ground, with another bit set.
            add(l, n, 0, r, n, 0, l, f, 0, type, -1);
            add(r, f, 0, l, f, 0, r, n, 0, type, -1);
            add(l, n, 1, r, n, 1, l, f, 1, 5, 3);  // A crate's top.
        }
        const float l = (float)x, r = l + 4;
        if (l >= g_wall_to) continue;
        add(l, g_wall, -9, r, g_wall, -9, l, g_wall, 9, 5, -1);
        add(r, g_wall, 9, l, g_wall, 9, r, g_wall, -9, 5, -1);
    }
    if (g_body >= 0) { const auto at = moby_address(g_body) + kMobyPosition; const float x = get<float>(at), y = get<float>(at + 4) + 0.5f; add(x - 2, y, -9, x + 2, y, -9, x, y, 9, 5, g_body); }
    g_most_faces = std::max(g_most_faces, count);
    return count;
}
int host_camera(float out[3]) { out[0] = -6; out[1] = 0; out[2] = 3; return OPENRAC_HOOK_OK; }
void game_settle(std::uint32_t) { ++g_settled; }
// What the mod drops: the game's ammo pickups, and nanotech orbs, slots 900 on.
std::vector<int> g_ammo_items;
std::uint32_t g_ammo_at;
std::uint32_t game_ammo(std::uint32_t place, std::int32_t item, std::int32_t rounds, std::int32_t extra) {
    CHECK(rounds == -1 && extra == 0);
    g_ammo_at = place;
    g_ammo_items.push_back(item);
    return 1;
}
int g_orbs, g_painted;
std::uint32_t moby_address(int slot);
// An orb has no class record, so OpenRAC refuses it; the game's own function makes it.
int host_spawn(openrac_mod*, int, const openrac_moby*) { return OPENRAC_HOOK_UNKNOWN; }
std::uint32_t game_make(std::int32_t oclass) {
    CHECK(oclass == 0x326);
    const auto m = moby_address(900 + g_orbs++);
    std::memset(g_mem + m, 0, kMobyBytes);
    put<std::uint32_t>(m + kMobyPvars, 0x6F0000u);
    put<std::uint32_t>(m + kMobyUpdate, 0x300000u);
    return m;
}
int host_drive(openrac_mod*, int slot, int on) { CHECK(slot >= 900 && on == 0); return OPENRAC_HOOK_OK; }
int g_bumps, g_white;  // Hits on Ratchet by a charge, and the times one was drawn white.
float g_bump;
int host_slot_of(openrac_gaddr m) { return (int)((m - kMobys) / kMobyBytes); }
int host_hit(openrac_mod*, const openrac_hit* h) { CHECK(h->size == sizeof *h && moby_address(h->victim) == kHeroAt && moby_address(h->attacker) != kHeroAt && h->mask == kBite && std::fabs(std::hypot(h->position[0], h->position[1]) - 1) < 0.01); g_bump = h->damage; ++g_bumps; return OPENRAC_HOOK_OK; }
std::map<openrac_gaddr, std::uint32_t> g_worn;  // As OpenRAC: a death and a new start leave a moby its look.
int host_paint(openrac_mod*, openrac_gaddr m, std::uint32_t material, std::uint32_t colour) { if (material == OPENRAC_MOBY_MATERIAL_NONE) { g_worn.erase(m); return OPENRAC_HOOK_OK; } g_worn[m] = colour; g_white += colour == 0xFFFFFF; CHECK(OPENRAC_MOBY_MATERIAL_KIND(material) == OPENRAC_MOBY_MATERIAL_ENERGY); ++g_painted; return OPENRAC_HOOK_OK; }
void* host_function(const char* name) {
    if (!std::strcmp(name, g_disc->spawn_ammo)) return (void*)game_ammo;
    if (!std::strcmp(name, g_disc->make_moby)) return (void*)game_make;
    CHECK(!std::strcmp(name, g_disc->place_moby));
    return (void*)game_settle;
}
int g_crowd;  // So many more mobys the level placed, no enemies, with data.
int g_arena_scene;  // The arena's mobys too, of this level: the controller at slot 40, fighters after.
void add_arena(openrac_moby* out, int max, int& count) {
    if (g_arena_scene == 0) return;
    const bool maktar = g_arena_scene == 2;
    const auto add = [&] (int slot, int oclass) {
        put<std::uint16_t>(moby_address(slot) + kMobyClass, (std::uint16_t)oclass);
        if (count < max) { out[count] = {}; out[count].size = sizeof(openrac_moby); out[count].slot = slot; out[count].key = slot; out[count].oclass = oclass; }
        ++count;
    };
    add(40, maktar ? 2905 : 3466);
    for (int i = 0; i < 8; ++i) { put<std::uint8_t>(moby_address(41 + i) + kMobyGroup, 7); add(41 + i, maktar ? 0x9CA : 0xD98); }
}
int host_moby_list(openrac_moby* out, int max) {
    for (int i = 0; i < kEnemies && i < max; ++i) {
        out[i] = {};
        out[i].size = sizeof(openrac_moby);
        out[i].slot = i;
        out[i].key = i;
        out[i].position[0] = g_world ? 20.0f + i : i == g_far ? 100.0f : 1.0f * i;
        out[i].oclass = i == 9 ? g_untested : g_kind;  // The last is not in the table.
    }
    int count = kEnemies;
    for (int slot = kParts; g_armed && slot <= kBanner; ++slot, ++count) {
        if (count >= max) continue;
        out[count] = {};
        out[count].size = sizeof(openrac_moby);
        out[count].slot = slot;
        out[count].key = -1;
        out[count].oclass = 2503;
    }
    for (int slot : g_copy_slots) {
        if (get<std::uint8_t>(moby_address(slot) + kMobyState) >= kStateGone) continue;
        if (count < max) {
            out[count] = {};
            out[count].size = sizeof(openrac_moby);
            out[count].slot = slot;
            out[count].key = -1;
            out[count].oclass = get<std::uint16_t>(moby_address(slot) + kMobyClass);
        }
        ++count;
    }
    add_arena(out, max, count);
    for (int i = 0; i < g_crowd; ++i, ++count) {
        if (count < max) { out[count] = {}; out[count].size = sizeof(openrac_moby); out[count].slot = 1000 + i; out[count].key = 1000 + i; }
        put<std::uint32_t>(moby_address(1000 + i) + kMobyPvars, 0x900000u + (std::uint32_t)i * 0x400u);
    }
    return count;
}
int host_copy_check(openrac_mod*, int slot) { return slot == 8 ? OPENRAC_COPY_SCRIPTED : OPENRAC_COPY_OK; }
int host_copy(openrac_mod*, int slot, int) { CHECK(slot != 8 && get<std::uint8_t>(moby_address(slot) + kMobyState) < kStateGone); for (int s : g_copy_slots) CHECK(get<std::uint8_t>(moby_address(s) + kMobyState) < kStateGone || get<std::int32_t>(moby_address(s) + kMobyFreeUntil) == INT32_MAX); if (slot == g_walled || g_bottomless || (g_bare && std::fabs(get<float>(moby_address(slot) + kMobyPosition) - get<float>(kHeroAt + kMobyPosition)) > 0.01f)) return OPENRAC_HOOK_UNKNOWN; g_sources.push_back(slot); g_untested_copies += slot == 9; --g_pool_free;
    const int copy = 100 + g_copies++;
    if (g_world) {  // A unit and a half beside its original, whose place its data still has; and its gun.
        const int gun = 400 + copy;
        for (int m : {copy, gun}) {
            std::memcpy(g_mem + moby_address(m), g_mem + moby_address(slot), kMobyBytes);
            put<float>(moby_address(m) + kMobyPosition + 4, get<float>(moby_address(slot) + kMobyPosition + 4) + 2.5f);
            const auto data = m == copy ? copy_data(m) : part_data(m);
            put<std::uint32_t>(moby_address(m) + kMobyPvars, data);
            std::memset(g_mem + data, 0, m == copy ? kDataBytes : 0x80);
            g_copy_slots.push_back(m);
        }
        for (std::uint32_t at : {0x308u, 0x30Cu, 0x364u, 0x398u, 0x214u, 0x294u, 0x298u, 0x29Cu}) put<std::int32_t>(copy_data(copy) + at, at == g_tie ? 0 : -1);
        put<std::uint16_t>(moby_address(gun) + kMobyClass, 2503);
        put<std::uint32_t>(moby_address(gun) + kMobyClassInfo, kCrateInfo);
        std::memcpy(g_mem + copy_data(copy) + kHomeAt, g_mem + moby_address(slot) + kMobyPosition, 12);
        put<float>(copy_data(copy) + kHomeAt + 0x10, 77.0f);  // Not a place near it.
        put<std::uint32_t>(copy_data(copy) + kGunAt, moby_address(gun));
        put<std::uint32_t>(part_data(gun) + 0x70, moby_address(copy));  // As a trooper's torso its legs.
        if (copy == g_shared) put<std::uint32_t>(original_data(0) + kGunAt, moby_address(gun));
    }
    return copy;
}
int host_kill(openrac_mod*, int slot) { CHECK(slot != 8); if (g_world && slot >= 100) put<std::uint8_t>(moby_address(slot) + kMobyState, 0xFD); g_killed.push_back(slot); g_kills += slot < kEnemies; return OPENRAC_HOOK_OK; }
// What he does, in the game's own numbers; -1 for a port that does not say.
int g_hero_state = 0;
int host_pose(openrac_pose* p) { CHECK(p->size == sizeof *p); if (g_hero_state < 0) return OPENRAC_HOOK_UNKNOWN; p->state = g_hero_state; return OPENRAC_HOOK_OK; }
// The mod's own folder; empty for a port without one.
std::string g_folder;
const char* host_folder(openrac_mod*) { return g_folder.empty() ? nullptr : g_folder.c_str(); }
int host_pool(openrac_mod*, openrac_moby_pool* p) { p->free = g_pool_free; return OPENRAC_HOOK_OK; }
int host_raise(openrac_mod*, int n) { return n; }

void lay_game() {
    std::memset(g_mem, 0, kMemory);
    put<std::int16_t>(kEnemyInfo + kClassKind, kKindEnemy);
    put<std::int16_t>(kCrateInfo + kClassKind, 2);
    put<std::uint32_t>(g_disc->moby_table, kMobys);
    for (int i = 0; i < kEnemies; ++i) {
        put<std::uint32_t>(kMobys + i * kMobyBytes + kMobyClassInfo, kEnemyInfo);
        put<std::uint8_t>(kMobys + i * kMobyBytes + kMobyGroup, 0xFF);
    }
    for (int i = 0; i < kEnemies; ++i) put<std::uint16_t>(kMobys + i * kMobyBytes + kMobyClass, i == 9 ? g_untested : g_kind);
    if (g_armed) arm();
    g_killed.clear();
    g_copy_slots.clear();
    for (int i = 0; g_world && i < kEnemies; ++i) {
        put<float>(moby_address(i) + kMobyPosition, 20.0f + i);
        put<std::uint32_t>(moby_address(i) + kMobyPvars, original_data(i));
        put<std::uint16_t>(moby_address(i) + kMobyFlags, g_bare ? 0x54B0 : 0x5430);
        put<std::uint32_t>(moby_address(i) + kMobyCollision, 0x1234u);
        if (g_kind != 2466) put<std::uint8_t>(moby_address(i) + kMobyState, g_unset ? 0 : g_kind == 3317 || g_kind == 3318 ? 5 : 1);  // 1 to 3: on a beast.
        put<std::uint32_t>(moby_address(i) + kMobyLayers, 0x6F0000u);  // Lent by the game.
        // In the middle of a blend from kept pose 3.
        put<std::uint8_t>(moby_address(i) + kMobySeq, kSeqKept), put<std::uint8_t>(moby_address(i) + kMobyFrame, 3);
        put<std::uint8_t>(moby_address(i) + kMobyNextSeq, 7), put<std::uint8_t>(moby_address(i) + kMobyNextFrame, 2);
        put<float>(moby_address(i) + kMobyAnimTime, 0.5f);
        put<std::uint32_t>(moby_address(i) + kMobyFrameAt, 0x6E0000u), put<std::uint32_t>(moby_address(i) + kMobyNextFrameAt, 0x6E1000u);
        put<float>(0x6E1000u, 0.25f);
    }
    put<std::uint32_t>(kCrate + kMobyClassInfo, kCrateInfo);
    put<std::uint32_t>(kHeroAt + kMobyClassInfo, kEnemyInfo);
    put<std::uint16_t>(kShot + kMobyClass, 1498);
    put<std::uint32_t>(g_disc->hero + kHeroMoby, kHeroAt);
    put<std::int32_t>(g_disc->hero + kHeroHealth, 100);
    put<std::int32_t>(g_disc->max_health, 100);
    put<std::int32_t>(g_disc->hero + kHeroHeld, kGun);
    put<std::uint8_t>(g_disc->item_row + kGun, kRow);
    put<std::uint8_t>(g_disc->owned + kGun, 1);
    put<std::uint16_t>(g_disc->weapon_table + kRow * kRowBytes + kRowAmmoMax, 1000);
    put<std::uint16_t>(g_disc->weapon_table + kRow * kRowBytes + kRowPickup, 20);
    put<std::int32_t>(g_disc->ammo + 4 * kGun, 500);
}

void frame() { g_frame(g_frame_user); }

template <class F> F hook(const char* id) { CHECK(g_hooks.count(id)); return (F)g_hooks[id]; }

float hit(std::uint32_t victim, std::uint32_t source) {
    static std::uint32_t next = 0;
    g_waiting = kRing + next++ % kHits * kHitBytes;
    put<std::uint32_t>(g_waiting + kHitSource, source);
    put<float>(g_waiting + kHitDamage, 10.0f);
    const auto read_it = hook<std::uint32_t (*)(std::uint32_t, std::uint32_t, std::int32_t)>("rac2.combat.get_hit");
    CHECK(read_it(victim, 1, 1) == 0 && get<float>(g_waiting + kHitDamage) == 10.0f);
    CHECK(read_it(victim, 0x10000, 1) == g_waiting);
    const float made = get<float>(g_waiting + kHitDamage);
    CHECK(read_it(victim, 0x10000, 0) == g_waiting && get<float>(g_waiting + kHitDamage) == made);  // Once only.
    return made;
}

// Starts from the title with a save that holds this level of difficulty, in hundredths of a percent.
std::function<void()> g_restart;  // The pretend enemies stand still, which the mod would give up on.
void start(int level) {
    if (g_restart) g_restart();
    const auto bits = (std::uint16_t)(std::int16_t)level;
    g_save = {1, (std::uint8_t)(bits >> 8), (std::uint8_t)bits};
    g_phase = OPENRAC_PLAY_FRONT_END;
    frame();
    lay_game();
    g_copies = g_kills = 0;
    g_pool_free = g_most_pool;
    CHECK(hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(1, 0) == 77);
    g_phase = OPENRAC_PLAY_PLAYING;
    frame();
}

bool near(double a, double b) { return std::fabs(a - b) < 1e-3; }

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    void* lib = open_library(argv[1]);
    CHECK(lib);
    const auto query = (openrac_mod_query_fn)symbol(lib, OPENRAC_MOD_QUERY);
    const auto load = (openrac_mod_load_fn)symbol(lib, OPENRAC_MOD_LOAD);
    CHECK(query && load);
    openrac_mod_info info{};
    info.size = sizeof info;
    query(&info);
    CHECK(!std::strcmp(info.id, "dynamic-difficulty") && info.api_minor == 27);
    g_mem = reserve_memory();
    CHECK(g_mem);
    lay_memory(g_mem, kMemory);
    lay_memory(g_mem + kPortRoom, kPortRoomSize);
    lay_memory(g_mem + kStack, 0x100000u);

    static openrac_api api{};
    api.size = sizeof api;
    api.api_major = OPENRAC_MOD_API_MAJOR;
    api.api_minor = OPENRAC_MOD_API_MINOR;
    api.game = "rac2";
    api.openrac_version = api.platform = "test";
    api.memory = g_mem;
    api.log = host_log;
    api.fail = host_fail;
    api.setting_bool = s_bool;
    api.setting_int = s_int;
    api.setting_float = s_float;
    api.setting_string = s_string;
    api.hook = host_hook;
    api.on_frame = host_on_frame;
    api.on_settings = host_on_settings;
    api.on_tick_boundary = host_on_tick;
    api.on_overlay = host_on_overlay;
    api.overlay_image_create = [](openrac_mod*, const openrac_overlay_image* i) { CHECK(i->width == 1 && i->height == 1); return 0; };
    api.developer_menu = host_menu;
    api.take_developer_menu_action = host_take;
    api.developer_menu_choice = host_choice;
    api.developer_menu_value = host_value;
    api.setting_set_string = host_set_string;
    api.on_save_data = host_on_save;
    api.save_data_set = host_save_set;
    api.save_data_get = host_save_get;
    api.play_status = host_play_status;
    api.play_notice = host_notice;
    api.relocate_data = identity;
    api.relocate_level_data = identity_level;
    api.loaded_level = loaded_level;
    api.moby_list = host_moby_list;
    api.moby_copy_check = host_copy_check;
    api.moby_copy = host_copy;
    api.moby_kill = host_kill;
    api.moby_pool_status = host_pool;
    api.moby_pool_raise = host_raise;
    api.collision_triangles = host_triangles;
    api.camera_position = host_camera;
    api.function = host_function;
    api.moby_spawn = host_spawn;
    api.moby_drive = host_drive;
    api.moby_material = host_paint;
    api.moby_hit = host_hit;
    api.moby_slot_of = host_slot_of;
    api.hero_pose = host_pose;
    api.data_dir = host_folder;
    auto* handle = (openrac_mod*)&info;

    api.version = "jp";
    CHECK(load(&api, handle) != 0 && g_failed.find("jp") != std::string::npos);

    for (const Disc& disc : kDiscs) {
        g_disc = &disc;
        g_hooks.clear();
        g_failed.clear();
        g_restart = nullptr;
        g_world = false;
        g_waves = "off";
        g_display = "changes";
        api.version = disc.version;
        CHECK(load(&api, handle) == 0 && g_failed.empty() && g_hooks.size() == 5);
        const auto hurt = [] (int n) { hook<void (*)(std::int32_t)>("rac2.player.take_damage")(n); };
        const auto shoot = [] (int n) { return hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.weapon.take_ammo")(-1, n); };
        const auto kill = [] (std::uint32_t m) { hook<void (*)(std::uint32_t, std::int32_t, std::int32_t)>("rac2.moby.record_death")(m, 0, 0); };
        // Long enough after the last for it to be another enemy, not one that dies twice.
        const auto kill_fresh = [&] (std::uint32_t m) { for (int i = 0; i < 301; ++i) frame(); kill(m); };
        const std::uint32_t ammo = disc.ammo + 4 * kGun;
        const auto level = [] { for (int i = 0; i < 200; ++i) frame(); return g_save.size() == 3 ? (int)(std::int16_t)(g_save[1] << 8 | g_save[2]) : 0; };

        // The original game.
        start(0);
        CHECK(g_copies == 0 && g_kills == 0);
        CHECK(near(hit(kMobys, kShot), 10) && near(hit(kMobys, kHeroAt), 10));
        shoot(1);
        CHECK(g_rounds == 1);
        put<std::int32_t>(ammo, 520);
        frame();
        CHECK(get<std::int32_t>(ammo) == 520);
        hurt(3);
        CHECK(g_damage == 3);

        // The hardest: enemies hit twice as hard and take 1/1.6, guns 0.8, more enemies.
        start(10000);
        CHECK(g_kills == 0 && g_copies == 12);  // One and a half each for the eight that may.
        CHECK(near(hit(kMobys, kShot), 10 / 1.6 * 0.8));
        CHECK(near(hit(kMobys, kHeroAt), 10 / 1.6));                          // The wrench.
        CHECK(near(hit(kCrate, kShot), 10) && near(hit(kHeroAt, kMobys), 10));  // Not enemies.
        int rounds = 0;
        for (int i = 0; i < 10; ++i) { shoot(1); rounds += g_rounds; }
        CHECK(rounds == 13);
        put<std::int32_t>(ammo, 1);  // The last round still fires; an empty gun is the game's.
        for (int i = 0; i < 4; ++i) { shoot(1); CHECK(g_rounds <= 1); }
        put<std::int32_t>(ammo, 500);
        g_phase = OPENRAC_PLAY_MENU;  // Bought at the vendor: not a pickup.
        frame();
        put<std::int32_t>(ammo, 540);
        g_phase = OPENRAC_PLAY_PLAYING;
        frame();
        CHECK(get<std::int32_t>(ammo) == 540);
        put<std::int32_t>(ammo, 580);
        frame();
        CHECK(get<std::int32_t>(ammo) == 570);  // Three quarters of 40.
        frame();
        CHECK(get<std::int32_t>(ammo) == 570);  // Scaled once.
        hurt(3);
        CHECK(g_damage == 6);
        put<std::uint16_t>(kHeroAt + kMobyClass, kClankHeroClass);  // Clank is spared.
        hurt(1);
        CHECK(g_damage == 1);

        // A lone enemy that cannot be copied has twice the health; one in company, or one
        // that was copied, does not.
        const auto enemy = [] (int slot) { return kMobys + slot * kMobyBytes; };
        const double usual = 10 / 1.6 * 0.8;
        start(10000);
        CHECK(near(hit(enemy(8), kShot), usual));
        g_far = 8;
        start(10000);
        CHECK(near(hit(enemy(8), kShot), usual / 2) && near(hit(enemy(7), kShot), usual));
        start(0);
        CHECK(near(hit(enemy(8), kShot), 10));
        start(-10000);
        CHECK(near(hit(enemy(8), kShot), 10 / 0.75 * 1.35));
        g_far = 7;
        start(10000);
        CHECK(near(hit(enemy(7), kShot), usual));
        g_walled = 7;
        start(10000);
        CHECK(near(hit(enemy(7), kShot), usual / 2) && near(hit(enemy(8), kShot), usual));
        g_far = g_walled = -1;

        // The easiest: the other way, and fewer enemies.
        start(-10000);
        CHECK(g_copies == 0 && g_kills == 3);
        CHECK(near(hit(kMobys, kShot), 10 / 0.75 * 1.35));
        rounds = 0;
        for (int i = 0; i < 10; ++i) { shoot(1); rounds += g_rounds; }
        CHECK(rounds == 6);
        put<std::int32_t>(ammo, 540);
        frame();
        CHECK(get<std::int32_t>(ammo) == 570);
        put<std::int32_t>(ammo, 990);
        frame();
        CHECK(get<std::int32_t>(ammo) == 1000);  // Never over the most.
        hurt(4);
        CHECK(g_damage == 2);

        // An enemy left out takes its gun along, and what its gun made; no one else's goes, and one
        // that shares something stays.
        g_armed = true;
        start(-10000);
        CHECK(g_kills > 0);
        const auto went = [] (int slot) { return std::count(g_killed.begin(), g_killed.end(), slot); };
        for (int i = 0; i < kEnemies; ++i) CHECK(went(kParts + i) == went(i) && went(i) <= 1);
        CHECK(went(2) == 1 && went(7) == 1 && went(kLight) == 1 && went(kBanner) == 0 && went(4) == 0);
        g_armed = false;

        // A nearly full pool makes no copies.
        start(0);
        g_pool_free = 100;
        put<std::int32_t>(disc.hero + kHeroHealth, 100);
        g_save = {1, 0x27, 0x10};
        g_on_save(g_save_user);
        hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(1, 0);
        CHECK(g_copies == 0);

        // Kills raise it (a crate does not), being hurt lowers it, and the save follows.
        start(0);
        kill(kCrate);
        start(0);
        kill(kMobys);
        const int once = level();
        kill(kMobys);
        CHECK(once > 0 && level() == once);  // It died twice, and counts once.
        kill(kMobys + kMobyBytes);
        CHECK(level() > once);
        start(0);
        CHECK(level() == 0);
        for (int i = 0; i < 40; ++i) kill_fresh(kMobys);
        const int up = level();
        CHECK(up > 2000 && g_notice.empty());  // The message came and went.
        hurt(20);
        const int down = level();
        CHECK(down < up);

        // One death counts once, whether by a hit, the health at nothing or the reload after.
        start(0);
        hurt(100);
        frame();
        hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(0, 1);
        put<std::int32_t>(disc.hero + kHeroHealth, 100);
        const int by_hit = level();
        CHECK(by_hit < 0);
        start(0);
        put<std::int32_t>(disc.hero + kHeroHealth, 0);
        frame();
        hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(0, 1);
        put<std::int32_t>(disc.hero + kHeroHealth, 100);
        const int by_fall = level();
        CHECK(by_fall == -500 && by_hit < 4 * by_fall);  // A fall says little of how he fights.
        start(0);  // The health never seen at nothing: the reload says so.
        hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(0, 1);
        CHECK(level() == -500);

        // A kill counts for less among the enemies that the mod added: here six to the level's ten.
        start(5000);
        CHECK(g_copies == 6);
        kill(kMobys);
        CHECK(std::abs(level() - 5000 - 60 * 10 / 16) <= 1);

        // Very hard chosen at the title: from the first load, through a death, and nothing moves it.
        CHECK(g_choice == 0 && g_choices.size() == 6 && g_choices[5] == "Very hard");
        g_phase = OPENRAC_PLAY_FRONT_END;
        frame();
        press(5);
        CHECK(g_difficulty == "very_hard");
        start(-3000);
        CHECK(g_copies == 12 && g_kills == 0);
        hurt(20);
        CHECK(g_damage == 40);
        put<std::int32_t>(disc.hero + kHeroHealth, 0);
        frame();
        g_copies = 0;
        hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(0, 1);
        put<std::int32_t>(disc.hero + kHeroHealth, 100);
        CHECK(g_copies == 12);
        hurt(3);
        CHECK(g_damage == 6);
        CHECK(level() == -3000);  // The save keeps the player's own.
        CHECK(load(&api, handle) == 0 && g_choice == 5);  // The game started again: still held.
        start(-3000);
        CHECK(g_copies == 12);
        press(1);  // In play: at once, but for the enemies' number, and it says so.
        CHECK(g_notice.find("Difficulty: Very easy") == 0 && g_copies == 12);
        hurt(4);
        CHECK(g_damage == 2);
        g_difficulty = "adapt";  // Changed in the launcher: the menu follows.
        g_settings(g_settings_user);
        g_tick(g_tick_user, 0);
        CHECK(g_choice == 0 && level() == -3000);

        // The rank: told at the start, gone after a while, and told again when it changes.
        start(0);
        CHECK(shows("YOUR RANK"));
        frame();
        CHECK(shows("Weekend Commando") && level() == 0);
        for (int i = 0; i < 200; ++i) frame();
        CHECK(drawn().empty());
        for (int i = 0; i < 20; ++i) { if (i == 10) for (int f = 0; f < 301; ++f) frame(); kill(moby_address(i % 10)); }
        frame();
        CHECK(shows("RANK UP!") && shows("Trigger-Happy Hotshot"));
        for (int i = 0; i < 3; ++i) { put<std::int32_t>(disc.hero + kHeroHealth, 100); frame(); hurt(100); frame(); }
        CHECK(shows("RANK DOWN...") && !shows("Hotshot"));
        g_rank = "always";
        g_settings(g_settings_user);
        put<std::int32_t>(disc.hero + kHeroHealth, 100);
        for (int i = 0; i < 400; ++i) frame();
        CHECK(!drawn().empty() && !shows("RANK"));
        g_rank = "off";
        g_settings(g_settings_user);
        CHECK(drawn().empty());
        g_rank = "changes";
        g_settings(g_settings_user);

        // Waves. Held back: every copy hidden, not run, not touched; none in play yet.
        g_waves = "normal";
        g_world = true;
        g_restart = [&] { CHECK(load(&api, handle) == 0); };
        g_settings(g_settings_user);
        const auto held = [] (int slot) {
            const auto m = moby_address(slot);
            const auto f = get<std::uint16_t>(m + kMobyFlags);
            if ((f & 3) != 3) { CHECK(f == 0x5430 && get<std::uint32_t>(m + kMobyCollision) == 0x1234u); return false; }
            CHECK((f & 0x5000) == 0 && get<std::uint32_t>(m + kMobyCollision) == 0 && get<float>(m + kMobyPosition) > 1500);
            return true;
        };
        const auto out = [&] { std::vector<int> v; for (int s : g_copy_slots) if (s < 500 && !held(s)) v.push_back(s); return v; };
        const auto a_wave = [] (std::size_t n) { return n >= 2 && n <= 4; };
        const auto told = [] (const std::string& what) { int n = 0; for (std::size_t at = 0; (at = g_log.find(what, at)) != std::string::npos; ++at) ++n; return n; };
        const auto play = [&] (double seconds) { for (int i = 0; i < seconds * disc.ticks_per_second; ++i) frame(); };
        start(0);
        CHECK(g_copies == 48 && out().empty());  // Six each of the eight that may: few, so more than two.
        // One that can't be held is gone, not an extra; nor is there a copy of a sleeper.
        g_shared = 102;
        start(0);
        CHECK(g_copies == 48 && out() == std::vector<int>{102} && g_killed.size() == 1 && g_killed[0] == 102);
        g_shared = -1;
        start(10000);
        CHECK(g_copies == 60);  // Those held back come on top of the extras,
        g_most_pool = 160 + 20;
        start(10000);
        CHECK(g_copies == 21 && out().size() == 5 && g_log.find("copies: 0 for the waves refused by OpenRAC; 159") != std::string::npos);  // and first, in a full level.
        g_most_pool = 400;
        start(0);
        // A part went away while its enemy was held: the rest goes, and what took its slot is let be.
        put<std::uint8_t>(moby_address(500) + kMobyState, 0xFE);
        play(1);
        CHECK(g_killed.size() == 1 && g_killed[0] == 100);
        put<std::uint8_t>(moby_address(500) + kMobyState, 1);
        put<std::uint16_t>(moby_address(500) + kMobyClass, 77);
        put<std::uint16_t>(moby_address(500) + kMobyFlags, 0x4000);
        play(1);
        CHECK(get<std::uint16_t>(moby_address(500) + kMobyFlags) == 0x4000);
        // No copy, held or extra, is left in its original's kept pose; the original is let be.
        for (int level : {0, 10000}) {
            start(level);
            CHECK(get<std::uint8_t>(moby_address(0) + kMobySeq) == kSeqKept);
            for (int s : g_copy_slots) {
                const auto m = moby_address(s);
                CHECK(get<std::uint8_t>(m + kMobySeq) == 7 && get<std::uint8_t>(m + kMobyFrame) == 2 && get<float>(m + kMobyAnimTime) == 0);
                CHECK(get<std::uint32_t>(m + kMobyFrameAt) == 0x6E1000u && get<float>(m + kMobyAnimRate) == 0.25f);
            }
        }
        // One that comes starts an animation of its class afresh, and a broken pose is mended the same tick.
        {
            constexpr std::uint32_t kRun = 0x6E2000u, kOne = 0x6E3000u, kTwo = 0x6E4000u, kBad = 0x6E5000u;
            const auto frame_of = [](std::uint32_t at, float rate, int size, int moves, int joint) {
                put<float>(at, rate);
                put<std::int16_t>(at + 6, (std::int16_t)size);
                put<std::int16_t>(at + 14, (std::int16_t)moves);
                for (int i = 0; i < moves; ++i) put<std::uint8_t>(at + 16 + (4 + i) * 8 + 6, (std::uint8_t)joint);
            };
            start(0);
            put<std::uint8_t>(kEnemyInfo + kClassJoints, 4);
            put<std::uint8_t>(kEnemyInfo + kClassSeqs, 8);
            put<std::uint32_t>(kEnemyInfo + kClassSeqAt + 4 * 7, kRun);
            put<std::uint8_t>(kRun + kSeqFrames, 5);
            put<std::uint32_t>(kRun + kSeqFrameAt, kOne);
            put<std::uint32_t>(kRun + kSeqFrameAt + 4, kTwo);
            frame_of(kOne, 0.5f, 3, 2, 3);
            frame_of(kTwo, 0.5f, 2, 0, 0);
            frame_of(kBad, 0.5f, 9, 2, 4);  // Of a class with more joints.
            g_asked = 1;
            g_tick(g_tick_user, 0);
            play(4);
            CHECK(!out().empty() && told("pose:") == 0);
            for (int s : out()) {
                const auto m = moby_address(s);
                const auto fresh = [&] { return get<std::uint8_t>(m + kMobySeq) == 7 && get<std::uint8_t>(m + kMobyFrame) == 0 && get<std::uint32_t>(m + kMobyFrameAt) == kOne && get<std::uint32_t>(m + kMobyNextFrameAt) == kTwo && get<std::uint32_t>(m + kMobyLayers) == 0; };
                CHECK(fresh());
                g_log.clear();
                for (int i = 0; i < 2; ++i) {
                    put<std::uint8_t>(m + kMobySeq, kSeqKept);
                    put<std::uint32_t>(m + kMobyFrameAt, kBad);
                    frame();
                    CHECK(fresh() && told("pose: class 2466 had a broken one") == 1);
                }
            }
        }
        // One that the game has not set up is not held: it would fight unseen.
        for (const int kind : {2502, 2638, 2633}) {
            g_kind = kind;
            g_unset = true;
            g_reach = "all";
            CHECK(load(&api, handle) == 0);
            g_log.clear();
            start(0);
            CHECK(told(" 0 held back") == 1 && told("0 not awake yet") == 0);
            g_unset = false;
            g_log.clear();
            start(0);
            CHECK(told(" 0 held back") == 0);
        }
        g_kind = 2466;
        g_reach = "tested";
        g_untested_copies = 0;
        CHECK(load(&api, handle) == 0);
        // A wave waits while he is over a gap, and comes once he is back.
        start(0);
        play(65);
        put<float>(kHeroAt + kMobyPosition + 8, -3.5f);
        play(55);
        CHECK(out().empty());
        put<float>(kHeroAt + kMobyPosition + 8, 0.0f);
        play(6);
        CHECK(a_wave(out().size()));
        start(0);
        g_lines = g_settled = 0;
        play(66);
        CHECK(out().empty() && g_lines == 0);
        play(50);  // Two to four come within two minutes, with their guns, and no more for now.
        const std::size_t first = out().size();
        CHECK(a_wave(first) && g_settled == 2 * (int)first);
        for (int s : out()) {
            const auto m = moby_address(s);
            const float x = get<float>(m + kMobyPosition), y = get<float>(m + kMobyPosition + 4);
            const float away = std::hypot(x, y);
            CHECK(away >= 8.9f && away <= 18.1f && x < 0);  // Behind the camera, which looks along x.
            const auto d = copy_data(s);
            CHECK(near(get<float>(d + kHomeAt), 0) && near(get<float>(d + kHomeAt + 4), 0) && get<float>(d + kHomeAt + 0x10) == 77.0f);
            CHECK(!held(s + 400));
            CHECK(near(get<float>(moby_address(s + 400) + kMobyPosition), x));
        }
        play(20);
        CHECK(out().size() == first);
        for (int s : out()) put<std::uint8_t>(moby_address(s) + kMobyState, 0xFE);  // Killed: a rest, and the next.
        play(130);
        CHECK(!out().empty());
        // No wave while three enemies are in a fight with him, those sent or not; then one.
        start(0);
        g_log.clear();
        for (int i = 0; i < 100; ++i) { play(2); for (int e = 0; e < 3; ++e) hit(moby_address(e), kShot); }
        CHECK(out().empty() && told("pace:") == 0);
        play(130);
        CHECK(!out().empty() && told("pace: wave after") >= 1 && told("pace: rest after") >= 1);
        // One that keeps to its ground (20 to 29 along x) comes no farther than that from it, and not
        // at all while he is out of its reach; the log says so once.
        g_tie = 0x214;
        g_kind = 2633;
        start(0);
        put<float>(kHeroAt + kMobyPosition, -15.0f);
        g_log.clear();
        play(120);
        CHECK(out().empty() && told("48 of them keep to their ground; the nearest belongs 35 away") == 1);
        put<float>(kHeroAt + kMobyPosition, 10.0f);
        play(5);
        const int came = (int)out().size();
        CHECK(a_wave(out().size()) && told("(keeps to its ground)") == came);
        for (int s : out()) CHECK(std::hypot(get<float>(moby_address(s) + kMobyPosition) - 20 - (s - 100) % 8, get<float>(moby_address(s) + kMobyPosition + 4)) < 30.1f);
        // Its home is where it came: one that keeps to its ground is not led.
        for (int s : out()) for (int i = 0; i < 8; i += 4) CHECK(near(get<float>(copy_data(s) + kHomeAt + i), get<float>(moby_address(s) + kMobyPosition + i)));
        g_tie = 0;
        // Four that came and stood there: that kind is not sent again, even after a load.
        g_log.clear();
        play(15);
        CHECK(told("stood still within 10 s") == came);
        for (int s : out()) put<std::uint8_t>(moby_address(s) + kMobyState, 0xFE);
        play(130);
        CHECK(told("not sent any more") >= 1);
        put<float>(kHeroAt + kMobyPosition, 0.0f);
        const auto restart = std::exchange(g_restart, nullptr);
        start(0);
        CHECK(g_copies == 0);
        g_restart = restart;  // The game started again: it gets another chance.
        start(0);
        CHECK(g_copies == 48);
        // One that is hit is in the fight.
        g_log.clear();
        for (int i = 0; i < 130 && out().empty(); ++i) play(1);
        play(4);
        for (int s : out()) hit(moby_address(s), kShot);
        play(11);
        CHECK(told("was shot first within 10 s") >= 2);
        // Asked for from far off: they come all the same, kept to their ground or not. Two that come at
        // him are proof that their kind roams.
        g_tie = 0x214;
        start(0);
        CHECK(told("held: 48 of class 2633, kept to their ground by the number at 0x214\n") >= 1);
        put<float>(kHeroAt + kMobyPosition, -100.0f);
        g_log.clear();
        g_asked = 1;
        g_tick(g_tick_user, 0);
        play(4);
        CHECK(out().size() == 3 && told("0 of them in reach, the nearest belongs 120 away") == 1 && told("pace: wave after") == 1);
        for (int s : out()) { const auto at = moby_address(s) + kMobyPosition; put<float>(at, -102.0f); put<float>(at + 4, 0.0f); }
        play(9);
        CHECK(told("from far off came at you") == 3);
        put<float>(kHeroAt + kMobyPosition, -45.0f);  // Too far for one that keeps to its ground.
        play(150);
        CHECK(told("pace: wave after") == 2);
        // A Swamp Beast is let go of its ground: the numbers that tie it are gone, it sees by distance,
        // and its home follows him. One that waits in the water, with nothing to touch, gets up on land.
        g_tie = 0x30C;
        g_kind = 2466;
        put<std::uint32_t>(kEnemyInfo + kClassCollision, 0x4321u);
        start(0);
        CHECK(told("held: 48 of class 2466, kept to their ground by the number at 0x30C, and let go of it") >= 1);
        for (int s : g_copy_slots) if (s < 500) {
            const auto m = moby_address(s), d = copy_data(s);
            put<std::uint8_t>(m + kMobyState, s % 2 ? 1 : 2);
            put<std::uint8_t>(m + kMobyBehavior, s % 2 ? 1 : 3);
            put<std::int32_t>(d + 0x390, 7);
            put<std::int32_t>(d + 0x14C, 7);
            put<std::int32_t>(d + 0x374, 1);
            put<float>(m + kMobySphere, 1024.0f * 20), put<float>(m + kMobySphere + 12, 1024.0f);
        }
        put<float>(kHeroAt + kMobyPosition, -45.0f);  // Too far for one that keeps to its ground.
        g_asked = 1;
        g_tick(g_tick_user, 0);
        play(4);
        CHECK(out().size() == 3);
        for (int s : out()) {
            const auto m = moby_address(s), d = copy_data(s);
            for (std::uint32_t at : {0x390u, 0x394u, 0x398u, 0x308u, 0x30Cu, 0x364u, 0x14Cu, 0xDCu, 0x380u}) CHECK(get<std::int32_t>(d + at) == -1);
            CHECK(get<float>(d + 0x388) == kSight && near(get<float>(d + kHomeAt), -45) && get<float>(d + kHomeAt + 0x10) == 77.0f);
            // The one in the water is set up anew, by the game's own code; the one on land goes on.
            CHECK(get<std::uint8_t>(m + kMobyState) == (s % 2 ? 0 : 2) && get<std::uint8_t>(m + kMobyBehavior) == (s % 2 ? 0 : 3));
            CHECK(get<std::int32_t>(d + 0x374) == 0);
            // Its ball went along: as far from where it was as the level's first enemy at 20.
            CHECK(std::fabs(get<float>(m + kMobySphere) / 1024 - 20 - (get<float>(m + kMobyPosition) - 20 - (s - 100) % 8)) < 0.1);
        }
        // A Chickenbot has nobody in sight without its area: calm or looking about, it is put back on him,
        // and does not lose him; not while it is hit, far off, over him or without health.
        g_kind = 2638;
        g_level = 2;
        start(0);
        g_asked = 1;
        g_tick(g_tick_user, 0);
        for (int s : g_copy_slots) if (s < 500) {
            const auto m = moby_address(s), d = copy_data(s);
            put<std::uint32_t>(d, d + 0x20);
            put<float>(d + 0x20 + kBlockHealth, 5.0f);
            put<std::uint8_t>(m + kMobyState, 1);
        }
        play(4);
        CHECK(out().size() == 3);
        for (int s : out()) {
            const auto m = moby_address(s), d = copy_data(s);
            const auto doing = [&](int st, int be, float health, float x, float z) {
                put<std::uint16_t>(m + kMobyFlags, get<std::uint16_t>(m + kMobyFlags) | kFlagHasBlocks);
                put<std::uint8_t>(m + kMobyState, (std::uint8_t)st);
                put<std::uint8_t>(m + kMobyBehavior, (std::uint8_t)be);
                put<std::uint8_t>(m + kMobyStateBits, 0xFF);
                put<std::int16_t>(d + 0x33A, 0);
                put<float>(d + 0x20 + kBlockHealth, health);
                put<float>(m + kMobyPosition, x);
                put<float>(m + kMobyPosition + 8, z);
                frame();
                return get<std::uint8_t>(m + kMobyState) * 1000 + get<std::uint8_t>(m + kMobyBehavior) * 100 + get<std::int16_t>(d + 0x33A);
            };
            const float x = get<float>(kHeroAt + kMobyPosition) + 5.0f;
            CHECK(doing(3, 1, 5, x, 0) == 9260 && (get<std::uint8_t>(m + kMobyStateBits) & kStateStarted) == 0);
            CHECK(doing(1, 0, 5, x, 0) == 9260 && doing(10, 2, 5, x, 0) == 10260 && (get<std::uint8_t>(m + kMobyStateBits) & kStateStarted) != 0);
            CHECK(doing(11, 3, 5, x, 0) == 11300 && doing(1, 0, 0, x, 0) == 1000);
            CHECK(doing(1, 0, 5, x + 60, 0) == 1000 && doing(1, 0, 5, x, 20) == 1000);
        }
        // Those let go of their ground since 0.24.0, each held as its level has it: Joba's Tribesmen at their talk, Todano's
        // Robot Guards on the way along their path, and its Chickenbots v2.0.
        {
            const std::string all = std::exchange(g_reach, "all");
            CHECK(load(&api, handle) == 0);
            for (const auto& [kind, level] : {std::pair{3317, 11}, std::pair{3318, 11}, std::pair{3007, 12}, std::pair{4587, 12}}) {
                g_kind = kind;
                g_level = level;
                start(0);
                for (int s : g_copy_slots) if (s < 500) {
                    const auto m = moby_address(s), d = copy_data(s);
                    put<std::uint32_t>(d, d + 0x20), put<float>(d + 0x20 + kBlockHealth, 5.0f);
                    put<std::uint8_t>(m + kMobyState, kind == 3007 ? 21 : 5), put<std::uint8_t>(m + kMobyBehavior, kind == 3007 ? 6 : 0);
                    for (std::uint32_t at : {0x150u, 0x230u, 0x238u, 0x250u, 0x254u, 0x54Cu}) put<std::int32_t>(d + at, 3);
                }
                g_asked = 1;
                g_tick(g_tick_user, 0);
                play(2);
                int s = -1;
                for (int o : out()) if (get<std::uint16_t>(moby_address(o) + kMobyClass) == kind) s = o;
                CHECK(s >= 0);
                const auto m = moby_address(s), d = copy_data(s);
                const auto st = [&] { return (int)get<std::uint8_t>(m + kMobyState); };
                const auto be = [&] { return (int)get<std::uint8_t>(m + kMobyBehavior); };
                for (int o : out()) if (o != s) put<std::uint8_t>(moby_address(o) + kMobyState, 0xFD);
                put<std::uint16_t>(m + kMobyFlags, get<std::uint16_t>(m + kMobyFlags) | kFlagHasBlocks);
                const float hx = get<float>(kHeroAt + kMobyPosition), hy = get<float>(kHeroAt + kMobyPosition + 4);
                const auto away = [&] { return std::hypot(get<float>(m + kMobyPosition) - hx, get<float>(m + kMobyPosition + 4) - hy); };
                if (kind == 3317 || kind == 3318) {
                    CHECK(st() == (kind == 3317 ? 28 : 23) && be() == 2 && get<std::int32_t>(d + 0x294) == 1 && get<float>(d + 0x258) >= 30);
                    for (std::uint32_t at : {0x250u, 0x254u, 0x54Cu}) CHECK(get<std::int32_t>(d + at) == -1);
                } else if (kind == 3007) {
                    CHECK(be() == 5 && get<std::int32_t>(d + 0x150) == -1);
                    put<float>(m + kMobyPosition, hx + 20), put<float>(m + kMobyPosition + 4, hy), put<float>(m + kMobyPosition + 8, 0.0f);
                    for (int i = 0; i < 6 * disc.ticks_per_second; ++i) {
                        if (i % 50 == 0) put<std::uint8_t>(m + kMobyState, 21), put<std::uint8_t>(m + kMobyBehavior, 6);  // Wants to go off.
                        frame();
                        CHECK(be() == 5 && st() == 15);
                    }
                    CHECK(away() > kCarriedTo - 2.0f && away() < kCarriedTo + 0.5f);
                } else {
                    CHECK(st() == 9 && be() == 2 && get<std::int32_t>(d + 0x230) == -1 && get<std::int32_t>(d + 0x238) == -1);
                    // Thrown by a hit: its own code never ends that outside its area.
                    put<std::uint8_t>(m + kMobyState, 11), put<std::uint8_t>(m + kMobyBehavior, 3);
                    int thrown = 0;
                    for (int i = 0; i < 200 && be() == 3; ++i, ++thrown) put<std::uint16_t>(m + kMobyStateTime, (std::uint16_t)i), frame();
                    CHECK(thrown >= kThrownMost && thrown <= kThrownMost + 2 && st() == 9 && be() == 2);
                    // Killed by it, it is left to die.
                    put<float>(d + 0x20 + kBlockHealth, 0.0f), put<std::uint8_t>(m + kMobyState, 11), put<std::uint8_t>(m + kMobyBehavior, 3), put<std::uint16_t>(m + kMobyStateTime, 90);
                    frame();
                    CHECK(st() == 11 && be() == 3);
                }
            }
            g_reach = all;
            CHECK(load(&api, handle) == 0);
        }
        // Used up, the held are copied anew from the level's living enemies: eight at a time, from none that is dead, hurt or
        // in a fight, and not during a wave. In a full level's crowd; the log has how long it took.
        {
            g_kind = 2466;
            g_level = 1;
            g_crowd = 700;
            CHECK(load(&api, handle) == 0);
            start(0);
            const auto again = std::exchange(g_restart, nullptr);
            const auto there = [] (int s) { return get<std::uint8_t>(moby_address(s) + kMobyState) < kStateGone; };
            const auto all = [&] { int n = 0; for (int s : g_copy_slots) n += s < 500 && there(s); return n; };
            const auto gone = [&] { for (int s : g_copy_slots) put<std::uint8_t>(moby_address(s) + kMobyState, 0xFE), put<std::int32_t>(moby_address(s) + kMobyFreeUntil, 7); };
            CHECK(all() == 48);
            play(8);
            CHECK(told("top-up:") == 0);
            gone();
            for (int i = 0; i < kEnemies; ++i) {
                const auto d = original_data(i);
                put<std::uint16_t>(moby_address(i) + kMobyFlags, get<std::uint16_t>(moby_address(i) + kMobyFlags) | kFlagHasBlocks);
                put<std::uint32_t>(d, d + 0x20), put<float>(d + 0x20 + kBlockHealth, i == 2 ? 3.0f : 5.0f), put<std::int16_t>(d + 0x20 + kBlockHealthMost, 5);
            }
            put<std::uint8_t>(moby_address(0) + kMobyState, 0xFD);
            g_sources.clear();
            g_log.clear();
            play(6);
            CHECK(told("top-up: 6 copied for the waves from living enemies") >= 1 && all() == 6 * told("top-up:"));
            for (int s : g_copy_slots) CHECK(there(s) || get<std::int32_t>(moby_address(s) + kMobyFreeUntil) == 7);
            CHECK(out().empty());
            play(40);
            CHECK(all() > 40 - 1 && all() <= 48);
            for (int s : g_sources) CHECK(s != 0 && s != 2 && s != 8 && s != 9);
            // With none left alive there is nobody, and asking says so.
            gone();
            for (int i = 0; i < kEnemies; ++i) put<std::uint8_t>(moby_address(i) + kMobyState, 0xFD);
            g_log.clear();
            play(12);
            CHECK(all() == 0 && told("top-up:") == 0);
            g_crowd = 0;
            g_restart = again;
        }
        // Crawlers and Protopets belong far off: a wave comes by itself all the same. And a Protopet off its ground is
        // not ended by its own code, nor blind: it comes, bites, and turns from a wall.
        const std::string reach = std::exchange(g_reach, "all");
        g_tie = 0;
        CHECK(load(&api, handle) == 0);
        for (const auto& [kind, level] : {std::pair{2502, 8}, std::pair{2921, 19}}) {
            g_kind = kind;
            g_level = level;
            start(0);
            put<float>(kHeroAt + kMobyPosition, -150.0f);
            for (int s : g_copy_slots) if (s < 500) {
                const auto m = moby_address(s), d = copy_data(s);
                put<std::uint32_t>(d, d + 0x20), put<float>(d + 0x20 + kBlockHealth, 5.0f);
                put<std::uint8_t>(m + kMobyState, kind == 2921 ? s % 3 == 0 ? 14 : 6 : 8);
                if (kind == 2921) for (std::uint32_t at : {0x25Cu, 0x260u, 0x26Cu, 0x278u, 0x27Cu, 0x280u, 0x258u}) put<std::int32_t>(d + at, 3);
                if (kind == 2921) put<float>(d + 0x2A0, 250.0f), put<std::int16_t>(d + 0x292, 4), put<std::int32_t>(d + 0x180, 400), put<float>(d + 0x244, 8.0f);
            }
            g_log.clear();
            play(130);
            CHECK(out().size() >= 2 && told("pace: wave after") >= 1 && told("nobody can come") == 0);
        }
        for (int s : out()) {
            const auto m = moby_address(s), d = copy_data(s);
            for (std::uint32_t at : {0x240u, 0x25Cu, 0x260u, 0x26Cu, 0x270u, 0x278u, 0x27Cu, 0x280u}) CHECK(get<std::int32_t>(d + at) == -1);
            CHECK(!(get<float>(d + 0x2A0) >= -1e9f) && get<std::int32_t>(d + 0x290) == 0 && get<std::int32_t>(d + 0x258) == 0 && get<std::int32_t>(d + 0x180) == 0 && get<float>(d + 0x244) >= 30);
            if (s % 3 == 0) CHECK(get<std::uint8_t>(m + kMobyState) == 0);
            put<std::uint16_t>(m + kMobyFlags, get<std::uint16_t>(m + kMobyFlags) | kFlagHasBlocks);
            for (int o : out()) if (o != s) put<std::uint8_t>(moby_address(o) + kMobyState, 0xFD);
            // Its own code as in protopet_run_state_machine, blind: a chase ends each tick in state 6.
            const float him = get<float>(kHeroAt + kMobyPosition);
            put<float>(m + kMobyPosition, him + 14), put<float>(m + kMobyPosition + 4, 0.0f), put<float>(m + kMobyPosition + 8, 0.0f);
            const auto st = [&] { return (int)get<std::uint8_t>(m + kMobyState); };
            const auto set = [&](int next) { put<std::uint8_t>(m + kMobyStateBefore, (std::uint8_t)st()), put<std::uint8_t>(m + kMobyState, (std::uint8_t)next), put<std::uint8_t>(m + kMobyStateBits, get<std::uint8_t>(m + kMobyStateBits) & ~1); };
            set(6);
            int bites = 0, turns = 0, chases = 0, stands = 0, busy = 0;
            for (int i = 0; i < 20 * disc.ticks_per_second; ++i) {
                const bool entered = (get<std::uint8_t>(m + kMobyStateBits) & 1) == 0;
                put<std::uint8_t>(m + kMobyStateBits, get<std::uint8_t>(m + kMobyStateBits) | 1);
                const float away = get<float>(m + kMobyPosition) - him;
                if (st() == 6) ++stands;
                if (st() == 12) {
                    if (entered) ++chases, put<std::uint8_t>(m + kMobyCommand, 0);
                    const bool wall = away < 8 && turns == 0;
                    put<std::int32_t>(d + 0x180, wall ? get<std::int32_t>(d + 0x180) + 1 : 0);
                    if (get<std::uint8_t>(m + kMobyCommand) == 1) { if (away < 3.2f) set(10); }
                    else if (away < 3.2f) put<std::uint8_t>(m + kMobyCommand, 1);
                    else if (!wall) put<float>(m + kMobyPosition, him + away - 0.1f);
                    set(6);
                } else if (st() == 10 || st() == 16) {
                    if (entered) busy = 20, ++(st() == 10 ? bites : turns);
                    else if (--busy == 0) set(get<std::uint8_t>(m + kMobyStateBefore));
                }
                frame();
            }
            CHECK(bites >= 5 && turns == 1 && chases < bites + 5 && stands <= 1);
            break;
        }
        // He starts in the part above ground, all its enemies are below (0.22.0 on Tabora): copied as if beside him,
        // and drawn as they come. The level's own stay where they are.
        g_kind = 2502;
        g_level = 8;
        g_bare = true;
        g_log.clear();
        start(0);
        CHECK(g_copies > 4 && told("for the waves made where there is ground") == 1 && told("refused by OpenRAC") == 0);
        for (int i = 0; i < kEnemies; ++i) CHECK(get<float>(moby_address(i) + kMobyPosition) == 20.0f + i && (get<std::uint16_t>(moby_address(i) + kMobyFlags) & 0x80) != 0);
        for (int s : g_copy_slots) if (s < 500) put<std::uint8_t>(moby_address(s) + kMobyState, 8);
        play(130);
        CHECK(out().size() >= 2);
        for (int s : out()) CHECK((get<std::uint16_t>(moby_address(s) + kMobyFlags) & 0x83) == 0 && std::fabs(get<float>(moby_address(s) + kMobyPosition) - get<float>(kHeroAt + kMobyPosition)) < 60);
        // With no ground anywhere they stay where they are and the log says so.
        g_bottomless = true;
        g_log.clear();
        start(0);
        CHECK(g_copies == 0 && told("for the waves made where there is ground") == 0 && g_log.find(" for the waves refused by OpenRAC") != std::string::npos);
        for (int i = 0; i < kEnemies; ++i) CHECK(get<float>(moby_address(i) + kMobyPosition) == 20.0f + i);
        g_bare = g_bottomless = false;
        // A special's look is taken off as he starts again: the level's mobys are the same ones.
        g_kind = 2502;
        g_level = 8;
        start(0);
        g_worn.clear();
        g_asked_special = 1;
        g_tick(g_tick_user, 0);
        play(4);
        CHECK(g_worn.size() >= 1);
        const auto again = std::exchange(g_restart, nullptr);
        start(0);
        g_restart = again;
        CHECK(g_worn.empty());
        g_reach = reach;
        g_kind = 2466;
        g_level = 1;
        CHECK(load(&api, handle) == 0);
        put<float>(kHeroAt + kMobyPosition, 0.0f);
        // What keeps one that is asked for from coming is said: on screen too.
        start(0);
        for (int s : g_copy_slots) put<std::uint8_t>(moby_address(s) + kMobyState, 0xFE);
        play(1);
        // None held, but the level's own live: more are copied at once. Not once those are dead.
        g_log.clear();
        g_asked = 1;
        g_tick(g_tick_user, 0);
        CHECK(told("top-up: ") == 1 && told("wave asked for: 8 held back") == 1);
        start(0);
        for (int s : g_copy_slots) put<std::uint8_t>(moby_address(s) + kMobyState, 0xFE);
        for (int i = 0; i < kEnemies; ++i) put<std::uint8_t>(moby_address(i) + kMobyState, 0xFD);
        play(1);
        g_asked = 1;
        g_tick(g_tick_user, 0);
        CHECK(g_notice.find("This level has no enemies") == 0);
        start(0);
        put<std::uint16_t>(kHeroAt + kMobyClass, kClankHeroClass);
        g_asked = 1;
        g_tick(g_tick_user, 0);
        frame();
        CHECK(g_notice.find("The wave waits: none come while you play as Clank") == 0);
        put<std::uint16_t>(kHeroAt + kMobyClass, 0);
        // Asked for in the menu: at once. Water all round and a wall leave only what is open.
        g_wall = 4.0f;
        start(10000);
        g_asked = 1;
        g_tick(g_tick_user, 0);
        play(8);
        CHECK(shows("INCOMING!") == false && out().size() > 12);  // 12 extras, and the wave.
        for (int s : out()) CHECK(get<float>(moby_address(s) + kMobyPosition) > 15 || get<float>(moby_address(s) + kMobyPosition + 4) < 4);
        g_wall = 1e9f;
        // Nowhere to come from: no one does, and no tick looks at many lines.
        g_shore = 4.0f;
        start(0);
        g_wall = 1.0f;
        g_asked = 1;
        g_tick(g_tick_user, 0);
        int most = 0;
        g_log.clear();
        for (int i = 0; i < 300; ++i) { g_lines = 0; frame(); most = std::max(most, g_lines); }
        CHECK(most <= 2 && told("wave: no open spot near you") == 1 && told("No room for a wave here") == 1);
        g_shore = g_wall = 1e9f;
        // None while the game eases off, none when he is nearly dead, none when switched off.
        start(-10000);
        play(200);
        CHECK(out().empty());
        start(0);
        put<std::int32_t>(disc.hero + kHeroHealth, 20);
        play(200);
        CHECK(out().empty());
        // One came at him, so that its kind is not given up for those that only stand here.
        start(0);
        g_asked = 1;
        g_tick(g_tick_user, 0);
        play(4);
        for (int s : out()) put<float>(moby_address(s) + kMobyPosition, 2.0f);
        play(11);
        CHECK(told("class 2466 came at you") >= 1);
        // Special enemies, asked for in turn: a third of the damage, bigger, more bolts, harder hits.
        for (int kind = 0; kind < kSpecials; ++kind) {
            const SpecialKind& special = kSpecialKinds[kind];
            const auto again = std::exchange(g_restart, nullptr);
            start(0);
            g_restart = again;
            for (int s : g_copy_slots) {
                const auto m = moby_address(s);
                put<float>(m + kMobyScale, 1.0f);
                put<std::int16_t>(m + kMobyBolts, 10);
                const auto d = get<std::uint32_t>(m + kMobyPvars);
                if (s < 500) { put<std::uint32_t>(d, d + 0x50); put<std::uint8_t>(d + 0x50 + 0x14, 4); put<float>(d + 0x50, 40.0f); }
            }
            for (int s : g_copy_slots) CHECK(get<std::uint16_t>(moby_address(s) + kMobyFlags) & 2);
            g_painted = 0;
            ++g_asked_special;
            g_tick(g_tick_user, 0);
            play(2.1);
            CHECK(shows(special.name) && shows(special.quip) && g_painted == 2);
            CHECK(g_rects == 0);  // The bar comes after the announcement, or at the first hit.
            play(5);
            CHECK(shows(special.name) && !shows(special.quip) && g_rects > 10 && g_trail_wide == 0);
            int found = 0;
            for (int s : out()) {
                const auto m = moby_address(s);
                if (near(get<float>(m + kMobyScale), 1.0)) { CHECK(std::fabs(hit(m, kShot) - 10) < 0.2); continue; }
                ++found;
                CHECK(near(get<float>(m + kMobyScale), special.size) && near(get<float>(moby_address(s + 400) + kMobyScale), special.size));
                CHECK(std::fabs(hit(m, kShot) - std::min(10 / special.health, 40 * Stamina::burst(special.seconds))) < 1e-2 && get<std::int16_t>(m + kMobyBolts) == 10 * special.bolts);
                CHECK(get<std::uint8_t>(get<std::uint32_t>(m + kMobyPvars) + 0x64) == std::ceil(4 * special.damage));
                // The biggest gun, all the time: it lasts as long as it should, and no longer.
                const auto health = get<std::uint32_t>(m + kMobyPvars) + 0x50;
                int lasted = 0;
                for (; get<float>(health) > 0; ++lasted) {
                    CHECK(lasted < 9999);
                    put<float>(health, get<float>(health) - hit(m, kShot) - (lasted % 2 ? hit(m, kShot) : 0));
                    frame();
                }
                CHECK(std::fabs(lasted / (double)disc.ticks_per_second / special.seconds - 1 + Stamina::burst(special.seconds)) < 0.05);
                put<float>(health, 40.0f);
                for (int i = 0; i < 60; ++i) frame();
                // Three rockets that no hook sees: most of each is given back.
                for (int i = 0; i < 3; ++i) { put<float>(health, get<float>(health) - 13.0f); frame(); }
                CHECK(get<float>(health) > 40 * 0.75f && get<float>(health) < 40);
                put<float>(health, 40.0f);
                frame();
                g_ammo_items.clear();
                g_orbs = 0;
                put<std::int32_t>(disc.hero + kHeroHealth, 90);
                const float taken = hit(m, kShot);
                put<float>(health, 40.0f - taken);
                g_tick(g_tick_user, 0);
                g_frame(g_frame_user);
                CHECK(shows(special.name) && std::fabs(g_trail_at - (358 - 5.2 * taken)) < 0.1 && std::fabs(g_trail_wide - 5.2 * taken) < 0.1);
                g_log.clear();
                kill(m);
                CHECK(told("special down: ") == 1 && told("after 0 hits") == 0);
                CHECK(shows(special.last) && !shows(special.name));
                CHECK((int)g_ammo_items.size() == (kind == kCourier ? 3 : 1) && g_orbs == (kind == kCourier ? 10 : 5));
                CHECK(g_ammo_items[0] == kGun && g_ammo_at == m + kMobyPosition && std::fabs(hit(m, kShot) - 10) < 0.2);
                kill(m);
                CHECK(g_orbs <= 10);
                put<std::uint8_t>(m + kMobyState, 0xFE);
                play(3);
                CHECK(!shows(special.last) && g_rects == 0);
            }
            CHECK(found == 1);
        }
        // A special that comes behind him is warned of before it is there, so well before its first move.
        {
            const auto again = std::exchange(g_restart, nullptr);
            start(0);
            g_restart = again;
            g_log.clear();
            g_asked_special = kSpecials;  // The turn stays as it was.
            while (g_asked_special > 0) g_tick(g_tick_user, 0);
            int shown = -1, came = -1;
            for (int i = 0; i < 6 * disc.ticks_per_second; ++i) {
                frame();
                if (shown < 0 && shows("WATCH YOUR BACK!")) shown = i;
                if (came < 0 && told("special: ") == 1) came = i;
            }
            CHECK(shown >= 0 && came - shown >= 0.8 * disc.ticks_per_second && came - shown <= 1.5 * disc.ticks_per_second);
        }
        // The Bodyguard's charge: a warning in place, then past where Ratchet was, hitting him once if he
        // is still there; not through a wall, and not while it is knocked down.
        for (int how = 0; how < 5; ++how) {
            const auto again = std::exchange(g_restart, nullptr);
            g_wall = 1e9f;
            start(0);
            g_restart = again;
            for (int s : g_copy_slots) if (s < 500) { const auto d = copy_data(s); put<std::uint32_t>(d, d + 0x50); put<std::uint8_t>(d + 0x50 + 0x14, 4); put<float>(d + 0x50, 40.0f); put<float>(moby_address(s) + kMobyScale, 1.0f); }
            // Asked for in turn: two kinds are between one Bodyguard and the next.
            g_asked_special = how == 0 ? 1 : kSpecials;
            while (g_asked_special > 0) g_tick(g_tick_user, 0);
            play(2);
            std::uint32_t m = 0;
            for (int s : out()) if (near(get<float>(moby_address(s) + kMobyScale), kSpecialKinds[kBrute].size)) m = moby_address(s);
            CHECK(m != 0);
            const struct { float x, y, z; } hero{get<float>(kHeroAt + kMobyPosition), get<float>(kHeroAt + kMobyPosition + 4), get<float>(kHeroAt + kMobyPosition + 8)};
            g_body = (int)((m - kMobys) / kMobyBytes);  // Its own faces are not in its way.
            const auto y = [&] { return get<float>(m + kMobyPosition + 4); };
            const auto stand = [&] { put<float>(m + kMobyPosition, hero.x); put<float>(m + kMobyPosition + 4, hero.y - 10); put<float>(m + kMobyPosition + 8, hero.z); };
            put<std::uint8_t>(m + kMobyBehavior, 3);
            stand();
            g_bumps = g_white = 0;
            g_log.clear();
            if (how == 2) g_wall = hero.y - 5;
            int ticks = 0;
            for (; get<float>(m + kMobyPitch) > -0.4f && ticks < 600; ++ticks) { stand(); frame(); }
            if (how == 2) { CHECK(ticks == 600 && g_white == 0 && g_bumps == 0); g_wall = 1e9f; continue; }
            CHECK(ticks < 600 && near(y(), hero.y - 10) && near(get<float>(m + kMobyYaw), 1.570796) && g_white >= 1);
            if (how == 3) {
                put<std::uint8_t>(m + kMobyBehavior, 5);
                frame();
                stand();
                for (int i = 0; i < 120; ++i) frame();
                CHECK(told("charge: broken off") == 1 && near(y(), hero.y - 10) && g_bumps == 0);
                continue;
            }
            for (int i = 0; i < 300 && told("charge: 0 hops, ran") == 0; ++i) {
                // He steps aside, or jumps, as it starts.
                if (how == 1) put<float>(kHeroAt + kMobyPosition, hero.x + (y() > hero.y - 9.9f ? 5.0f : 0.0f));
                if (how == 4) put<float>(kHeroAt + kMobyPosition + 8, hero.z + (y() > hero.y - 9.9f ? 2.0f : 0.0f));
                frame();
            }
            put<float>(kHeroAt + kMobyPosition, hero.x);
            put<float>(kHeroAt + kMobyPosition + 8, hero.z);
            CHECK(y() > hero.y + 2 && y() < hero.y + 6 && g_bumps == (how == 0) && told(how == 0 ? "hit you" : "missed") == 1);
            CHECK(how != 0 || g_bump == std::ceil(4 * kSpecialKinds[kBrute].damage));
        }
        // The Intern's dash: in from side to side, a stop, a blink, and at him; once.
        for (int how = 0; how < 2; ++how) {
            const auto again = std::exchange(g_restart, nullptr);
            g_body = -1;
            start(0);
            g_restart = again;
            for (int s : g_copy_slots) if (s < 500) { const auto d = copy_data(s); put<std::uint32_t>(d, d + 0x50); put<std::uint8_t>(d + 0x50 + 0x14, 4); put<float>(d + 0x50, 40.0f); put<float>(moby_address(s) + kMobyScale, 1.0f); }
            // Thrown by a hit, it dies below this: lower where it stands lower.
            for (int s : g_copy_slots) if (s < 500) { const auto d = copy_data(s); put<std::uint32_t>(d + kDataReact, d + 0x60); put<float>(d + 0x60 + kReactLowest, 5.0f); put<std::int32_t>(d + 0x60 + kReactPath, 3); }
            g_asked_special = how == 0 ? 1 : kSpecials;
            while (g_asked_special > 0) g_tick(g_tick_user, 0);
            play(2);
            std::uint32_t m = 0;
            for (int s : out()) if (near(get<float>(moby_address(s) + kMobyScale), kSpecialKinds[kBerserker].size)) m = moby_address(s);
            CHECK(m != 0);
            CHECK(near(get<float>(get<std::uint32_t>(m + kMobyPvars) + 0x60 + kReactLowest), 1) && get<std::int32_t>(get<std::uint32_t>(m + kMobyPvars) + 0x60 + kReactPath) == -1);
            g_body = (int)((m - kMobys) / kMobyBytes);
            const float hx = get<float>(kHeroAt + kMobyPosition), hy = get<float>(kHeroAt + kMobyPosition + 4);
            const auto x = [&] { return get<float>(m + kMobyPosition) - hx; };
            const auto y = [&] { return get<float>(m + kMobyPosition + 4) - hy; };
            put<std::uint8_t>(m + kMobyBehavior, 3);
            g_bumps = g_white = 0;
            g_log.clear();
            for (int i = 0; i < 600 && near(y(), i == 0 ? y() : -14); ++i) { put<float>(m + kMobyPosition, hx); put<float>(m + kMobyPosition + 4, hy - 14); put<float>(m + kMobyPosition + 8, get<float>(kHeroAt + kMobyPosition + 8)); frame(); }
            float left = 0, right = 0;
            for (; g_white == 0 && told("dash:") == 0; frame()) { left = std::min(left, x()); right = std::max(right, x()); CHECK(g_bumps == 0); }
            CHECK(g_white == 1 && left < -2 && right < 1 && y() > -9 && y() < -6);  // One side, back, and again.
            // He steps aside as it comes.
            const float from = y();
            for (int i = 0; i < 300 && told("dash: 3 hops, ran") == 0; ++i) { if (how == 1 && y() > from + 0.5f) put<float>(kHeroAt + kMobyPosition, hx + 5); frame(); }
            put<float>(kHeroAt + kMobyPosition, hx);
            CHECK(y() > 1 && y() < 5 && g_white == 2 && g_bumps == (how == 0) && told(how == 0 ? "hit you" : "missed") == 1);
            CHECK(how != 0 || g_bump == std::ceil(4 * kSpecialKinds[kBerserker].damage));
        }
        // The Vendor flees: in the open, by a wall, into a corner, with the water's edge behind it, with him far off, and by
        // a wall it can go round.
        int round = 0;
        for (int how = 0; how < 11; ++how) {
            const auto again = std::exchange(g_restart, nullptr);
            g_body = -1;
            start(0);
            g_restart = again;
            for (int s : g_copy_slots) if (s < 500) { const auto d = copy_data(s); put<std::uint32_t>(d, d + 0x50); put<std::uint8_t>(d + 0x50 + 0x14, 4); put<float>(d + 0x50, 40.0f); put<float>(moby_address(s) + kMobyScale, 1.0f); }
            std::uint32_t m = 0;
            g_asked_special = how == 0 ? 1 : kSpecials;  // Asked for in turn: it follows the Intern.
            while (g_asked_special > 0) g_tick(g_tick_user, 0);
            play(2);
            CHECK(told("special: RUNAWAY VENDOR") >= 1);
            for (int s : out()) if (near(get<float>(moby_address(s) + kMobyScale), kSpecialKinds[kCourier].size)) m = moby_address(s);
            CHECK(m != 0);
            g_body = (int)((m - kMobys) / kMobyBytes);
            const float hx = get<float>(kHeroAt + kMobyPosition), hy = get<float>(kHeroAt + kMobyPosition + 4), hz = get<float>(kHeroAt + kMobyPosition + 8);
            const auto x = [&] { return get<float>(m + kMobyPosition) - hx; };
            const auto y = [&] { return get<float>(m + kMobyPosition + 4) - hy; };
            put<std::uint8_t>(m + kMobyBehavior, 3);
            put<float>(m + kMobyPosition, hx); put<float>(m + kMobyPosition + 4, hy - (how == 4 ? 14 : how == 2 ? 3 : 4)); put<float>(m + kMobyPosition + 8, hz);
            const float from = y();
            if (how == 1) g_wall = hy - 7;   // It has to go along it.
            if (how == 2) g_wall = hy - 3.5f, g_shore = 3;  // No way out: water on both sides.
            if (how == 3) g_shore = std::ceil((std::fabs(hy) + 8) / 4) * 4;
            if (how >= 5) g_wall = hy - 6, g_wall_to = 4, put<float>(m + kMobyPosition, hx + 1);
            put<std::uint8_t>(m + kMobyBehavior, 1);  // Not yet: the map is from before the wall.
            for (int i = 0; i < 700; ++i) frame();
            put<std::uint8_t>(m + kMobyBehavior, 3);
            CHECK(near(y(), from));
            g_bumps = g_white = 0;
            g_log.clear();
            for (int i = 0; i < 300 && told("flee: ran") == 0; ++i) { const float was = y(); frame(); if (how >= 5 && (was + 6) * (y() + 6) < 0) CHECK(x() > 4); CHECK(how != 1 || y() > -7); CHECK(how != 3 || std::fabs(y() + hy) < g_shore); }
            CHECK(g_bumps == 0 && g_white == 0 && told("flee: ran") == (how == 2 || how == 4 ? 0 : 1));
            if (how == 0) CHECK(std::hypot(x(), y()) > 9 && std::hypot(x(), y() - from) < 13.5f);
            if (how == 1) CHECK(std::fabs(x()) > 4);
            if (how == 2 || how == 4) CHECK(near(y(), from) && near(x(), 0));
            CHECK(told(", no map") == 0);
            if (how >= 5) { round += told(" 1 corners") + told(" 2 corners"); }
            g_wall = g_shore = g_wall_to = 1e9f;
        }
        CHECK(round > 0);
        // His trail: kept as he walks on the level's floor, not in the air, on a lift, as Clank, for a port that does not
        // say what he does, or with the navigation off; and the Vendor goes without the map then.
        const auto walk_by = [&] (float to, float height) {
            for (float a = 0; a < to; a += 0.1f) { put<float>(kHeroAt + kMobyPosition, a); put<float>(kHeroAt + kMobyPosition + 8, height); frame(); }
        };
        const auto trail = [&] {  // As the log has it after the time between two lines.
            g_log.clear();
            play(125);
            const auto at = g_log.find("nav: trail of ");
            return at == std::string::npos ? -1 : std::atoi(g_log.c_str() + at + 14);
        };
        for (int how = 0; how < 6; ++how) {
            g_waves = "normal";
            g_navigation = how != 5;
            g_hero_state = how == 1 ? 0x07 : how == 4 ? -1 : 2;
            start(-10000);  // No waves come.
            const auto was = std::exchange(g_restart, nullptr);
            if (how == 3) put<std::uint16_t>(kHeroAt + kMobyClass, kClankHeroClass);
            walk_by(30, how == 2 ? 1.0f : 0.0f);
            const int points = trail();
            CHECK(how == 0 ? points >= 14 && points <= 17 && told("(0 breaks") == 1 : points == (how == 1 ? 0 : how == 2 ? 1 : -1));
            CHECK(told("0x07 1") == (how == 1));
            if (how == 0) {
                // Kept as he starts again in the level, and gone in another.
                hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(0, 1);
                walk_by(30, 0);
                walk_by(4, 0);
                put<float>(kHeroAt + kMobyPosition + 4, 9.0f);
                walk_by(4, 0);
                put<float>(kHeroAt + kMobyPosition + 4, 0.0f);
                CHECK(trail() > points && trail() == -1);
                g_level = 8;
                hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(1, 0);
                CHECK(trail() == 1);
                g_level = 1;
            }
            g_restart = was;
        }
        g_navigation = true;
        // Kept in the mod's folder between visits: as he pauses, and as another level loads; spoilt or shut, it does no harm.
        {
            namespace fs = std::filesystem;
            const fs::path folder = fs::temp_directory_path() / ("dds-trail-" + std::string(disc.version));
            fs::remove_all(folder);
            fs::create_directories(folder);
            g_folder = folder.u8string();
            const fs::path file = folder / ("trail-" + std::string(disc.version) + "-1.bin");
            g_hero_state = 2;
            start(-10000);
            frame();
            CHECK(!fs::exists(file) && told("from the last visit") == 0);
            g_log.clear();
            walk_by(30, 0);
            g_phase = OPENRAC_PLAY_MENU;
            frame();
            CHECK(fs::exists(file) && std::distance(fs::directory_iterator(folder), fs::directory_iterator{}) == 1);
            const auto size = fs::file_size(file);
            const auto when = fs::last_write_time(file);
            g_phase = OPENRAC_PLAY_PLAYING;
            frame();
            g_phase = OPENRAC_PLAY_MENU;
            frame();
            CHECK(fs::last_write_time(file) == when);  // Nothing new, nothing written.
            start(-10000);  // The game started again.
            CHECK(told("nav: trail of level 1 from the last visit: 15 points, 14 links") == 1);
            g_level = 8;
            hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(1, 0);
            walk_by(10, 0);
            g_level = 1;
            hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(1, 0);
            frame();
            CHECK(fs::exists(folder / ("trail-" + std::string(disc.version) + "-8.bin")) && told("nav: trail of level 1 from the last visit") == 2);
            fs::resize_file(file, size - 3);
            start(-10000);
            CHECK(told("is no good, and begins anew") == 1 && told("nav: trail of level 1 from the last visit") == 2);
            walk_by(30, 0);
            g_navigation = false;  // Off: neither read nor written.
            g_phase = OPENRAC_PLAY_MENU;
            fs::remove_all(folder);
            fs::create_directories(folder);
            start(-10000);
            walk_by(30, 0);
            g_phase = OPENRAC_PLAY_MENU;
            frame();
            CHECK(fs::is_empty(folder));
            g_navigation = true;
            fs::remove_all(folder);  // No such folder any more: said once, and the game goes on.
            g_log.clear();
            start(-10000);
            walk_by(30, 0);
            g_phase = OPENRAC_PLAY_MENU;
            frame();
            CHECK(told("can't be kept") == 1);
            g_phase = OPENRAC_PLAY_PLAYING;
            g_folder.clear();
        }
        // From behind: every other one, along his trail, on Harder and up alone; not through a wall, nor with the navigation off.
        const char* const kBehind = "(behind you, on your trail)";
        for (int how = 0; how < 5; ++how) {
            g_hero_state = 2;
            g_navigation = how != 2;
            start(how == 1 ? 0 : 10000);
            const auto was = std::exchange(g_restart, nullptr);
            for (float a = -30; a < 0; a += 0.1f) { put<float>(kHeroAt + kMobyPosition, a); frame(); }  // The camera looks the same way.
            put<float>(kHeroAt + kMobyPosition, 0.0f);
            if (how == 3) for (int i = 0; i < 3; ++i) { g_wall = 0.3f; g_wall_to = -10.0f; }
            if (how == 4) g_hero_state = 7;  // He may be in the air as it comes.
            g_log.clear();
            g_asked = 1;
            g_tick(g_tick_user, 0);
            bool warned = false;
            int first = -1;  // The warning is there before the first that comes from behind is.
            for (int i = 0; i < 20 * disc.ticks_per_second; ++i) {
                frame();
                if (shows("WATCH YOUR BACK!")) warned = true, first = first < 0 ? i : first;
                if (told(kBehind) > 0 && first >= 0 && first < (1 << 20)) { CHECK(i - first >= 0.8 * disc.ticks_per_second); first = 1 << 20; }
            }
            const int came = told("wave: enemy "), back = told(kBehind);
            CHECK(came >= 2 && warned == (back > 0));
            CHECK(how == 0 || how == 4 ? back >= 1 && back <= came / 2 : back == 0);
            for (std::size_t at = 0; (at = g_log.find("wave: enemy ", at)) != std::string::npos; ++at) {
                const auto line = g_log.substr(at, g_log.find('\n', at) - at);
                const float x = (float)std::atof(line.c_str() + line.find(" at ") + 4);
                if (line.find(kBehind) != std::string::npos) CHECK(x <= -14 && x >= -35);
            }
            g_wall = g_wall_to = 1e9f;
            g_restart = was;
        }
        g_navigation = true;
        g_hero_state = 0;
        put<float>(kHeroAt + kMobyPosition, 0.0f);
        // Led round a wall: a Swamp Beast that runs straight to the place in its data, as the game's does. Running or walking home,
        // by the map or from farther off by his trail; not with the navigation off, nor where there is no way.
        for (int how = 0; how < 6; ++how) {
            g_hero_state = 2;
            g_navigation = how != 2;
            g_specials_on = false;
            g_shore = 1e9f;
            start(0);
            const auto was = std::exchange(g_restart, nullptr);
            const auto him = [] (float x, float y) { put<float>(kHeroAt + kMobyPosition, x); put<float>(kHeroAt + kMobyPosition + 4, y); frame(); };
            g_wall = -6, g_wall_to = how == 3 ? 1e9f : 4;
            if (how == 4) { for (float y = -40; y < -5; y += 0.1f) him(8, y); for (float y = -5; y < 0; y += 0.1f) him(8, y); for (float x = 8; x > 0; x -= 0.1f) him(x, 0); }
            him(0, 0);
            g_asked = 1;
            g_tick(g_tick_user, 0);
            play(1);
            const auto m = moby_address(out().at(0));
            for (int s : out()) put<std::uint8_t>(moby_address(s) + kMobyState, moby_address(s) == m ? 2 : 0xFD);  // It alone.
            put<std::uint8_t>(m + kMobyBehavior, 3);
            { const auto d = get<std::uint32_t>(m + kMobyPvars); put<std::uint32_t>(d, d + 0x50); put<std::uint8_t>(d + 0x50 + 0x14, 4); put<float>(d + 0x50, 40.0f); }
            const std::uint32_t data = get<std::uint32_t>(m + kMobyPvars), goal = data + (how == 1 ? 0x200 : 0x2E0);
            put<std::uint8_t>(m + kMobyState, how == 1 ? 0 : 2);
            put<float>(m + kMobyPosition, how == 4 ? 8.0f : 1.0f), put<float>(m + kMobyPosition + 4, how == 4 ? -36.0f : -12.0f), put<float>(m + kMobyPosition + 8, 0.0f);
            g_log.clear();
            g_most_faces = 0;
            const auto x = [&] { return get<float>(m + kMobyPosition); };
            const auto y = [&] { return get<float>(m + kMobyPosition + 4); };
            double seconds = 0;
            for (; seconds < 40 && std::hypot(x(), y()) > 3; seconds += 1.0 / disc.ticks_per_second) {
                // The game's update: a step to the place in its data, not through the wall; then, as it chases, his place there.
                const float gx = get<float>(goal), gy = get<float>(goal + 4), far = std::hypot(gx - x(), gy - y()), step = std::min(far, 6.0f / (float)disc.ticks_per_second);
                const bool hit = how == 5 && seconds > 1 && seconds < 2;  // Thrown by a hit for a while.
                put<std::uint8_t>(m + kMobyBehavior, hit ? 5 : 3);
                if (far > 0.01f && !hit) {
                    const float nx = x() + step * (gx - x()) / far, ny = y() + step * (gy - y()) / far;
                    if (!((y() + 6) * (ny + 6) <= 0 && x() < g_wall_to)) put<float>(m + kMobyPosition, nx), put<float>(m + kMobyPosition + 4, ny);
                }
                if (how != 1) put<float>(goal, 0.0f), put<float>(goal + 4, 0.0f), put<float>(goal + 8, 0.0f);
                frame();
                if (hit) CHECK(near(get<float>(goal), 0) && near(get<float>(goal + 4), 0));
            }
            CHECK((std::hypot(x(), y()) <= 3) == (how != 2 && how != 3));
            CHECK(how == 2 ? told("route: ") == 0 : told("led, by") >= (how != 3));
            if (how == 3) CHECK(told("found no way") >= 1 && told("led, by") == 0);
            if (how == 4) CHECK(told("led, by your trail") >= 1);
            if (how == 0) CHECK(told("led, by the map") == 1 && told("let go") == 1 && seconds < 10);
            put<float>(kHeroAt + kMobyPosition, 0.0f), put<float>(kHeroAt + kMobyPosition + 4, 0.0f);
            g_wall = g_wall_to = 1e9f;
            g_specials_on = true;
            g_restart = was;
        }
        g_navigation = true;
        // The other kinds: each in the state in which its code walks to a place, and let go in the one it fights in. And on
        // Harder and up one that could come straight comes round by his side.
        g_reach = "all";
        struct Kind { int kind, level, state, behavior; std::uint32_t goal; int led, led_behavior, after; };
        for (const Kind& k : {Kind{2501, 2, 10, 2, 0x340, 6, 2, 10}, Kind{2638, 2, 9, 2, 0x2F0, 5, 2, 9}, Kind{2502, 8, 8, 0, 0x3F0, 7, 1, 7}, Kind{2466, 1, 2, 3, 0x2E0, 2, 3, 2}})
        for (int how = 0; how < 3; ++how) {  // Round a wall; round to his side; straight, as it is not so hard.
            g_specials_on = false;
            g_kind = k.kind;
            g_level = k.level;
            CHECK(load(&api, handle) == 0);
            start(how == 1 ? 10000 : 0);
            const auto was = std::exchange(g_restart, nullptr);
            put<float>(kHeroAt + kMobyPosition, 0.0f), put<float>(kHeroAt + kMobyPosition + 4, 0.0f);
            frame();
            g_asked = 1;
            g_tick(g_tick_user, 0);
            play(1);
            const auto m = moby_address(out().at(0));
            for (int s : out()) if (moby_address(s) != m) put<std::uint8_t>(moby_address(s) + kMobyState, 0xFD);
            const std::uint32_t data = get<std::uint32_t>(m + kMobyPvars), goal = data + k.goal;
            put<std::uint32_t>(data, data + 0x20), put<std::uint8_t>(data + 0x20 + 0x14, 4), put<float>(data + 0x20, 40.0f);
            put<std::uint8_t>(m + kMobyState, k.state), put<std::uint8_t>(m + kMobyBehavior, k.behavior);
            put<float>(m + kMobyPosition, 1.0f), put<float>(m + kMobyPosition + 4, how == 0 ? -12.0f : -18.0f), put<float>(m + kMobyPosition + 8, 0.0f);
            if (how == 0) g_wall = -6, g_wall_to = 4;
            g_log.clear();
            const auto x = [&] { return get<float>(m + kMobyPosition); };
            const auto y = [&] { return get<float>(m + kMobyPosition + 4); };
            float wide = 0;
            double seconds = 0;
            int led = 0;
            bool done = false;
            for (; seconds < 40 && std::hypot(x(), y()) > 3.5f; seconds += 1.0 / disc.ticks_per_second) {
                const int state = get<std::uint8_t>(m + kMobyState);
                const bool follows = state == k.led && get<std::uint8_t>(m + kMobyBehavior) == k.led_behavior && !(k.kind == 2502 && get<std::int32_t>(data + 0x44C) == 0);
                const float gx = follows ? get<float>(goal) : 0, gy = follows ? get<float>(goal + 4) : 0, far = std::hypot(gx - x(), gy - y()), step = std::min(far, 6.0f / (float)disc.ticks_per_second);
                if (far > 0.01f) {
                    const float nx = x() + step * (gx - x()) / far, ny = y() + step * (gy - y()) / far;
                    if (!((y() - g_wall) * (ny - g_wall) <= 0 && x() < g_wall_to)) put<float>(m + kMobyPosition, nx), put<float>(m + kMobyPosition + 4, ny);
                }
                if (k.kind == 2466) put<float>(goal, 0.0f), put<float>(goal + 4, 0.0f), put<float>(goal + 8, 0.0f);
                frame();
                wide = std::max(wide, std::fabs(x()));
                if (told("route: class " + std::to_string(k.kind) + " led") == 1 && told("let go") == 0) {
                    ++led;
                    CHECK(get<std::uint8_t>(m + kMobyState) == k.led && get<std::uint8_t>(m + kMobyBehavior) == k.led_behavior);
                    if (k.kind == 2502) CHECK(get<std::int32_t>(data + 0x44C) >= 30 && get<std::int32_t>(data + 0x440) >= 30);
                } else if (led > 0 && !done) {
                    done = true;
                    CHECK(get<std::uint8_t>(m + kMobyState) == k.after && (k.kind != 2502 || get<std::int32_t>(data + 0x44C) == 0));
                }
            }
            CHECK(std::hypot(x(), y()) <= 3.5f && seconds < 15 && (led > 20) == (how != 2));
            CHECK(how == 2 ? wide < 1.5f : wide > 4);
            CHECK(told("led round to your side") == (how == 1));
            g_wall = g_wall_to = 1e9f;
            g_restart = was;
        }
        g_kind = 2466;
        g_level = 1;
        g_reach = "tested";
        g_specials_on = true;
        CHECK(load(&api, handle) == 0);
        g_hero_state = 0;
        // The other kinds that have the moves: Brute, Crawler, Chickenbot. Each makes both, and no hit that leaves it alive throws it.
        g_reach = "all";  // The Crawler is not one of the tested.
        CHECK(load(&api, handle) == 0);
        int last = -1;
        for (const auto& [kind, level, fights, state] : {std::array{2501, 2, 2, 10}, std::array{2502, 8, 0, 8}, std::array{2638, 2, 2, 9}})
        for (int how = 0; how < 4; ++how) {
            const auto again = std::exchange(g_restart, nullptr);
            g_body = -1;
            g_kind = kind;
            g_level = level;
            start(0);
            g_restart = again;
            for (int s : g_copy_slots) if (s < 500) { const auto d = copy_data(s); put<std::uint32_t>(d, d + 0x20); put<std::uint8_t>(d + 0x20 + 0x14, 4); put<float>(d + 0x20, 40.0f); put<float>(moby_address(s) + kMobyScale, 1.0f); put<std::uint8_t>(moby_address(s) + kMobyState, 1);
                put<std::uint32_t>(d + kDataReact, d + 0x60); put<float>(d + 0x60 + kReactSmall, 0.1f); put<float>(d + 0x60 + kReactBig, 0.5f); put<std::uint8_t>(d + 0x60 + kReactNoSmall, 0); }
            const int special = how % 2 == 0 ? kBrute : kBerserker;
            const std::string move = special == kBrute ? "charge: " : "dash: ";
            std::uint32_t m = 0;
            put<float>(kEnemyInfo + kClassScale, 0.5f);
            g_asked_special = (special - last + kSpecials - 1) % kSpecials + 1;  // Asked for in turn.
            last = special;
            while (g_asked_special > 0) g_tick(g_tick_user, 0);
            play(2);
            for (int s : out()) if (near(get<float>(moby_address(s) + kMobyScale), kSpecialKinds[special].size * (kind == 2502 ? 1.7f * 0.5f : 1.0f))) m = moby_address(s);
            CHECK(m != 0);
            g_body = (int)((m - kMobys) / kMobyBytes);
            const auto d = get<std::uint32_t>(m + kMobyPvars);
            const auto st = [&] { return (int)get<std::uint8_t>(m + kMobyState); };
            // Whether the game would have a hit of all its health, that leaves it alive, throw it.
            const auto thrown = [&] { const auto r = d + 0x60; return get<float>(r + kReactSmall) <= 1 || get<float>(r + kReactBig) <= 1 || get<std::uint8_t>(r + kReactNoSmall) == 0; };
            const auto as_before = [&] { const auto r = d + 0x60; return get<float>(r + kReactSmall) == 0.1f && get<float>(r + kReactBig) == 0.5f && get<std::uint8_t>(r + kReactNoSmall) == 0; };
            CHECK(as_before());
            const float hx = get<float>(kHeroAt + kMobyPosition), hy = get<float>(kHeroAt + kMobyPosition + 4), hz = get<float>(kHeroAt + kMobyPosition + 8);
            put<std::uint16_t>(m + kMobyFlags, get<std::uint16_t>(m + kMobyFlags) | kFlagHasBlocks);
            put<std::uint8_t>(m + kMobyState, (std::uint8_t)state);
            put<std::uint8_t>(m + kMobyBehavior, (std::uint8_t)fights);
            g_bumps = g_white = 0;
            g_log.clear();
            for (int i = 0; i < 600 && g_white == 0; ++i) {
                if (get<float>(m + kMobyPitch) == 0 && near(get<float>(m + kMobyPosition), hx) == (i > 0) && i < 200 && st() == state) { put<float>(m + kMobyPosition, hx); put<float>(m + kMobyPosition + 4, hy - 12); put<float>(m + kMobyPosition + 8, hz); }
                frame();
            }
            CHECK(g_white >= 1 && st() == (kind == 2501 ? 6 : state) && !thrown());
            if (kind == 2502) CHECK(get<float>(d + 0x460) == 0 && get<float>(d + 0x464) == 0);
            if (how >= 2) {
                // Thrown all the same, as by one that kills it.
                put<std::uint8_t>(m + kMobyState, kind == 2501 ? 16 : kind == 2502 ? 9 : 11);
                put<std::uint8_t>(m + kMobyBehavior, 3);
                const int was = st();
                for (int i = 0; i < 60; ++i) frame();
                CHECK(told((move + "broken off").c_str()) == 1 && g_bumps == 0 && st() == was && (kind == 2502 || get<float>(m + kMobyPitch) == 0) && as_before());
                continue;
            }
            for (int i = 0; i < 300 && told("hit you") == 0 && told("missed") == 0; ++i) frame();
            CHECK(told("hit you") == 1 && g_bumps == 1 && get<float>(m + kMobyPosition + 4) > hy + 1 && st() == state);
            for (int i = 0; i < 60; ++i) frame();
            CHECK(as_before());
        }
        g_reach = "tested";
        g_untested_copies = 0;
        CHECK(load(&api, handle) == 0);
        g_kind = 2466;
        g_level = 1;
        g_body = -1;
        // One that the game leaves there with no health (a Swamp Beast of 0.11.0) is taken away: counted
        // once, its bar closed. Not while it still falls.
        {
            const auto again = std::exchange(g_restart, nullptr);
            start(0);
            g_restart = again;
            for (int s : g_copy_slots) if (s < 500) { const auto d = copy_data(s); put<std::uint32_t>(d, d + 0x50); put<float>(d + 0x50, 40.0f); }
            ++g_asked_special;
            g_tick(g_tick_user, 0);
            play(6);
            g_killed.clear();
            g_log.clear();
            CHECK(!out().empty());
            const int one = out().front();
            put<float>(copy_data(one) + 0x50, 0.0f);
            play(4);
            CHECK(g_killed.empty());
            play(2);
            CHECK(g_killed == std::vector<int>{one} && told("had no health left but stayed") == 1);
            play(10);
            CHECK(g_killed.size() == 1 && told("had no health left but stayed") == 1);
        }
        // They come by themselves too, but not when switched off.
        for (bool on : {true, false}) {
            g_specials_on = on;
            g_settings(g_settings_user);
            start(10000);
            g_painted = 0;
            for (int i = 0; i < 20; ++i) {
                play(100);
                for (int s : out()) put<std::uint8_t>(moby_address(s) + kMobyState, 0xFE);
            }
            CHECK((g_painted > 0) == on);
        }
        g_specials_on = false;

        // Drops: none in good shape; more the worse he is, and more when it eases off.
        g_drops_on = true;
        g_settings(g_settings_user);
        const auto drop = [&] (int difficulty, int health, int rounds) {
            start(difficulty);
            g_orbs = 0;
            g_ammo_items.clear();
            for (int i = 0; i < 12; ++i) {
                put<std::int32_t>(disc.hero + kHeroHealth, health);
                put<std::int32_t>(ammo, rounds);
                kill_fresh(moby_address(i % 8));
            }
            return std::make_pair(g_orbs / 5, (int)g_ammo_items.size());
        };
        CHECK(drop(0, 100, 900) == std::make_pair(0, 0));
        const auto low = drop(0, 20, 100);
        CHECK(low.first >= 3 && low.first <= 6 && low.second >= 3 && low.second <= 7);
        CHECK(drop(-10000, 20, 100).first > low.first && drop(10000, 20, 100).first < low.first);
        const auto orb = moby_address(900);
        CHECK(get<std::uint32_t>(orb + kMobyParent) == orb && (get<std::uint16_t>(orb + kMobyFlags) & 0x41) == 0x41 && get<float>(orb + kMobyPosition + 8) > 0.5f && get<float>(orb + 0xE8) == 1.0f);
        CHECK(drop(0, 100, 100).first == 0 && drop(0, 20, 900).second == 0);
        // The same one twice counts once; one far off drops nothing.
        start(-10000);
        put<std::int32_t>(disc.hero + kHeroHealth, 1);
        g_orbs = 0;
        kill(moby_address(0));
        kill(moby_address(0));
        CHECK(g_orbs == 5);
        put<float>(moby_address(1) + kMobyPosition, 90.0f);
        kill(moby_address(1));
        CHECK(g_orbs == 5);
        // On Grelbin, with no blue crates, a purple one: a blue one's sound crashed the game (0.22.0). None in a level with neither.
        for (const int level : {19, 15, 1}) {
            g_level = level;
            start(-10000);
            put<std::int32_t>(disc.hero + kHeroHealth, 1);
            g_orbs = 0;
            put<std::uint8_t>(0x6F0000u + kOrbPurple, 9);
            kill(moby_address(0));
            CHECK(g_orbs == (level == 1 ? 5 : level == 19 ? 1 : 0));
            CHECK(get<std::uint8_t>(0x6F0000u + kOrbPurple) == (level == 1 ? 0 : level == 19 ? 1 : 9));
        }
        g_drops_on = false;
        g_waves = "off";
        g_world = false;
        g_lines = g_settled = 0;
        g_settings(g_settings_user);

        // The arenas: more in the rounds, up to those that wait; the round being fought, a clock's
        // challenge and a cage are the game's.
        for (int level : {2, 11}) {
            const Arena& a = kArenas[level == 2 ? 0 : 1];
            g_arena_scene = g_level = level;
            const auto table = a.table + 0x10u, challenge = 0x540000u, rounds = 0x550000u, data = 0x530000u;
            const auto row = [&] (int c, int r) { return rounds + c * 0x1000u + r * a.round_bytes; };
            const auto begin = [&] (int difficulty) {
                g_save = {1, (std::uint8_t)((std::uint16_t)difficulty >> 8), (std::uint8_t)difficulty};
                g_phase = OPENRAC_PLAY_FRONT_END;
                frame();
                lay_game();
                put<std::uint32_t>(moby_address(40) + kMobyPvars, data);
                put<std::int32_t>(data + a.group, 7);
                for (int c = 0; c < a.challenges; ++c) {
                    put<std::uint32_t>(table + 4 * c, challenge + 0x20 * c);
                    put<std::int16_t>(challenge + 0x20 * c, (std::int16_t)a.rounds[c]);
                    put<std::uint32_t>(challenge + 0x20 * c + 4, row(c, 0));
                    for (int r = 0; r < a.rounds[c]; ++r) put<std::int16_t>(row(c, r), 5);
                }
                if (a.cage) put<std::uint8_t>(row(1, 0) + a.cage, 1);
                hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(1, 0);
                g_phase = OPENRAC_PLAY_PLAYING;
                frame();
            };
            const auto count = [&] (int c, int r) { return get<std::int16_t>(row(c, r)); };
            begin(0);
            CHECK(count(0, 0) == 5);
            begin(10000);
            CHECK(count(0, 0) == 8 && count(0, 5) == 8 && count(5, 0) == 5 && count(1, 0) == (a.cage ? 5 : 8));
            CHECK(get<std::int16_t>(row(0, 0) + 2) == 0);
            put<std::uint8_t>(moby_address(40) + kMobyState, kArenaFights);
            put<std::int16_t>(data + a.wave, 2);
            press(1);  // Very easy, in the third round: that one stays, the next has three.
            frame();
            CHECK(count(0, 2) == 8 && count(0, 3) == 3 && count(0, 1) == 3);
            put<std::uint8_t>(moby_address(40) + kMobyState, 1);
            frame();
            CHECK(count(0, 2) == 3);
            press(0);
            begin(0);
            put<std::uint32_t>(table, 0);  // Not the arena it knows: untouched.
            put<std::int16_t>(row(0, 0), 5);
            hook<std::int32_t (*)(std::int32_t, std::int32_t)>("rac2.level.load")(1, 0);
            press(5);
            frame();
            CHECK(count(0, 0) == 5);
            press(0);
        }
        g_arena_scene = 0;
        g_level = 1;

        // A ship level is left alone.
        g_level = 5;
        start(10000);
        CHECK(near(hit(kMobys, kShot), 10));
        hurt(3);
        CHECK(g_damage == 3);
        g_level = 1;
    }

    // All possible: the untested one too, copied once at most; never one whose copies failed.
    CHECK(g_untested_copies == 0);
    g_reach = "all";
    CHECK(load(&api, handle) == 0);
    start(10000);
    CHECK(g_copies == 13 && g_untested_copies == 1);
    g_untested = 3889;
    start(10000);
    CHECK(g_copies == 12 && g_untested_copies == 1);
    start(-10000);
    CHECK(g_copies == 0 && g_kills == 3);
    g_reach = "tested";

    // The live numbers.
    g_display = "live";
    CHECK(load(&api, handle) == 0);
    start(10000);
    CHECK(g_notice.find("DDS +1.00 Very hard") == 0);
    std::printf("  %s\nok\n", g_notice.c_str());
}
