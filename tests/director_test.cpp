// SPDX-License-Identifier: GPL-3.0-or-later
// The director alone: which way each event moves it, its limits, and what it answers.
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "floor_map.h"
#include "director.h"
#include "engaged.h"
#include "ground.h"
#include "pacer.h"
#include "reinforcements.h"
#include "relief.h"
#include "charge.h"
#include "pose.h"
#include "ranks.h"
#include "routes.h"
#include "trails.h"

#define CHECK(c) \
    do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

using namespace dds;

static bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

// Where a player ends up who loses `loss` of their health every `kills` kills.
static double settles(Style style, int kills, double loss, Pace pace = Pace::Normal, int rounds = 300) {
    Director d;
    Settings s;
    s.style = style;
    s.pace = pace;
    d.configure(s);
    for (int i = 0; i < rounds; ++i) {
        for (int k = 0; k < kills; ++k) d.killed();
        d.hurt(loss);
    }
    return d.level();
}

// A player who loses about `loss` of their health for each enemy of the original game, through many
// fights with four of its own enemies each and as many more as the level adds. A model, not a
// measurement: damage grows with enemy damage and with the time an enemy takes to kill.
struct Played {
    double level = 0.0;  // On average over the second half.
    int fights = -1;     // Until it was first over 0.2.
};

static Played play(double loss, double from, bool crowd = true) {
    Director d;
    d.configure({});
    d.set_level(from);
    Played out;
    double health = 1.0, chance = 0.0;
    constexpr int kFights = 1200;

    for (int fight = 0; fight < kFights; ++fight) {
        const Values v = d.values(1.0);
        const double many = 1.0 + v.extra_enemies - v.fewer_enemies;
        d.set_crowd(crowd ? many : 1.0);

        for (double enemy = 0.0; enemy < 4.0 * many; enemy += 1.0) {
            chance = std::fmod(chance + 0.6180339887, 1.0);
            const double hit = 2.0 * chance * loss * v.enemy_damage * v.enemy_health / v.gun_damage;
            d.hurt(std::fmin(hit, health));
            health -= hit;
            if (health <= 0.0) { d.died(); health = 1.0; }
            health = std::fmin(1.0, health + loss);
            d.killed();
        }

        if (out.fights < 0 && d.level() > 0.2) out.fights = fight;
        if (fight >= kFights / 2) out.level += d.level() / (kFights - kFights / 2);
    }

    return out;
}

