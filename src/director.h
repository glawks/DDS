// SPDX-License-Identifier: GPL-3.0-or-later
//
// The director: turns how the player is doing into a level from -1 (easiest) to 1 (hardest), 0
// being the original game, and that level into multipliers. No game memory here, so it can be
// tested alone. The numbers to tune are the constants at the top of director.cpp.

#pragma once

#include <cstdint>
#include <vector>

namespace dds {

enum class Style { Relaxed, Balanced, Tough };
enum class Pace { Slow, Normal, Fast };

struct Settings {
    Style style = Style::Balanced;
    Pace pace = Pace::Normal;
    double strength = 1.0;  // Scales how far every multiplier goes.
    bool allow_easier = true;
    bool allow_harder = true;
    bool enemy_strength = true;
    bool gun_power = true;
    bool ammo = true;
    bool enemy_count = true;
    bool fixed = false;        // Held at fixed_level: nothing the player does moves it.
    double fixed_level = 0.0;  // Past allow_easier and allow_harder, being asked for.
};

// What plays now. Everything is 1 (and 0 copies, 0 left out) at level 0.
struct Values {
    double enemy_damage = 1.0;  // Times each hit on Ratchet.
    double enemy_health = 1.0;  // Enemies take 1/this of each hit.
    double gun_damage = 1.0;    // Times each gun hit.
    double ammo_use = 1.0;      // Times the rounds a shot takes.
    double ammo_pickup = 1.0;   // Times the rounds a pickup gives.
    double extra_enemies = 0.0; // Copies per enemy, on average.
    double fewer_enemies = 0.0; // Share of the enemies left out.
    double lone_health = 1.0;   // Times the health of a lone enemy that cannot be copied.
};

// Whole units from a fractional rate: 0.5 gives 0, 1, 0, 1...
class Accumulator {
public:
    int take(double amount);

private:
    double m_carry = 0.0;
};

class Director {
public:
    void configure(const Settings& settings);
    const Settings& settings() const { return m_settings; }

    // The level that plays: the fixed one, or the player's own.
    double level() const { return m_settings.fixed ? m_settings.fixed_level : m_level; }

    // The player's own, which waits unchanged while a fixed one plays.
    double own_level() const { return m_level; }

    // How the player is doing, -1 to 1: as the own level moves, but also while a fixed one plays
    // and past what is allowed.
    double form() const { return m_form; }
    void set_level(double level);

    // What the player did.
    void killed();
    void hurt(double share_of_max_health);
    void died();
    void fell();  // Died with no hit: a fall, a crusher. Says little of how they fight.

    // Enemies there are now for each one the level put there. With more of them there are more kills
    // and more hits for the same stretch of the game, so each moves the level less, and the other way.
    void set_crowd(double enemies_per_own);

    // `ammo_reserve`: how full the owned guns are on average, 0 to 1 (1 when there are none).
    Values values(double ammo_reserve) const;

    // -2 (easiest) to 2 (hardest). Has some give, so it does not flicker at an edge.
    int tier();

    int streak() const { return m_streak; }

private:
    void move(double step);

    Settings m_settings;
    double m_level = 0.0;
    double m_form = 0.0;
    double m_share = 1.0;  // Of a step, for the crowd.
    int m_streak = 0;  // Kills since the last hit taken.
    int m_deaths = 0;  // Deaths with few kills between them.
    int m_tier = 0;
};

const char* tier_name(int tier);

// The director's memory as kept with a save, and back. False for bytes it cannot read.
std::vector<std::uint8_t> encode_level(double level);
bool decode_level(const std::vector<std::uint8_t>& bytes, double& level);

}  // namespace dds
