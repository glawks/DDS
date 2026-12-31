// SPDX-License-Identifier: GPL-3.0-or-later

#include "director.h"

#include <algorithm>
#include <cmath>

namespace dds {
namespace {

// ---- Tuning: how the level moves ----

constexpr double kKillStep = 0.012;      // Up for each kill...
constexpr int kCleanStreak = 6;          // ...and from this many kills without being hit,
constexpr double kCleanBonus = 1.5;      // this much more.
constexpr double kHurtStep = 0.15;       // Down for losing a full bar of health.
constexpr double kDeathStep = 0.20;      // Down for a death in a fight,
constexpr double kFallStep = 0.05;       // for one with no hit,
constexpr double kRepeatDeathStep = 0.08;  // and for each one in a fight soon after another, more,
constexpr int kMostRepeats = 3;          // up to this many.
constexpr int kForgiveKills = 15;        // Kills in a row without a hit that end a run of deaths.

constexpr double kLeastShare = 0.5;      // Of a kill's or a hit's step in a crowd,
constexpr double kMostShare = 1.5;       // and where enemies were left out.

// ---- Tuning: what the level does, at the easiest (-1) and the hardest (1) ----

struct Range {
    double easiest;
    double hardest;
};

constexpr Range kEnemyDamage{0.5, 2.0};
constexpr Range kEnemyHealth{0.75, 1.6};
constexpr Range kGunDamage{1.35, 0.8};
constexpr Range kAmmoUse{0.6, 1.3};
constexpr Range kAmmoPickup{1.75, 0.75};
constexpr double kExtraEnemies = 1.5;  // Copies per enemy at the hardest.
constexpr double kLoneHealth = 1.0;    // More health at the hardest for a lone one that cannot be.
constexpr double kFewerEnemies = 0.4;  // Share left out at the easiest,
constexpr double kMostFewer = 0.6;     // and the most at any strength.

// Below this much ammo, pickups give up to kLowAmmoBonus more, whatever the level.
constexpr double kLowAmmo = 0.25;
constexpr double kLowAmmoBonus = 0.5;

// The levels between tiers, and the give around each.
constexpr double kTierEdges[] = {-0.6, -0.2, 0.2, 0.6};
constexpr double kTierGive = 0.05;

constexpr std::uint8_t kFormat = 1;

// The multiplier at `level`: 1 at 0, evenly in proportion on the way to either end.
double blend(const Range& range, double level, double strength) {
    const double end = level < 0.0 ? range.easiest : range.hardest;
    return std::pow(end, std::fabs(level) * strength);
}

double pace_scale(Pace pace) {
    return pace == Pace::Slow ? 0.5 : pace == Pace::Fast ? 2.0 : 1.0;
}

// How much being hurt counts, against kills.
double style_scale(Style style) {
    return style == Style::Relaxed ? 1.5 : style == Style::Tough ? 0.6 : 1.0;
}

}  // namespace

int Accumulator::take(double amount) {
    m_carry += std::max(0.0, amount);
    const double whole = std::floor(m_carry + 1e-9);
    m_carry = std::max(0.0, m_carry - whole);
    return static_cast<int>(whole);
}

void Director::configure(const Settings& settings) {
    m_settings = settings;
    const double form = m_form;
    set_level(m_level);
    m_form = form;
}

void Director::set_level(double level) {
    // Not a number: the original game.
    if (!std::isfinite(level)) {
        level = 0.0;
    }

    m_level = std::clamp(
        level, m_settings.allow_easier ? -1.0 : 0.0, m_settings.allow_harder ? 1.0 : 0.0
    );
    m_form = std::clamp(level, -1.0, 1.0);
}

void Director::move(double step) {
    // Smaller steps near the end it is heading for, full ones coming back.
    const auto moved = [&](double from) {
        const double room = step > 0.0 ? 1.0 - std::max(from, 0.0) : 1.0 + std::min(from, 0.0);
        return from + step * room * pace_scale(m_settings.pace);
    };
    const double form = std::clamp(moved(m_form), -1.0, 1.0);

    if (!m_settings.fixed) {
        set_level(moved(m_level));
    }

    m_form = form;
}

void Director::killed() {
    ++m_streak;

    if (m_streak >= kForgiveKills) {
        m_deaths = 0;
    }

    move(m_share * kKillStep * (m_streak >= kCleanStreak ? kCleanBonus : 1.0));
}

void Director::hurt(double share_of_max_health) {
    if (!(share_of_max_health > 0.0)) {
        return;
    }

    m_streak = 0;
    move(-m_share * kHurtStep * std::min(share_of_max_health, 1.0) * style_scale(m_settings.style));
}

void Director::died() {
    m_streak = 0;
    const int repeats = std::min(m_deaths, kMostRepeats);
    ++m_deaths;
    move(-(kDeathStep + kRepeatDeathStep * repeats) * style_scale(m_settings.style));
}

void Director::fell() {
    m_streak = 0;
    move(-kFallStep * style_scale(m_settings.style));
}

void Director::set_crowd(double enemies_per_own) {
    m_share = enemies_per_own > 0.0 ? std::clamp(1.0 / enemies_per_own, kLeastShare, kMostShare) : 1.0;
}

Values Director::values(double ammo_reserve) const {
    Values out;
    const double strength = m_settings.strength;
    const double now = level();

    if (m_settings.enemy_strength) {
        out.enemy_damage = blend(kEnemyDamage, now, strength);
        out.enemy_health = blend(kEnemyHealth, now, strength);
    }

    if (m_settings.gun_power) {
        out.gun_damage = blend(kGunDamage, now, strength);
    }

    if (m_settings.ammo) {
        out.ammo_use = blend(kAmmoUse, now, strength);
        out.ammo_pickup = blend(kAmmoPickup, now, strength);

        // Running low: more from pickups.
        if (ammo_reserve < kLowAmmo) {
            const double need = (kLowAmmo - std::max(ammo_reserve, 0.0)) / kLowAmmo;
            out.ammo_pickup *= 1.0 + kLowAmmoBonus * need;
        }
    }

    if (m_settings.enemy_count) {
        out.extra_enemies = std::max(0.0, now) * kExtraEnemies * strength;
        out.lone_health = 1.0 + std::max(0.0, now) * kLoneHealth * strength;
        out.fewer_enemies = std::min(kMostFewer, std::max(0.0, -now) * kFewerEnemies * strength);
    }

    return out;
}

int Director::tier() {
    const double now = level();

    // Up while past the next edge, down while past the one below, each by the give.
    while (m_tier < 2 && now > kTierEdges[m_tier + 2] + kTierGive) {
        ++m_tier;
    }

    while (m_tier > -2 && now < kTierEdges[m_tier + 1] - kTierGive) {
        --m_tier;
    }

    return m_tier;
}

const char* tier_name(int tier) {
    static const char* const kNames[] = {"Very easy", "Easier", "Normal", "Harder", "Very hard"};
    return kNames[std::clamp(tier, -2, 2) + 2];
}

std::vector<std::uint8_t> encode_level(double level) {
    const auto fixed = static_cast<std::int16_t>(std::lround(std::clamp(level, -1.0, 1.0) * 10000.0));
    const auto bits = static_cast<std::uint16_t>(fixed);
    return {kFormat, static_cast<std::uint8_t>(bits >> 8), static_cast<std::uint8_t>(bits & 0xFF)};
}

bool decode_level(const std::vector<std::uint8_t>& bytes, double& level) {
    if (bytes.size() != 3 || bytes[0] != kFormat) {
        return false;
    }

    const auto bits = static_cast<std::uint16_t>(bytes[1] << 8 | bytes[2]);
    level = std::clamp(static_cast<std::int16_t>(bits) / 10000.0, -1.0, 1.0);
    return true;
}

}  // namespace dds
