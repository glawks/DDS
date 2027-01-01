# How the director works

A guide for someone (or some model) reviewing this mod with no other background. It describes
0.11.2. Where this text and the code differ, the code is right.

## The short version

This is a native C++17 mod for *Ratchet & Clank 2: Going Commando* running on OpenRAC, which loads it
as a library and lets it hook game functions and read or write the game's memory. The goal is a
director in the spirit of *Left 4 Dead 2*: it watches how the player is doing and changes the enemies,
the guns, the ammo and the pacing to match.

There are two loops, both running all the time:

1. **The level** (slow, minutes): one number from -1 (easiest) to +1 (hardest). 0 is the original game.
   It says how hard things are.
2. **The pacer** (fast, seconds): a build-up, a wave, a rest. It says when enemies are sent.

Everything else reads one or both of them.

```
 kills, damage taken, deaths
        |                    \
        v                     v
   Director (level)       Pacer (tension, phase) <--- level, health, enemies engaged
        |                     |
        |                     v
        |                  waves ----> special enemies (chance by level and need)
        v
   damage, enemy health, gun power, ammo, enemy counts, arena rounds, drop rate
```

## Where things are

| File | What is in it | Touches the game? |
|---|---|---|
| `src/director.h/.cpp` | The level, and the multipliers it gives | No |
| `src/pacer.h/.cpp` | Build-up, wave, rest | No |
| `src/engaged.h` | Which enemies are in a fight with the player | No |
| `src/ground.h` | Lines against collision triangles | No |
| `src/floor_map.h` | A map of the floor round the player, and the way the Vendor flees over it | No |
| `src/routes.h` | Which enemies can be led round walls, and when one is | No |
| `src/trails.h` | Where the player has walked in the level: points and links, and their file | No |
| `src/reinforcements.h` | Which enemies can be sent, how far, and how they did | No |
| `src/relief.h` | Drop rates, and the special enemies' numbers | No |
| `src/ranks.h` | The rank names shown to the player | No |
| `src/arena.h` | Arena round tables and the rule for their counts | No |
| `src/health_bar.h` | The special enemies' health bar | Draws only |
| `src/game.h` | Game addresses, record layouts, class lists | Data only |
| `src/mod.cpp` | Hooks, copies, spawning, drops, menu, overlay | Yes, all of it |

The tuning numbers are constants at the top of the files named here. `openrac-mod.json` has the
player's settings.

## Loop 1: the level

`Director` in `src/director.cpp`. Only these move it:

| Event | Step | Notes |
|---|---|---|
| An enemy dies | +0.012 | +0.018 from the 6th kill in a row without being hit. A second death within 5 s is the same one |
| Damage taken | -0.15 x share of full health lost | Counted after the mod's own scaling |
| Death by a hit | -0.20 | -0.08 more for each recent one, up to three. 15 clean kills clear the count |
| Death with no hit (a fall, a crusher) | -0.05 | Does not make the next death cost more |

Then:

- **Room**: a step toward an end is multiplied by the distance left to it (`1 - level` going up from
  above 0), so the ends are approached slowly and left quickly.
- **Crowd**: the kill and damage rows are divided by how many enemies there are now for each one the level
  put there (extras, wave enemies and left-out ones counted), from half a step to one and a half. The mod's
  own enemies would otherwise hurry the level along. Both rows are divided, so where a player settles
  barely moves.
- **Challenge** (Relaxed, Balanced, Tough) multiplies the negative rows by 1.5, 1 or 0.6.
- **Adapts** (Slowly, Normally, Quickly) multiplies every step by 0.5, 1 or 2.

So near 0 at default settings, a full bar of health costs about 12 ordinary kills, or 8 clean ones, and
a death, with the bar that led to it, about 29 ordinary kills.

There is no decay over time: the level only moves on these events. It is kept with the save.

The player can also hold a fixed level from OpenRAC's menu. The level they had earned waits unchanged
meanwhile. A second number, `form`, keeps following their play even then, and picks the rank shown on
screen (seven, from "Wittle Lombax Baby" to "Planet-Slaying Psycho").

### What the level changes

Multipliers are geometric: `end ^ (|level| x strength)`, so they are 1 at level 0 and reach the listed
value at the ends with **Strength** at 1 (it can be 0.25 to 2).