int main() {
    // The original game at the start.
    Director d;
    d.configure({});
    Values v = d.values(1.0);
    CHECK(v.enemy_damage == 1.0 && v.enemy_health == 1.0 && v.gun_damage == 1.0 && v.ammo_use == 1.0
          && v.ammo_pickup == 1.0 && v.extra_enemies == 0.0 && v.fewer_enemies == 0.0);

    // Good play: everything harder. Never past 1.
    for (int i = 0; i < 5000; ++i) d.killed();
    CHECK(d.level() > 0.95 && d.level() <= 1.0 && d.tier() == 2);
    d.set_level(1.0);
    v = d.values(1.0);
    CHECK(near(v.enemy_damage, 2.0) && near(v.enemy_health, 1.6) && near(v.gun_damage, 0.8)
          && near(v.ammo_use, 1.3) && near(v.ammo_pickup, 0.75) && near(v.extra_enemies, 1.5)
          && v.fewer_enemies == 0.0);

    // Deaths: everything easier. Never past -1.
    for (int i = 0; i < 50; ++i) d.died();
    CHECK(d.level() < -0.95 && d.level() >= -1.0 && d.tier() == -2);
    d.set_level(-1.0);
    v = d.values(1.0);
    CHECK(near(v.enemy_damage, 0.5) && near(v.enemy_health, 0.75) && near(v.gun_damage, 1.35)
          && near(v.ammo_use, 0.6) && near(v.ammo_pickup, 1.75) && v.extra_enemies == 0.0
          && near(v.fewer_enemies, 0.4));

    // A second death soon after counts more than the first.
    Director once;
    once.configure({});
    once.died();
    const double first = -once.level();
    once.set_level(0.0);
    once.died();
    CHECK(-once.level() > first);

    // A fall costs a quarter of a death in a fight, and does not make the next one cost more.
    Director fallen;
    fallen.configure({});
    fallen.fell();
    CHECK(near(fallen.level() * 4, -first));
    fallen.set_level(0.0);
    fallen.died();
    CHECK(near(fallen.level(), -first));

    // In a crowd each kill and hit counts for less, and within limits.
    const auto step = [] (double crowd, bool kill) {
        Director one;
        one.configure({});
        one.set_crowd(crowd);
        if (kill) one.killed(); else one.hurt(0.5);
        return one.level();
    };
    CHECK(near(step(1.6, true) * 1.6, step(1, true)) && near(step(1.6, false) * 1.6, step(1, false)));
    CHECK(near(step(9, true) * 2, step(1, true)) && near(step(0.1, true), step(1, true) * 1.5) && step(0, true) == step(1, true));

    // Every player settles in one place from either end (no spiral), better ones higher.
    double above = 1.0;
    for (const double loss : {0.01, 0.02, 0.04, 0.08, 0.15}) {
        const double low = play(loss, -1.0).level, high = play(loss, 1.0).level;
        CHECK(std::fabs(low - high) < 0.03 && low < above - 0.03 && std::fabs(low) < 0.9);
        CHECK(std::fabs(low - play(loss, 0.0, false).level) < 0.1);  // The crowd's rule barely moves it.
        std::printf("loses %2.0f%% an enemy: settles at %+.2f\n", 100 * loss, low);
        above = low;
    }
    // But the enemies that it adds do not hurry it up.
    CHECK(play(0.02, 0.0).fights >= play(0.02, 0.0, false).fights);

    // Better play settles higher; a tougher style asks for less to rise, a relaxed one eases sooner.
    const double strong = settles(Style::Balanced, 12, 0.25), weak = settles(Style::Balanced, 1, 0.5);
    CHECK(strong > 0.2 && weak < -0.2);
    CHECK(settles(Style::Relaxed, 4, 0.4) < settles(Style::Balanced, 4, 0.4));
    CHECK(settles(Style::Balanced, 4, 0.4) < settles(Style::Tough, 4, 0.4));
    CHECK(settles(Style::Balanced, 12, 0.25, Pace::Slow, 2) < settles(Style::Balanced, 12, 0.25, Pace::Fast, 2));

    // The limits and the switches.
    Settings s;
    s.allow_harder = false;
    s.gun_power = s.ammo = s.enemy_count = s.enemy_strength = false;
    d.configure(s);
    for (int i = 0; i < 500; ++i) d.killed();
    CHECK(d.level() == 0.0);
    d.set_level(-1.0);
    v = d.values(0.0);
    CHECK(v.enemy_damage == 1.0 && v.enemy_health == 1.0 && v.gun_damage == 1.0 && v.ammo_use == 1.0
          && v.ammo_pickup == 1.0 && v.fewer_enemies == 0.0);
    s = {};
    s.allow_easier = false;
    d.configure(s);
    d.died();
    CHECK(d.level() == 0.0);

    // Nearly out of ammo: pickups give more even at the original difficulty.
    CHECK(near(d.values(0.0).ammo_pickup, 1.5) && d.values(0.3).ammo_pickup == 1.0);

    // Held: nothing moves it, not even past what is allowed, and the player's own level waits.
    s = {};
    d.configure(s);
    d.set_level(0.3);
    s.fixed = true;
    s.fixed_level = 1.0;
    s.allow_harder = false;
    d.configure(s);
    for (int i = 0; i < 20; ++i) { d.died(); d.hurt(1.0); }
    CHECK(d.level() == 1.0 && d.tier() == 2 && near(d.values(1.0).enemy_damage, 2.0));
    s.fixed_level = -1.0;
    d.configure(s);
    for (int i = 0; i < 99; ++i) d.killed();
    CHECK(d.level() == -1.0 && d.tier() == -2);
    s.fixed = false;
    s.allow_harder = true;
    d.configure(s);
    CHECK(d.level() == d.own_level());

    // How the player does shows while a level is held, which stays, as does their own.
    s = {};
    s.fixed = true;
    s.fixed_level = 1.0;
    d = {};
    d.configure(s);
    for (int i = 0; i < 30; ++i) d.died();
    CHECK(d.form() < -0.9 && d.level() == 1.0 && d.own_level() == 0.0);
    d.configure(s);
    CHECK(d.form() < -0.9);  // New settings do not forget it.

    // Every rank is reached, up and down, and none flickers at its edge.
    int rank = rank_for(-1.0, -1), seen = 1;
    CHECK(rank == 0 && rank_for(0.0, -1) == kRankCount / 2 && rank_for(1.0, -1) == kRankCount - 1);
    for (double f = -1.0; f <= 1.0; f += 0.01) {
        const int next = rank_for(f, rank);
        CHECK(next == rank || next == rank + 1);
        seen += next != rank;
        rank = next;
    }
    CHECK(seen == kRankCount && rank_for(-1.0, rank) == 0);
    CHECK(rank_for(0.16, 3) == 3 && rank_for(0.14, 4) == 4 && rank_for(0.1, 4) == 3);

    // A tier does not flicker around its edge.
    d.configure({});
    d.set_level(0.0);
    d.tier();
    d.set_level(0.26);
    CHECK(d.tier() == 1);
    d.set_level(0.19);
    CHECK(d.tier() == 1);
    d.set_level(0.1);
    CHECK(d.tier() == 0);

    // Kept with a save and back; other bytes refused.
    for (const double level : {-1.0, -0.1234, 0.0, 0.5, 1.0}) {
        double back = 9.0;
        CHECK(decode_level(encode_level(level), back) && near(back, level));
    }
    double back = 9.0;
    CHECK(!decode_level({}, back) && !decode_level({2, 0, 0}, back) && back == 9.0);

    // Fractions carry over.
    Accumulator a;
    CHECK(a.take(0.5) == 0 && a.take(0.5) == 1 && a.take(1.5) == 1 && a.take(1.5) == 2);
    std::puts("ok");
    // The waves: a build-up, a wave, a rest.
    {
        using P = Pacer;
        CHECK(P::size(-1, 1) == 0 && P::size(0, 1) == 3 && P::size(1, 1) == 7 && P::size(1, 2) == 10);
        CHECK(P::build_up(-1, 1) > P::build_up(0, 1) && P::build_up(0, 1) > P::build_up(1, 1));
        P p;
        P::Now now;
        now.ready = true;
        now.chance = 0.5;
        const auto run = [&] (double seconds) {
            int came = 0;
            for (double t = 0; t < seconds; t += 0.1) if (p.step(0.1, now)) { p.came(); ++came; }
            return came;
        };
        CHECK(run(85) == 0 && run(10) == 3 && p.phase() == P::Phase::Rest);  // All gone at once.
        CHECK(run(96) == 0 && run(15) == 3);  // Ten seconds of rest at least, and the build-up.
        p.reset();
        p.hurt(1.0);
        CHECK(run(89) == 0);
        p.hurt(0.6);  // In the thick of it: it waits, then comes.
        CHECK(run(3) == 0 && run(10) == 3);
        p.reset();
        now.alive = 3;
        CHECK(run(95) == 3 && p.phase() == P::Phase::Wave && run(5) == 0 && p.phase() == P::Phase::Wave);
        CHECK(run(10) == 0 && p.phase() == P::Phase::Rest);  // No one fights it: over.

        // One that is fought goes on, but not for ever.
        p.reset();
        CHECK(run(95) == 3);
        now.engaged = 3;
        CHECK(run(60) == 0 && p.phase() == P::Phase::Wave);
        CHECK(run(40) == 0 && p.phase() == P::Phase::Rest);

        // The rest lasts while they fight on, and while he is nearly dead; at most a minute.
        now.alive = 0;
        CHECK(run(40) == 0 && p.phase() == P::Phase::Rest);
        now.engaged = 1;
        CHECK(run(6) == 0 && p.phase() == P::Phase::Build);
        now.engaged = 0;
        for (const bool low : {false, true}) {
            p.reset();
            CHECK(run(95) == 3 && p.phase() == P::Phase::Rest);
            if (low) now.health = 0.2;
            else p.hurt(0.6);  // Hurt to nine tenths of tension: a longer rest than an easy wave's.
            CHECK(run(12) == 0 && p.phase() == P::Phase::Rest);
            CHECK(run(low ? 30 : 10) == 0 && (p.phase() == P::Phase::Rest) == low);
            CHECK(run(25) == 0 && p.phase() == P::Phase::Build);
            now.health = 1;
        }

        // A build-up stands still in a fight, goes at half speed in a skirmish, and no wave comes on
        // top of a fight however long it was due.
        p.reset();
        now.engaged = 3;
        CHECK(run(500) == 0 && near(p.spent(), 0));
        now.engaged = 2;
        CHECK(run(170) == 0 && run(15) == 3);
        p.reset();
        now.engaged = 0;
        now.ready = false;
        CHECK(run(100) == 0);
        now.ready = true;
        now.engaged = 3;
        CHECK(run(30) == 0);
        p.ask();  // But one that is asked for does.
        CHECK(run(10) == 3);
        now.engaged = 0;

        // By chance: from three quarters to five quarters of the usual, and always within the most.
        for (const double chance : {0.0, 1.0}) {
            p.reset();
            now.chance = chance;
            CHECK(run(chance > 0 ? 111 : 66) == 0 && run(10) == (chance > 0 ? 4 : 2));
        }
        now.level = 1;
        now.strength = 2;
        p.reset();
        CHECK(run(100) == 10);
        now = {};
        now.ready = true;

        // Tension goes slower while anyone is engaged.
        p.reset();
        p.hurt(0.6);
        run(4);
        const double alone = p.tension();
        p.reset();
        p.hurt(0.6);
        now.engaged = 1;
        run(4);
        CHECK(p.tension() > alone + 0.1);
        now.engaged = 0;
        now.alive = 0;
        now.level = -1;
        p.reset();
        CHECK(run(500) == 0);
        p.ask();
        CHECK(run(5) == 3);
        now.ready = false;
        p.reset();
        now.level = 1;
        CHECK(run(200) == 0);
        now.ready = true;
        CHECK(p.step(0.1, now));
        p.nobody();
        CHECK(p.phase() == P::Phase::Rest);
    }
    // Lines and triangles.
    {
        struct Face { float corners[3][3]; float normal[3]; };
        const Face faces[] = {{{{0, 0, 2}, {4, 0, 2}, {0, 4, 2}}, {0, 0, 1}}, {{{4, 4, 2}, {0, 4, 2}, {4, 0, 2}}, {0, 0, 1}},
                              {{{0, 0, 0}, {0, 4, 0}, {4, 0, 0}}, {0, 0, -1}}, {{{9, 9, 9}, {9, 9, 9}, {9, 9, 9}}, {0, 0, 0}}};
        float at = 0;
        const auto down = [&] (float x, float y, float top, float end) {
            const float a[3] = {x, y, top}, b[3] = {x, y, end};
            return first_on_line(faces, 4, a, b, at);
        };
        CHECK(down(1, 1, 4, 0) == &faces[0] && near(at, 0.5) && down(1, 1, 1, -1) == &faces[2]);  // The nearest, either side.
        CHECK(down(2, 2, 4, 0) != nullptr && down(0, 0, 4, 1) != nullptr);  // On an edge, and a corner.
        CHECK(down(3, 3, 1, -1) == nullptr && down(5, 1, 4, 0) == nullptr && down(1, 1, 4, 3) == nullptr);
        const float a[3] = {1, 1, 2}, b[3] = {3, 1, 2}, c[3] = {1, -3, 4}, d[3] = {1, 3, 1};
        CHECK(first_on_line(faces, 4, a, b, at) == nullptr);  // Along one.
        CHECK(first_on_line(faces, 4, c, d, at) == &faces[0] && std::fabs(at - 2.0 / 3) < 1e-5);
    }
    // Who is in a fight.
    {
        Foe foe;
        CHECK(!foe.look(12, 0, 0) && !foe.look(8, 0, 0));  // Only he moved.
        CHECK(foe.look(7, 0, 1));                          // It came at him.
        int looks = 0;
        while (foe.look(7, 0, 0)) ++looks;
        CHECK(looks == 5);
        foe.fought();
        CHECK(foe.look(7, 0, 0) && !foe.look(26, 0, 0) && !foe.look(7, 11, 0) && foe.look(7, 0, 0));
        Foe there, far;
        there.look(9, 0, 0);
        far.look(20, 0, 0);
        there.hurt_him();
        far.hurt_him();
        CHECK(there.look(9, 0, 0) && !far.look(20, 0, 0));
        Foe fresh;
        fresh.hurt_him();  // Never looked at.
        for (int i = 0; i < 4; ++i) fresh.look(20, 0, 0);
        CHECK(!fresh.look(20, 0, 3));  // Going round him is not coming.
    }
    // Which enemies can be sent, and where.
    {
        for (const Kin& kin : kKin) CHECK(&kin == kin_of(kin.oclass));  // Each kind once.
        CHECK(may_be_sent(2466, false) && !may_be_sent(3317, false) && may_be_sent(3317, true));
        CHECK(!may_be_sent(3306, false) && !may_be_sent(3306, true));  // Part of its place.
        CHECK(!may_be_sent(1234, false) && may_be_sent(1234, true));
        std::uint32_t tied = 0;
        const auto kept = [] (int oclass, int path, auto number) { return kept_by(oclass, path, number) != kFree; };
        const auto number = [&] (std::uint32_t at) { return at == tied ? 0 : -1; };  // 0 is a path too.
        CHECK(!kept(2466, -1, number) && kept(2466, 5, number));
        CHECK(kept(2859, -1, number) && !kept(1234, -1, number));
        for (std::uint32_t at : {0x398u, 0x308u, 0x30Cu, 0x364u}) { tied = at; CHECK(kept(2466, -1, number)); }
        tied = 0x250;
        CHECK(!kept(2466, -1, number) && kept(2460, -1, number));

        CHECK(kept_by(2460, -1, number) == 0x250 && kept_by(2460, 3, number) == kByPath && kept_by(2859, 3, number) == kByKind);

        // {there, hit, stirred, went, before, now}
        CHECK(judge({true, false, true, false, 0, 12, 12}) == Outcome::Shot && judge({false, false, true, true, 0, 12, 0}) == Outcome::Shot);
        CHECK(judge({true, true, true, false, 0, 12, 12}) == Outcome::Fought && judge({false, false, true, true, 6, 12, 5}) == Outcome::Closed);
        CHECK(judge({false, false, false, true, 0, 12, 0}) == Outcome::Vanished && judge({true, false, false, false, 0.5f, 12, 12}) == Outcome::Stood);
        CHECK(judge({true, false, false, true, 6, 12, 6}) == Outcome::Closed && judge({true, false, false, true, 6, 12, 30}) == Outcome::Other);
        CHECK(judge({true, false, false, false, 0, 12, 2}) == Outcome::Stood);  // Only Ratchet came nearer.
        CHECK(judge({true, false, false, true, 0, 12, 12}) == Outcome::Other);  // It may shoot from there.
        Tallies t;
        CHECK(!t.given_up(5));
        t.add(5, Outcome::Stood); t.add(5, Outcome::Vanished); t.add(5, Outcome::Other); t.add(5, Outcome::Stood);
        CHECK(!t.given_up(5));
        CHECK(!t.roams(5) && t.add(7, Outcome::Closed) && !t.roams(7) && t.add(7, Outcome::Closed) && t.roams(7));
        CHECK(t.add(5, Outcome::Stood)->given_up() && t.given_up(5) && !t.given_up(6));
        for (int i = 0; i < 9; ++i) t.add(6, Outcome::Stood);
        t.add(6, Outcome::Fought);  // One that can is not given up.
        CHECK(!t.given_up(6));
        for (int i = 10; i < 90; ++i) t.add(i, Outcome::Fought);  // Full: the rest go untold.
        CHECK(t.add(99, Outcome::Fought) == nullptr && t.given_up(5));
    }
    // Let go of their ground: every kind is one that can be sent, all it changes is in its data, and it
    // starts to fight from where it waits, but not once it fights or dies.
    for (const Freed& one : kFreed) {
        CHECK(may_be_sent(one.oclass, true) && freed(one.oclass) == &one && one.lead + 12 <= one.bytes);
        CHECK(one.ground + 4 <= one.bytes && one.chase + 4 <= one.bytes && one.alarm < one.bytes);
        for (std::uint32_t at : one.zero) CHECK(at + 4 <= one.bytes);
        for (std::uint32_t at : one.sight) CHECK(at + 4 <= one.bytes);
        for (std::uint32_t at : one.none) CHECK(at + 4 <= one.bytes);
        for (std::uint32_t at : one.homes) CHECK(at + 12 <= one.bytes);
    }
    CHECK(freed(2859) == nullptr && freed(2633) == nullptr);
    CHECK(wake(2466, 0, 0).now && wake(2466, 0, 1).now && wake(2466, 0, 1).behavior == 0 && wake(2466, 7, 3).now && !wake(2466, 2, 3).now && !wake(2466, 0, 7).now);
    CHECK(wake(2501, 13, 0).now && !wake(2501, 16, 0).now && !wake(2501, 1, 0).now && wake(2638, 13, 0).state == 9);
    CHECK(!wake(2638, 9, 2).now && !wake(2633, 13, 0).now);
    // Those nobody has seen work wait for All possible, and a Brute of the second kind is not set up twice.
    for (int oclass : {2502, 3747, 3748}) CHECK(!may_be_sent(oclass, false) && worth_a_try(oclass, true) && !worth_a_try(oclass, false));
    CHECK(worth_a_try(2921, true) && !worth_a_try(3889, true) && !worth_a_try(4095, true));
    CHECK(wake(3747, 27, 5).now && wake(3747, 27, 5).state == 0 && !wake(3748, 0, 0).now && wake(3748, 1, 8).show);
    CHECK(wake(2502, 1, 0).state == 3 && !wake(2502, 0, 0).now && !wake(2502, 8, 0).now);
    // Blind without their area, kept at him. None is touched before it is set up, while hit, or far off.
    {
        for (const Freed& one : kFreed) for (int st = 0; st < 32; ++st) for (int be = 0; be < 9; ++be) for (float far : {5.0f, 35.0f, 60.0f}) {
            const Hunt next = hunt(one.oclass, st, be, far, 0);
            CHECK(next.timer + (next.word ? 4 : 2) <= one.bytes && (next.state < 0 || next.behavior >= 0));
            if (st == 0 || (be > 2 && one.oclass != 2501 && one.oclass != 3007)) CHECK(next.state == -1 && next.behavior == -1 && next.timer == 0);
            // What it starts is left alone the tick after.
            if (next.state >= 0) CHECK(hunt(one.oclass, next.state, next.behavior, far, 0).state == -1);
        }
        CHECK(hunt(2638, 1, 0, 10, 0).state == 9 && hunt(2638, 1, 0, 35, 0).state == -1 && hunt(2638, 1, 0, 10, -11).state == -1);
        CHECK(hunt(2638, 9, 2, 35, 0).timer == 0x33A && hunt(2638, 9, 2, 41, 0).timer == 0 && hunt(2638, 13, 4, 5, 0).state == -1);
        CHECK(hunt(2501, 1, 0, 10, 0).timer == 0x386 && hunt(2466, 1, 1, 10, 0).timer == 0);
        // The guards: calm, they start to shoot; fighting, they go on, but not at one who left.
        CHECK(hunt(3747, 1, 0, 10, 0).state == 21 && hunt(3747, 22, 2, 10, 0).behavior == 1 && hunt(3747, 22, 1, 50, 0).state == 9);
        CHECK(hunt(3748, 1, 0, 10, 0).state == 19 && hunt(3748, 21, 2, 10, 0).timer == 0x240 && hunt(3748, 21, 1, 50, 0).state == 13);
    }
    // Joba's Tribesmen run at him at once, but not off a beast; a flying shot is never sent. A Robot Guard never goes off
    // along its path, sees him for as long as it is there, and shoots on.
    CHECK(wake(3317, 5, 0).state == 28 && wake(3317, 5, 0).behavior == 2 && wake(3318, 5, 0).state == 23 && set_up(3317, 4, 0) && !set_up(3317, 0, 0));
    for (int be : {5, 6, 7}) CHECK(!set_up(3317, 33, be) && !set_up(3318, 33, be));
    CHECK(!set_up(3317, 1, 0) && !may_be_sent(3616, true) && may_be_sent(3317, true) && !may_be_sent(3317, false));
    CHECK(wake(3007, 2, 7).state == 15 && wake(3007, 2, 7).show && !wake(3007, 0, 0).now);
    for (int st : {2, 3, 4, 5, 15, 16, 21, 23}) for (int be : {0, 5, 6, 7, 8, 9, 10}) for (float far : {5.0f, 60.0f}) {
        const Hunt next = hunt(3007, st, be, far, 20);
        CHECK(next.behavior == 5 && next.frames == 250 && (next.state == 15 || (next.state == -1 && st >= 15 && st != 21 && (be == 5 || be == 6))));
    }
    CHECK(hunt(3007, 24, 4, 5, 0).behavior == -1);
    // A Chickenbot v2.0 is let go of its area, and brought out of a hit that its own code never ends out there.
    CHECK(may_be_sent(4587, false) && freed(4587) != nullptr && wake(4587, 1, 0).state == 9 && !wake(4587, 0, 0).now && !set_up(4587, 13, 4));
    CHECK(hunt(4587, 11, 3, 5, 0, kThrownMost - 1).state == -1 && hunt(4587, 11, 3, 60, 0, kThrownMost).state == 9);
    CHECK(hunt(4587, 12, 3, 5, 0, 500).state == -1 && hunt(4587, 1, 0, 10, 0).state == 9 && hunt(4587, 9, 2, 35, 0).timer == 0x35A);
    CHECK(stance(4587, 9, 2).starts && !stance(4587, 11, 3).goes);
    // A Protopet, blind: stood up it is set after him, goes on, bites when its own code meant to, and turns from a wall.
    CHECK(pet(6, 0, 0, 0, 10, 0).state == 12 && pet(6, 0, 0, 0, 10, 0).anew && pet(6, 0, 0, 0, 35, 0).state == -1);
    CHECK(pet(6, 12, 0, 0, 35, 0).state == 12 && !pet(6, 12, 0, 0, 35, 0).anew && pet(6, 12, 0, kPetWaits + 1, 2, 0).anew);
    CHECK(pet(6, 10, 99, 0, 2, 0).state == 10 && pet(6, 12, kPetBlocked, 0, 9, 0).state == 16);
    CHECK(pet(6, 12, 0, 0, 41, 0).state == -1 && pet(6, 12, 0, 0, 5, -11).state == -1);
    for (int st = 0; st < 20; ++st) if (st != 6) CHECK(pet(st, 12, 0, 0, 5, 0).state == -1);
    CHECK(wake(2921, 14, 2).now && !wake(2921, 6, 2).now && !wake(2921, 17, 3).now && !set_up(2921, 0, 0) && freed(2921) != nullptr);
    // Room to stand: a wall two away, one at one away, a thin post between two lines, a low roof, a
    // slope, and a crate beside it but not under its chin.
    {
        struct Face { float corners[3][3]; float normal[3]; };
        const auto room = [] (const Face& face, int level) { const float at[3] = {0, 0, 0}; return room_for(&face, 1, level, at, 1.6f, 2.5f, 0.7f); };
        const auto wall = [] (float x) { return Face{{{x, -9, -9}, {x, 9, -9}, {x, 0, 20}}, {1, 0, 0}}; };
        CHECK(room(wall(2), 1) && !room(wall(1), 1) && !room(wall(-1), 0));
        CHECK(!room({{{1.3f, 0.5f, -1}, {1.5f, 0.7f, -1}, {1.4f, 0.6f, 9}}, {0.7f, -0.7f, 0}}, 1));
        const auto roof = [] (float z) { return Face{{{-9, -9, z}, {9, -9, z}, {0, 9, z}}, {0, 0, -1}}; };
        CHECK(room(roof(3), 1) && !room(roof(2), 1) && room(roof(2), 0) && room(roof(0), 1));
        CHECK(room({{{-9, -9, -6}, {9, -9, 6}, {0, 20, 0}}, {-0.55f, 0, 0.83f}}, 1));
    }
    // A frame of a class with 3 joints, one scale and one move; and what can't be one.
    {
        unsigned char frame[64] = {};
        const auto fits = [&](int joints) { return pose_fits(joints, [&](std::uint32_t off) { return frame[off]; }); };
        frame[6] = 3, frame[10] = 1, frame[14] = 1;
        frame[16 + 3 * 8 + 6] = 2, frame[16 + 4 * 8 + 6] = 0;
        CHECK(fits(3) && !fits(0) && !fits(5));
        frame[16 + 4 * 8 + 6] = 3;  // No such joint.
        CHECK(!fits(3));
        frame[16 + 4 * 8 + 6] = 1, frame[14] = 4;
        CHECK(!fits(3));
        frame[14] = 1, frame[6] = 2;  // Too small for all that.
        CHECK(!fits(3));
        frame[6] = 3, frame[11] = 0xFF;
        CHECK(!fits(3));
    }
    // The charge: not at once, a warning, a run as long as it is told, and a rest.
    {
        using Do = Charge::Do;
        Charge c;
        double t = 0.0;
        const auto until = [&] (Do what, double away) { for (int i = 0; i < 9999; ++i) { t += 1 / 60.0; if (c.step(1 / 60.0, away) == what) return true; } return false; };
        CHECK(!until(Do::AskWay, kCharge.near - 0.5) && !until(Do::AskWay, kCharge.far + 1.0) && !c.busy());
        c = Charge{};
        t = 0.0;
        CHECK(until(Do::AskWay, 10) && std::fabs(t - kCharge.first) < 0.05);
        c.wait();
        t = 0.0;
        CHECK(until(Do::AskWay, 10) && std::fabs(t - kLookAgain) < 0.05 && c.lean() == 0);
        c.start();
        t = 0.0;
        int blinks = 0;
        for (bool was = false; c.phase() == Charge::Phase::Rear; ) {
            const Do now = c.step(1 / 60.0, 10);
            t += 1 / 60.0;
            CHECK(c.lean() <= 0 && c.lean() >= -kCharge.back);
            if (now == Do::Launch) break;
            CHECK(now == (t < kCharge.rear - kCharge.lock - 1e-6 ? Do::Aim : Do::Hold) || std::fabs(t - kCharge.rear + kCharge.lock) < 0.02);
            blinks += c.lit() && !was;
            was = c.lit();
        }
        CHECK(blinks >= 2 && blinks <= 3 && std::fabs(t - kCharge.rear) < 0.03 && c.lean() < -0.49);
        c.launch(14);
        t = 0.0;
        CHECK(until(Do::Stop, 0) && c.run() == 14 && t > 14 / kCharge.speed && t < 14 / kCharge.speed + 0.2 && !c.lit());
        CHECK(std::fabs(c.lean() - kCharge.down) < 0.01);
        while (c.busy()) c.step(1 / 60.0, 10);
        t = 0.0;
        CHECK(until(Do::AskWay, 10) && std::fabs(t - kCharge.again) < 0.05);
        c.start();
        c.step(1 / 60.0, 10);
        c.thrown(9.0);  // Not the wait to the next: it is at it.
        c.end();  // Broken off.
        CHECK(!c.busy() && c.lean() == 0 && !c.lit());
        // The wait runs on while a hit throws it.
        for (int i = 0; i < 9999 / 60; ++i) c.thrown(1 / 60.0);
        t = 0.0;
        CHECK(until(Do::AskWay, 10) && t < 0.03);
        // The flight: no blink, and on average far slower than it runs, so that it is caught.
        c = Charge(kFlee);
        double ran = 0;
        int blinked = 0;
        for (int i = 0; i < 60 * 60; ++i) {
            const Do now = c.step(1 / 60.0, 5);
            if (now == Do::AskWay) c.start();
            if (now == Do::Launch) c.launch(kFleeRun);
            ran += now == Do::Stop ? c.run() : 0;
            blinked += c.lit();
        }
        CHECK(blinked == 0 && ran / 60 > 2 && ran / 60 < 4);
        // Three in a fight of 12 s, from 8 units off.
        c = Charge{};
        int runs = 0;
        for (int i = 0; i < 12 * 60; ++i) {
            const Do now = c.step(1 / 60.0, 8);
            if (now == Do::AskWay) c.start();
            if (now == Do::Launch) c.launch(8 + kCharge.past);
            runs += now == Do::Stop;
        }
        CHECK(runs == 3);
        // The dash: three hops, a stop to hit it in, two blinks, and off. Close by, no hops.
        for (const bool close : {false, true}) {
            c = Charge(kDash);
            CHECK(until(Do::AskWay, 10));
            c.start();
            const double away = close ? 3 : 10;
            int lands = 0, lights = 0;
            double rest = 0;
            bool was = false, shook = false;
            for (int i = 0; i < 600; ++i) {
                const Do now = c.step(1 / 60.0, away);
                if (now == Do::Launch && !c.hopping()) break;
                if (now == Do::Launch) c.launch(kHop);
                if (now == Do::Land) { ++lands; CHECK(c.run() == kHop && c.hopping()); }
                rest += c.phase() == Charge::Phase::Rest ? 1 / 60.0 : 0;
                shook |= std::fabs(c.jitter()) > 0.2;
                lights += c.lit() && !was;
                was = c.lit();
                CHECK(i < 599 && !c.struck());
            }
            CHECK(lands == (close ? 0 : 3) && lights == 2 && shook && c.jitter() == 0 && std::fabs(rest - kDash.rest) < 0.04);
            c.launch(12);
            t = 0;
            CHECK(until(Do::Stop, 0) && c.phase() == Charge::Phase::Recover && t < 0.6);
        }
        // Who can: on its feet and after him; not thrown, dying, arriving or under the ground.
        CHECK(charger(2466) != nullptr && charger(3747) == nullptr && !stance(3747, 1, 1).goes);
        for (const Charger& one : kChargers) CHECK(!stance(one.oclass, 0, 0).goes && (one.runs < 0 || (stance(one.oclass, one.runs, 2).goes && stance(one.oclass, one.after, 2).starts)));
        CHECK(stance(2466, 9, 3).starts && stance(2466, 9, 4).goes && !stance(2466, 9, 4).starts && !stance(2466, 9, 5).goes);
        CHECK(stance(2501, 11, 2).starts && !stance(2501, 14, 2).starts && stance(2501, 14, 2).goes && !stance(2501, 16, 3).goes && !stance(2501, 18, 4).goes);
        CHECK(stance(2502, 8, 0).starts && stance(2502, 7, 0).starts && !stance(2502, 6, 1).starts && !stance(2502, 8, 2).starts && stance(2502, 7, 1).goes && !stance(2502, 9, 0).goes && !stance(2502, 3, 0).goes && !stance(2502, 11, 0).goes);
        CHECK(stance(2638, 9, 2).starts && !stance(2638, 10, 2).starts && stance(2638, 10, 2).goes && !stance(2638, 11, 3).goes && !stance(2638, 12, 2).goes && !stance(2638, 13, 4).goes);
    }
    // The map of the floor, and the way to flee over it. Walls are upright faces along x or y.
    {
        struct Face { float corners[3][3]; float normal[3]; std::uint32_t type; };
        std::vector<Face> faces;
        const auto quad = [&](MapPoint a, MapPoint b, MapPoint c, MapPoint d, float nx, float ny, float nz, std::uint32_t type) {
            faces.push_back({{{a.x, a.y, a.z}, {b.x, b.y, b.z}, {c.x, c.y, c.z}}, {nx, ny, nz}, type});
            faces.push_back({{{a.x, a.y, a.z}, {c.x, c.y, c.z}, {d.x, d.y, d.z}}, {nx, ny, nz}, type});
        };
        const auto floor = [&](float x0, float y0, float x1, float y1, float z, std::uint32_t type = 5) { quad({x0, y0, z}, {x1, y0, z}, {x1, y1, z}, {x0, y1, z}, 0, 0, 1, type); };
        const auto wall = [&](float x0, float y0, float x1, float y1) { quad({x0, y0, -1}, {x1, y1, -1}, {x1, y1, 4}, {x0, y0, 4}, x0 == x1 ? 1.0f : 0.0f, x0 == x1 ? 0.0f : 1.0f, 0, 5); };
        static FloorMap<Face> map;
        static Flights flights;
        const auto make = [&](MapPoint at) {
            map.begin(at, faces.data(), (int)faces.size(), (int)faces.size());
            int ticks = 0;
            while (!map.step(kMapEachTick, [](int type) { return type != 1; })) ++ticks;
            return ticks;
        };
        const auto open = [&](float x, float y) { const int c = map.cell_at(x, y); return c >= 0 && map.open(c); };
        // Each flight's pieces clear of the walls, and how far from him it ends.
        const auto flee = [&](MapPoint self, MapPoint him, float side, Flight& way) {
            const auto found = flights.choose(map, self, him, 5, 12, side, way);
            MapPoint last = self;
            for (int i = 0; i < way.count; ++i) {
                const auto& to = way.corners[(std::size_t)i];
                const float a[3] = {last.x, last.y, last.z + 1}, b[3] = {to.x, to.y, to.z + 1};
                float at = 0;
                CHECK(first_on_line(faces.data(), (int)faces.size(), a, b, at) == nullptr);
                last = to;
            }
            return found;
        };
        Flight way;
        // All open: every square in no more ticks than it takes, and it goes as far as it may.
        floor(-40, -40, 40, 40, 0);
        CHECK(make({0.5f, 0.5f, 0}) <= kMapCells / kMapEachTick + 1 && map.reached() == kMapCells);
        for (float side : {0.0f, 0.3f, 0.6f, 0.9f}) {
            CHECK(flee({4.5f, 0.5f, 0}, {0.5f, 0.5f, 0}, side, way) == Flights::Way::Found && way.count >= 1);
            CHECK(std::hypot(way.corners[(std::size_t)way.count - 1].x - 0.5f, way.corners[(std::size_t)way.count - 1].y - 0.5f) > 10);
        }
        // Far off, and with him off it: no answer.
        CHECK(flights.choose(map, {100, 0, 0}, {0.5f, 0.5f, 0}, 5, 12, 0, way) == Flights::Way::OffMap);
        // A dead end straight behind it, and an open hall to its side: into the hall, round the corner.
        faces.clear();
        floor(-20, -20, 20, 20, 0);
        wall(3, 2, 14, 2); wall(3, -2, 3, -20); wall(14, 2, 14, -2); wall(6, -2, 14, -2);  // The dead end: x 6 to 14.
        wall(3, 2, 3, 20); wall(6, -2, 6, -6);  // A way out of it south, x 3 to 6.
        make({0.5f, 0.0f, 0});
        CHECK(open(10.5f, 0.5f) && open(4.5f, -4.5f) && !open(2.9f, 10.5f));
        for (float side : {0.0f, 0.5f, 0.9f}) {
            CHECK(flee({4.5f, 0.5f, 0}, {0.5f, 0.5f, 0}, side, way) == Flights::Way::Found);
            CHECK(way.corners[(std::size_t)way.count - 1].y < -4);
        }
        // That way out shut: cornered once there is no room behind it.
        faces.clear();
        floor(-20, -20, 20, 20, 0);
        wall(-20, 2, 7, 2); wall(-20, -2, 7, -2); wall(7, 2, 7, -2);
        make({0.5f, 0.0f, 0});
        CHECK(!open(9.5f, 0.5f) && !open(0.5f, 4.5f));
        CHECK(flee({4.5f, 0.5f, 0}, {1.5f, 0.5f, 0}, 0, way) == Flights::Way::Cornered);
        // Water is not for walking, nor is the storey above, which hangs over the one he is on; a ramp leads up.
        faces.clear();
        floor(-20, -20, 8, 20, 0); floor(8, -20, 20, 20, 0, 1);
        floor(-10, -5, 0, 5, 5);
        make({4.5f, 0.5f, 0});
        CHECK(!open(9.5f, 0.5f) && open(-5.5f, 0.5f) && std::fabs(map.point(map.cell_at(-5.5f, 0.5f)).z) < 0.01f);
        faces.clear();
        floor(-20, -5, 0, 5, 0);
        quad({0, -5, 0}, {8, -5, 4}, {8, 5, 4}, {0, 5, 0}, -0.447f, 0, 0.894f, 5);
        floor(8, -5, 20, 5, 4);
        make({-4.5f, 0.5f, 0});
        CHECK(open(12.5f, 0.5f) && std::fabs(map.point(map.cell_at(12.5f, 0.5f)).z - 4) < 0.01f && !open(0.5f, 7.5f));
    }
    // Led: for a wall in the way, until that is past, or as it came no nearer, until it is there; not for ever.
    {
        const double tick = 1 / 60.0;
        Follow one;
        for (int i = 0; i < 61; ++i) one.step(tick, 20);
        CHECK(one.looks() && !one.stuck());
        one.ask(true);
        CHECK(one.wants() && !one.led() && !one.looks());
        one.lead(30);
        CHECK(one.led() && one.on(0.25, 30, false) && !one.on(0.25, 25, true) && !one.led() && !one.gave_up() && !one.looks());
        for (int i = 0; i < 300; ++i) one.step(tick, 20);
        CHECK(one.stuck() && one.looks());
        one.ask(false);
        one.lead(20);
        one.step(tick, 15);
        CHECK(one.on(0.25, 15, true));  // Still far off.
        one.step(tick, 9);
        CHECK(!one.on(0.25, 9, true));
        Follow two;
        two.ask(true);
        two.lead(30);
        int looks = 0;
        for (float left = 30; two.on(0.25, left, false); ++looks) { two.step(0.25, 20); left = std::max(20.0f, left - 0.5f); CHECK(looks < 99); }
        CHECK(two.gave_up() && looks >= 30);
        two.step(tick, 20);
        for (int i = 0; i < 400; ++i) two.step(tick, 20);
        CHECK(!two.looks());  // Left alone for a while,
        for (int i = 0; i < 90; ++i) two.step(tick, 20);
        CHECK(two.looks());
        two.ask(false);
        for (int i = 0; i < 130; ++i) two.step(tick, 20);
        CHECK(!two.wants() && two.gave_up());  // and no way was found.
        Follow near;  // One that fights him is not stuck.
        for (int i = 0; i < 600; ++i) { near.step(tick, 4); CHECK(!near.looks() && !near.stuck()); }
        Follow nearing;
        for (int i = 0; i < 600; ++i) { nearing.step(tick, 60 - i * 0.05f); CHECK(!nearing.stuck()); }
        CHECK(steer(2466) != nullptr && steer(2859) == nullptr && may_lead(2466, 2, 3) && !may_lead(2466, 1, 4) && !may_lead(2466, 0, 0) && !may_lead(1, 2, 3));
    }
    // His trail: a point every two units, one way through a place however often he goes there.
    {
        CHECK(on_foot(0) && on_foot(2) && on_foot(0x13) && !on_foot(7) && !on_foot(0x31) && !on_foot(0x40) && !on_foot(-1) && !on_foot(0x7B));
        Trails trails;
        trails.clear();
        bool shut = false;
        const auto clear = [&](const MapPoint&, const MapPoint&) { return !shut; };
        const auto go = [&](float from, float to, float y, float z = 0) {
            for (float x = from; from < to ? x <= to : x >= to; x += from < to ? 0.1f : -0.1f) trails.walk({x, y, z}, clear);
        };
        go(0, 20, 0);
        CHECK(trails.points() >= 10 && trails.points() <= 11 && trails.links() == trails.points() - 1);
        const int once = trails.points();
        for (int i = 0; i < 5; ++i) { go(20, 0, 0.3f); go(0, 20, -0.3f); }
        CHECK(trails.points() <= once + 1 && trails.links() <= once + 1);
        go(0, 20, 0, 5);  // The storey over it is another place.
        CHECK(trails.points() >= 2 * once - 1);
        // Too far for a jump, or with something between: no link, and it goes on from there.
        trails.clear();
        CHECK(trails.walk({0, 0, 0}, clear) == Trails::Step::Went && trails.walk({0.5f, 0, 0}, clear) == Trails::Step::None);
        CHECK(trails.walk({9, 0, 0}, clear) == Trails::Step::Went && trails.links() == 1);
        CHECK(trails.walk({30, 0, 0}, clear) == Trails::Step::Broke && trails.links() == 1);
        shut = true;
        CHECK(trails.walk({33, 0, 0}, clear) == Trails::Step::Broke && trails.points() == 4);
        shut = false;
        trails.part();
        CHECK(trails.walk({36, 0, 0}, clear) == Trails::Step::Went && trails.links() == 1);
        // In a file: the same again, and nothing of another disc, level or format, cut short or spoilt.
        {
            Trails kept;
            kept.clear();
            for (float x = 0; x <= 60; x += 0.5f) kept.walk({x, 1, 2}, clear);
            CHECK(kept.changed());
            const auto bytes = kept.encode(1, 8);
            Trails back;
            CHECK(back.decode(bytes.data(), bytes.size(), 1, 8) && !back.changed());
            CHECK(back.points() == kept.points() && back.links() == kept.links() && back.encode(1, 8) == bytes && back.last() == -1);
            CHECK(!back.decode(bytes.data(), bytes.size(), 0, 8) && back.points() == 0 && !back.decode(bytes.data(), bytes.size(), 1, 9));
            CHECK(!back.decode(bytes.data(), bytes.size() - 1, 1, 8) && !back.decode(bytes.data(), 5, 1, 8) && !back.decode(bytes.data(), 0, 1, 8));
            for (std::size_t i = 0; i < bytes.size(); ++i) { auto bad = bytes; bad[i] ^= 0x41; CHECK(!back.decode(bad.data(), bad.size(), 1, 8) && back.points() == 0); }
            // A way found shut is left out on this visit, and gone after three; found clear once, it counts from nothing again.
            const int a = kept.nearest({20, 1, 2}, 1.5f, 1), b = a + 1, links = kept.links();
            CHECK(kept.linked(a, b));
            const auto through = [&](const Trails& of) { TrailWalks w; w.from(of, 0, 1000); return w.to(of.size() - 1) < kNoWay; };
            auto visit = [&] { const auto all = kept.encode(1, 8); CHECK(kept.decode(all.data(), all.size(), 1, 8)); };
            CHECK(through(kept));
            kept.tell(a, b, true), kept.tell(a, b, true), kept.tell(b, a, true), kept.tell(a, b, true);
            CHECK(!through(kept) && kept.linked(a, b) && kept.changed());  // Once a visit.
            visit();
            CHECK(through(kept));
            kept.tell(a, b, true);
            kept.tell(b, a, false);
            CHECK(through(kept));
            for (int i = 0; i < 3; ++i) { CHECK(kept.linked(a, b) && kept.links() == links); visit(); kept.tell(a, b, true); }
            CHECK(!kept.linked(a, b) && !kept.linked(b, a) && kept.links() == links - 1);
            kept.tell(a, b, true);
            kept.walk(kept.point(a).at, clear), kept.walk(kept.point(b).at, clear);  // He goes that way again.
            CHECK(kept.linked(a, b) && through(kept) && kept.links() == links);
        }
        // From behind: along the trail, not too near, out of the camera's picture.
        {
            Trails way;
            way.clear();
            for (float x = -40; x <= 0; x += 0.5f) way.walk({x, 0, 0}, clear);
            for (float y = 0; y <= 30; y += 0.5f) way.walk({0, y, 0}, clear);
            TrailWalks walks;
            const int at = way.nearest({0, 30, 0}, kTrailReach, 1);
            walks.from(way, at, kBackFar);
            int seen = 0;
            for (float chance : {0.0f, 0.3f, 0.6f, 0.99f, 1.0f}) {
                const int i = behind_him(way, walks, {0, 30, 0}, 1.5708f, chance);
                CHECK(i >= 0 && walks.to(i) >= kBackNear && walks.to(i) <= kBackFar && way.point(i).at.y < 30 - kBackOff && way.point(i).at.y >= 0);
                seen += way.point(i).at.y < 8;
            }
            CHECK(seen >= 1 && seen <= 4);
            CHECK(behind_him(way, walks, {0, 30, 0}, -1.5708f, 0.5f) < 0);  // He looks back the way he came.
            walks.from(way, at, 60);
            const int corner = way.nearest({0, 0, 0}, 2, 1), far = way.nearest({-20, 0, 0}, 1.5f, 1);
            CHECK(std::fabs(walks.to(far) - 50) < 2.5f && walks.to(way.nearest({-38, 0, 0}, 1.5f, 1)) == kNoWay);
            int steps = 0, i = far;
            bool round = false;
            for (; i != at && steps < 99; ++steps) { i = walks.before(i); CHECK(i >= 0); round |= i == corner; }
            CHECK(round && steps < 30);
            CHECK(behind({0, 0, 0}, 3.1f, {5, 0, 0}) && behind({0, 0, 0}, -3.1f, {5, 1, 0}) && !behind({0, 0, 0}, 3.1f, {-5, -2, 0}));
        }
        // Full: the longest not walked go first, with their links, and every link leads both ways.
        trails.clear();
        for (int row = 0; row < 30; ++row) { if (row % 2) go(200, 0, row * 4.0f); else go(0, 200, row * 4.0f); }
        CHECK(trails.points() == kTrailMost && trails.size() == kTrailMost);
        CHECK(trails.nearest({100, 0, 0}, 3, 1) < 0 && trails.nearest({100, 116, 0}, 1.5f, 1) >= 0);
        int ends = 0;
        for (int i = 0; i < trails.size(); ++i) for (int to : trails.point(i).links) if (to >= 0) { ++ends; CHECK(trails.linked(to, i) && trails.point(to).used != 0); }
        CHECK(ends == 2 * trails.links());
    }
    // Led by the map: corner by corner round a wall, and never through it.
    {
        struct Face { float corners[3][3]; float normal[3]; std::uint32_t type; };
        std::vector<Face> faces{{{{-40, -40, 0}, {40, -40, 0}, {-40, 40, 0}}, {0, 0, 1}, 5}, {{{40, 40, 0}, {-40, 40, 0}, {40, -40, 0}}, {0, 0, 1}, 5}};
        const int level = 4;
        faces.push_back({{{-40, 5, -1}, {8, 5, -1}, {-40, 5, 9}}, {0, 1, 0}, 5});
        faces.push_back({{{8, 5, 9}, {-40, 5, 9}, {8, 5, -1}}, {0, 1, 0}, 5});
        FloorMap<Face> map;
        map.begin({0.5f, 0.5f, 0}, faces.data(), level, level);
        while (!map.step(kMapEachTick, [](int) { return true; })) {}
        Walks walks;
        walks.from(map, map.nearest({0.5f, 0.5f, 0}), kNoWay, [](int, float) { return true; });
        // A place to his side: on the side asked for if there is floor, else the other.
        for (float side : {1.0f, -1.0f}) {
            const int cell = side_cell(map, walks, MapPoint{0.5f, 0.5f, 0}, MapPoint{0.5f, -18, 0}, side);
            CHECK(cell >= 0 && map.point(cell).x * side > 5 && std::fabs(map.point(cell).y) < 5);
            const int shut = side_cell(map, walks, MapPoint{0.5f, 0.5f, 0}, MapPoint{-18, 0.5f, 0}, -side);  // One side is over the wall.
            CHECK(shut >= 0 && map.point(shut).y < 0);
        }
        float x = 0.5f, y = 12.5f;
        int turns = 0, last = -1;
        for (int i = 0; i < 400 && std::hypot(x, y) > 2; ++i) {
            const int at = map.nearest({x, y, 0}), to = next_corner(map, walks, at, 16);
            CHECK(at >= 0 && to != at);
            turns += to != last;
            last = to;
            const MapPoint goal = map.point(to);
            const float far = std::hypot(goal.x - x, goal.y - y), was = y;
            x += 0.2f * (goal.x - x) / std::max(far, 0.2f), y += 0.2f * (goal.y - y) / std::max(far, 0.2f);
            if ((was - 5) * (y - 5) <= 0) CHECK(x > 8);
        }
        CHECK(std::hypot(x, y) <= 2 && turns > 1);
    }
    // A special enemy: small hits whole, big ones cut, and no gun takes it down much faster than meant.
    {
        Stamina s;
        CHECK(s.take(0.05) == 0.05 && std::fabs(s.take(0.5) - 0.07) < 1e-9 && s.take(0.5) == Stamina::kLeast);
        for (const SpecialKind& kind : kSpecialKinds) {
            for (int a_second : {1, 4, 60}) {
                Stamina one;
                double left = 1.0, lost = 0.0;
                int ticks = 0;
                for (; left > 0 && ticks < 9999; ++ticks) {
                    one.step(1 / 60.0, lost, kind.seconds);
                    lost = ticks % (60 / a_second) == 0 ? one.take(1.0) : 0.0;
                    left -= lost;
                }
                CHECK(ticks / 60.0 > 0.7 * kind.seconds && ticks / 60.0 < 1.5 * kind.seconds + 1);
            }
        }
        // Hits that the game throws away cost it nothing.
        Stamina held;
        for (int i = 0; i < 60; ++i) { held.step(1 / 60.0, 0, 12); held.take(1.0); }
        held.step(1 / 60.0, 0, 12);
        CHECK(held.take(1.0) == Stamina::burst(12));
    }
    // Drops and specials.
    CHECK(drop_rate(0.8, kHealthFrom, kHealthMost, 2) == 0 && drop_rate(0, kHealthFrom, kHealthMost, 1) == kHealthMost);
    CHECK(drop_ease(-1, 1) == 2 && drop_ease(0, 1) == 1 && drop_ease(1, 1) == 0.5 && drop_rate(0, 1, 1, 9) == 1);
    // Purple where the level has no blue crates, none where it has neither.
    CHECK(orb_of(1) == Orb::Blue && orb_of(8) == Orb::Blue && orb_of(19) == Orb::Purple && orb_of(11) == Orb::Purple && orb_of(15) == Orb::None && orb_of(-1) == Orb::None);
    CHECK(orbs_made(Orb::Blue, 5) == 5 && orbs_made(Orb::Purple, 1) == 1 && orbs_made(Orb::Purple, 4) == 1 && orbs_made(Orb::Purple, 10) == 3);
    CHECK(orbs_made(Orb::Purple, 0) == 0 && orbs_made(Orb::None, 10) == 0);
    CHECK(orbs(4) == 1 && orbs(50) == 4 && orbs(200) == 5);
    CHECK(special_for(-1, 1, 1, 0, 0) == -1 && special_for(-1, 0.3, 1, 0.1, 0) == kCourier);
    CHECK(special_for(1, 1, 1, 0.7, 0) == kBrute && special_for(1, 1, 1, 0.7, 0.5) == kBerserker && special_for(1, 1, 1, 0.8, 0) == -1);
}