| | Level -1 | Level +1 | How it is done |
|---|---|---|---|
| Damage enemies do | x0.5 | x2 | Hook on the hero taking damage |
| Enemy health | x0.75 | x1.6 | Hook on the hit an enemy reads (`rac2.combat.get_hit`), divided by it; the health itself is not touched |
| Gun damage | x1.35 | x0.8 | The same hook, for gun hits only (never the wrench) |
| Ammo per shot | x0.6 | x1.3 | Hook on taking ammo; fractions carry over |
| Ammo from pickups | x1.75 | x0.75 | Up to half as much again under 25% total ammo, at any level |
| Extra enemies | none | 1.5 copies each on average | At level load and respawn only |
| Enemies left out | 40% | none | At level load and respawn only; a squad always keeps one |
| A lone enemy that can't be copied | none | x2 health on top | Makes up for not getting copies |

Enemy health and gun damage multiply: at level +1 an enemy takes 2 times as many gun hits to kill
(1.6 / 0.8).

Arena rounds in the two arenas follow the same extra and left-out rates, by editing the game's table of
counts. The round being fought is never edited.

## Loop 2: the pacer

`Pacer` in `src/pacer.cpp`.

**Who is engaged.** Twice a second `src/engaged.h` judges every living enemy near the player, sent by the
mod or not. It counts for 8 s after it is hit, or was within 10 units as the player got hurt, and for
3 s after it came at him. It never counts beyond 25 units. An enemy that stands far off, sleeps or lost
him stops counting by itself. The game has no such flag that is the same for all enemies; this is a
guess from what they all show, and a shooter that stands still is only seen once it hits or is hit.

**Build-up.** Seconds before a wave: 150 at level -1, 90 at 0, 45 at +1, evenly between, times the
**Waves** setting, and by chance up to a quarter more or less. They only run at full speed while nobody is
engaged: at half with one or two, and not at all with three or more. A wave that is due still waits while:

- the level is -0.6 or lower (no waves at all),
- three or more enemies are engaged,
- the player has under 35% health,
- tension is 0.7 or more, or
- nobody can be sent: no held enemy near, an arena challenge, a ship level, or playing as Clank.

**Tension** is 0 to 1. Losing a full bar of health adds 1.5, a kill adds 0.06, and it drains by 0.05 a
second, at under a third of that while anyone is engaged. It delays a wave and makes the rest longer. It
does not stop a wave that has begun, and it never touches the level.

**Wave.** Size is `round(3 + 4 x level x strength)`, by chance up to a quarter more or less, from 1 to 10.
Enemies come 0.4 to 1.2 s apart. Once all have come it ends when a quarter or fewer of them are left, or
when nobody was engaged for 12 s. No wave is longer than 90 s.

**Rest.** Until there were 5 s with at most one enemy engaged, tension at 0.25 or less and health at 35%
or more: at least 10 s, at most 60. Then the next build-up starts.

The log has a `pace:` line for each change of phase.

### Where wave enemies come from

No OpenRAC call known to us makes a live enemy in the middle of a level. The way round it:

1. As the level loads (or the player respawns), the mod makes up to two spare copies of each enemy
   that can be copied and held, 48 at most. 16 of them are made before the extras, which would fill a crowded level. Extras stay
   within the number of copies tested for that enemy; the spares, which do not run, may be one more.
   Tabora, Dobbo and Todano have up to three parts with the ground of only one loaded, and OpenRAC copies an enemy only on ground. So
   one with none under it is moved to where Ratchet starts (or to an enemy of his part) for the moment of the copy (`Borrowed`), and
   the copy loses the flag that hides the enemies of the other parts. Simulated only; the log says "made where there is ground".
2. It holds them out of the game: not run, not drawn, no collision, not a target, and 2000 units away, so
   that a squad that picks its member nearest to Ratchet does not pick one that never moves.
3. For a wave it picks held enemies whose original stands near the player (see the registry below) and at
   about the same height, moves them to a spot 9 to 18 units away, rewrites the home positions kept in their
   data, lowers the height below which a hit kills them, and lets them go. An enemy that has lost a part by then is taken away instead.

Collision is read as triangles (`collision_triangles`) and the lines are tested in `src/ground.h`: OpenRAC's
`collision_line` answers nothing for this game, which is why no wave or drop could come before 0.10.1.
Ground that drowns, burns or kills is refused unless the player or the enemy's own place is on it.

A wave asked for in the menu may take any held enemy, the nearest first. How those from far off do is
counted apart: once two of a kind that should keep to its ground came at the player, it is taken to roam.

A spot needs a floor and a clear path to the player. The first half of the tries for each enemy must be
outside the camera's view; after that any valid spot will do. There must be room to stand too: no wall or
solid object within 1.6 units and 2.5 units of air above (`room_for` in `src/ground.h`). The search is spread over ticks, and waits
while the player is off the ground.

So a wave is always made of the kinds of enemy already around, and a cleared or empty area can run
out: held enemies come back only at the next load or respawn.

### Which enemies can be sent

That a copy works beside its original does not say it works elsewhere. Most enemies see, chase and stay
by numbers of paths and areas of the level, kept in their own data. `src/reinforcements.h` lists, for
each kind that is copied, where those numbers are. As a copy is held, they are read:

| | Sent when the player is | May come |
|---|---|---|
| Free: none of its numbers names a path or area | within 80 units of its original, and 15 up or down; from anywhere if it is let go of its ground (`kFreed`) | anywhere valid |
| Keeps to its ground: at least one does, or its code needs one | within 30 units, and 8 up or down | within 30 units of its original |
| Part of its place, or its code not understood | never (the second kind with All possible) | |

Some kinds did not wake when they were copied beside their originals (`kNoCopy` in `src/game.h`). With All
possible, those that the mod knows how to wake (2502 Spitting Dune Crawler, 3747 Elite Henchman, 3748 Brute,
Class II, 2921 Protopet), and one that fights on other levels (3809 Receiver Bot), are held for the waves only.
This comes from reading the decomp. In the real game the Crawlers come and fight on Tabora, also 170 units from
theirs (0.21.0). Protopets were sent there as they are until 0.21.0, and all of them vanished: off its area its own code
ends one at once. Since 0.22.0 they are in `kFreed`, and `pet` carries their chase on, which their code breaks off each
tick for want of a target; that is not played yet. Nobody has seen the others.

Between waves `top_up` in `src/mod.cpp` copies more from the originals (0.26.0, not played yet). A copy is as its original is at
that moment, so only from one that is alive, unhurt and in no fight; each is checked just before, as OpenRAC's answer may be from the load.
OpenRAC knows a copy by its place in the game's pool, and would take a new one in a dead one's place for that one: its death would
not count, or count as its original's in the save. So `Withdrawn` keeps those places from being given out while copies are made.
OpenRAC's room for copies (512 KB of data, 1,024 in all) is emptied only at a load; after 24 refusals in a row the mod stops asking.

`kFreed` in the same file lists kinds that are let go when they come (2466 Swamp Beast, 2501 Brute, 2638
Chickenbot): the numbers that tie them become -1, which their code takes as "no area" and then sees by
distance. For the Brutes, Chickenbots and guards that is not enough: they pass a height limit of 0 with it,
which nothing is ever under, so without an area they never see the player (0.13.0 on Maktar: every one sent
ignored him). `hunt` in the same file therefore tells every tick, while the player is within 30 units (40 once
it fights) and 10 up or down, how to keep such a one at him: the Brute's "saw him lately" timer is kept up, a
calm Chickenbot is started on its chase and its "lost him" timer kept up, and a guard is started on its round of
shots with the behavior that does not stop for want of a target. They count as free, whatever their numbers. Since 0.25.0 also Joba's
Tribesmen (3317, 3318: areas and paths out, and the mood in which they taunt set to the one in which they attack; only
while the part of the level their code runs in is loaded), Todano's Robot Guards (3007: kept in their fight, since otherwise they leave along
their path, and moved over checked floor by `carry`, since off it they do not move) and the Chickenbot v2.0 (4587: as the
Chickenbot; its code ends a hit only inside its area, so `hunt` ends it after 45 frames). Not played yet.
One that waits in water, a drop ship or on its way in
is put in the state in which it fights; a Swamp Beast is set up anew by the game's own code, where it came.
One sent that has no health left for 5 s but is still there is taken away by the mod, as a kill. A Swamp Beast with nobody in sight walks to its home, so its home is
kept at the player. The Brute's and Chickenbot's part is from the OpenRAC Commando fork, seen working by its
authors; the Swamp Beast's is from reading the decompiled code. Other kinds are not on the list because
their attack needs their area (2633, the Mutant Firefly), or because nobody has worked them out yet.

The copies' data is not in the game's 32 MB but in a room of OpenRAC's at 0xE0200000. Before 0.11.0 the mod
took that for a bad address: it moved no homes, judged every enemy tied, and found no health.

A copy takes its original's animation as it is. In the middle of a blend that is one of 16 kept poses, which the
game lends to the original only, so `end_blend` in `src/mod.cpp` puts each copy at the end of it at once.

Distance stands in for the real areas, which have no OpenRAC call and lie elsewhere on each disc.

Ten seconds after each arrival the enemy is judged: fought (next to the player as he was hurt), came at
the player, was shot first (hit or killed before either, which says nothing of its kind; before 0.13.1 this
counted as fought and hid that the Chickenbots were blind), did something else, stood still, or vanished by
itself. A kind that stood or vanished four times and never
fought or came is not sent again until the game is restarted. Reading an enemy's area as free when it
is not would show here as "stood still" or "vanished".

## Special enemies

At most one a wave, always the first to arrive. `special_for` in `src/relief.h` decides with one roll:

- If the player is needy (under 50% health or under 40% ammo), a 40% chance of the Runaway Vendor.
- Otherwise, above level -0.2, a chance of `0.35 + 0.4 x level`: 40% Bodyguard, 40% Intern, 20% Vendor.

| | Health | Its hits | Size | Bolts | Always drops |
|---|---|---|---|---|---|
| Overpaid Bodyguard | x3 | x1.5 | x1.3 | x3 | 1 ammo, 1 health if hurt |
| Caffeinated Intern | x1.5 | x2 | x0.8 | x2 | 1 ammo, 1 health if hurt |
| Runaway Vendor | x2 | x1 | x1.1 | x5 | 3 ammo, 2 health if hurt |

`Stamina` in `src/relief.h` limits how fast one can lose health: full to nothing in 12, 6 and 7 s at the
quickest, with at most a second's worth or 12% in one go. It goes by the health really lost, so hits that
the game throws away cost the player nothing. Smaller hits hardly stagger it, as the game goes by the share
of health a hit takes. What one loses without reading a hit is held to the same limit and the rest given back.

One that comes starts an animation of its class afresh (`fresh_pose`), and `mend_poses` checks each sent one's pose every
tick (`src/pose.h`): a pose with joints its class has not crashes the game at its next change of animation. Enemies that the
game has not set up yet (state 0) are not held, except kinds that are set up anew as they come.

The Bodyguard has a move of its own (`kCharge` in `src/charge.h`): when Ratchet is 4 to 16 units off with a clear
way over safe floor, it rears back for 0.75 s, blinking white, then runs at 22 units a second along the line it
had 0.2 s before, 4 units past him. It hits once, as hard as its bite, unless he is 1.6 units over it. The
first comes 1 s after it does, and 2.5 s lie between two: about three in a fight of 12 s. The game's own code for it runs on meanwhile, so it is hit and animated as ever; the mod only
writes its place, pitch and heading.
The Intern's (`kDash`) runs on the same code: at 4 to 16 units, up to three hops of 4 units, 55° to one side of him and
then the other, 0.7 s jittering on the spot, 0.5 s with two blinks, and a dart at 24 units a second. It waits as long between two.
The Vendor's (`kFlee`) too: with Ratchet within 10 units it runs up to 10 units at 13 a second, 23° to one side of straight
away from him and the next time to the other, or up to 80° off where there is more room. It ends a unit short of a
wall, an edge or bad floor, hits nobody and does not blink. At least 2 s lie between two runs, so it makes under 4 units
a second on the whole. With no 5 units free any way it is cornered and stays. In between its own code fights on.

That is without a map. While a Vendor is here the mod keeps one of the floor round Ratchet (`src/floor_map.h`,
`update_map`): 48 by 48 squares of a unit, spread from his own to each next one that has a floor within 1.8 units of
height, safe ground, room to stand and no wall between. 64 squares a tick, so about 0.6 s for a whole one. It is kept
until he is 4 units from its middle, for 10 s, or until something new stands in the way. `Flights::choose` then finds how
far each square is to walk for Ratchet and for the Vendor, and keeps those the Vendor reaches first, 5 to 12 units off.
Of up to 32 it takes the one that is farthest for him, where a way on past it counts for up to 14 units more: so it
avoids dead ends. `plan_flight` goes there in straight pieces, each checked against the collision as it is then. The log's
"nav:" line has the map's squares and its slowest tick; "flee:" has the corners, and "no map" when it went without.

### Smarter navigation

All of this can be switched off in the settings. A log of 0.21.0 on Tabora shows it run in the real game: maps of 480 to 800
squares at 1.2 ms in the slowest tick, enemies that start behind on the trail, and Crawlers led by map, by trail and to the side.
Not seen there yet: the other kinds being led, and a trail read back from its file.

- **The trail** (`src/trails.h`). As Ratchet walks, a point every 2 units, at most 2,048 in a level, each linked to those one can walk
  straight to. Only in states in which he is on his own feet (`on_foot`, from OpenRAC's `hero_pose`) and with the
  level's floor within 0.75 of his place. A jump is bridged if the floor between is clear and no longer than 12. The
  point he was at longest ago goes first when it is full.
- **Its file**, one for each disc and level in the mod's own folder: a version, a checksum, places and links. A link is
  looked at just before it is used. Shut: not used on this visit, gone after three visits. Floor missing: no verdict.
- **From behind**, from the tier Harder on: every second enemy of a wave comes from a point of the trail 15 to 28 units of walking
  back, where it is behind the camera and can go straight at him. For the kinds below also round a corner, to 35.
- **Led** (`src/routes.h`, `lead_enemies`). Swamp Beasts (2466), Brutes (2501), Chickenbots (2638) and Crawlers (2502)
  that came in a wave. With a wall in the straight way, or no nearer for 2 s, the mod writes the next corner over the
  place that the enemy's own code walks to. Brutes, Chickenbots and Crawlers are held in the state in which their code walks to a
  place, and then put in the one in which they fight. Nothing of their position is written. Hits, bites, shots and the
  specials' own moves go first. It stops when the way is clear, or after 4 s of getting nowhere.
- **From the side**, from Harder on: one at a time, one that could come straight is led to a place 8 units to his side first.

What only the game can show: whether the states and places read from the decompiled code are right in play, whether a
led enemy looks right as it walks, and what the lines of collision cost in a real level. The log's "nav:" and "route:" lines are for that.

Only kinds in `kChargers`, each after reading its code; others come without a move. `stance` says when each may start one
and go on with it:

| Kind | Starts as it | Its own code meanwhile |
|---|---|---|
| Swamp Beast (2466) | walks | may bite |
| Spitting Dune Crawler (2502) | circles him or runs in | may spit. It undoes changes of size, so the mod sets that each tick |
| Chickenbot (2638) and v2.0 (4587) | chases | may strike. Not on Jamming array's small planet |
| Brute (2501) | turns, aims, shoots, steps aside or loads | is kept running (state 6) so that it does not slide, and aims again after |

From its start to its end no hit throws it out of the move (`brace`): the mod raises the share of health at which the
game throws that enemy (`HitReaction.small_hit`, `big_hit`, `ignores_small`) and puts the numbers back after. Hits still
take health, and one that kills it ends the move. Between moves hits throw it as ever, and the wait runs on meanwhile.
"charge: broken off" in the log says what ended one.

These stack with the level's multipliers. They are the same enemies with other numbers, a glow and a
health bar. The "hits" column edits damage fields in the enemy's data whose
meaning is partly a guess of the decompilation, so some kinds of enemy may ignore it.

## Drops

Each enemy killed within 40 units may drop health and ammo, by need:

```
rate = most x (from - have) / from x ease        (0 when have >= from; at most 1 a kill)
ease = 2 ^ -(level x strength)                   (exponent held within 1.5 either way)
```

| | `from` | `most` | One drop |
|---|---|---|---|
| Health | 75% | 0.6 | 8% of full health, 1 to 5 orbs |
| Ammo | 60%, averaged over the guns owned | 0.6 | One pickup, for a gun picked by how empty it is |

Rates add up in an accumulator instead of being rolled, so a rate of 0.5 is every second kill. The RYNO
II never gets ammo this way. Nothing drops in arena challenges with a clock or counted shots.

## Limits of the platform

- Enemy numbers can only change at level load or respawn, apart from the held copies above.
- OpenRAC refuses to copy enemies that a script, door, wave or arena counts, and bosses, turrets and
  spawners. Their number can't change.
- By default only enemies whose copies were tested by the authors of the NG++ mod are copied.
- An arena round ends only when exactly the listed number has come, so its counts can't go past the
  fighters that the arena holds.
- Ship levels are left alone.

## What has been checked

- **In the real game:** loading, extra and left-out enemies, holding a fixed difficulty, live numbers, the
  ranks; and in 0.10.1 on Oozla that waves and special enemies come and get fought, ammo drops, and the
  changes of pace; in 0.11.0 that the health of a special enemy is read and its bar shown.
- **In 0.11.3 on Oozla, with the Lancer:** hits on ordinary and special enemies scaled as meant (8.0 made 4.4, and 1.5
  on a Bodyguard), none unseen. Rockets were not in that log.
- **In 0.22.0 on Grelbin:** Protopets come, are hit and die. A blue nanotech orb crashed the game there: as it reaches Ratchet it plays a
  sound of the blue nanotech crate, which that level does not have. `orb_of` in `src/relief.h` picks the orb by level since 0.23.0
  (not played yet).
- **In 0.11.2 on Oozla:** nanotech drops, and the count and limit on a Lancer's hits on a special enemy (21 hits
  in 4.4 s, where the limit was 4 s).
- **Not for every gun before 0.11.3:** enemy health, gun strength, special toughness and the count of enemies in
  a fight. Up to 0.11.1 no hit was changed (`rac2.combat.post_hit`'s request is on OpenRAC's stack, which the mod
  took for a bad address). In 0.11.2 rockets were not: a special died with no hit counted. The game's collision
  code can put a hit in the ring itself, so the mod now changes the hit as the enemy reads it. Any impression of
  the difficulty from before is mostly of the damage taken, ammo and numbers.
- **Only in tests against a pretend game** (`tests/load_test.cpp`): what 0.11.0 changed (reading the copies'
  data, moved homes, enemies let go of their ground, room to stand, the health bar and the limit on it), and
  the arena rounds; the Intern's dash on anything but Oozla's Swamp Beasts, the charge on Maktar, and the Vendor's way by the map.
- **Only read in the decompiled code:** every entry of the registry. The log's `wave:` lines are there to
  confirm or correct them.
- **Open:** random lag spikes were seen with 0.5.1. The cause is not known, and it may not be this mod.

No tuning number has come from measured play. They are first guesses.

## Weak points worth a second opinion

1. **Kills are the only thing that raises the level.** In simulation this settles at one level for each
   skill, from either end, because harder enemies also do more damage (`play` in
   `tests/director_test.cpp`). Whether real players do is not known. A hazard that hurts, such as lava, still
   counts as a hit.
2. **Skill is read narrowly.** Accuracy, time to kill, weapon choice, near misses, dodging and
   avoiding fights are not seen. A careful, slow player and a reckless fast one can look the same.
3. **The upgrade curve is not seen.** Weapon levels, armour and maximum health grow over the game and
   are only felt through kills and damage.
4. **A lot moves at once.** At a high level enemies hit harder, live longer, are more numerous and the
   guns are weaker, together. Would fewer changes, or ones brought in one after another, feel better?
5. **Who is engaged is a guess** (see above). It ignores how strong each enemy is and how low ammo is.
   L4D2's relax phase also lasts until the players have moved on; this one's does not look at that.
6. **Waves ignore progress.** They follow the fight, but have no idea of how far through the level the player is,
   or whether they are backtracking or standing still.
7. **Help can be farmed.** Drops follow need, so staying at low health near easy enemies pays.
8. **Special enemies are only numbers.** What behaviour could be added without new models or animations?

When proposing a change, it helps to say which file and constant it touches, whether it can stay in the
parts that need no game memory, and how the player would notice it.

## Building and testing

See the README. The tests need no game and no game files:

```sh
python3 tools/fetch_sdk.py
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
```
