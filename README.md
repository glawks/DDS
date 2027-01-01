# Dynamic Difficulty System

An OpenRAC mod for Ratchet & Clank 2: Going Commando / Locked and Loaded (USA v1.01, USA v2.00 and
PAL). The game follows how you play: fight well and it gets harder, struggle and it eases off.
Needs an OpenRAC with mod interface 1.27 or later.

**0.26.0 is a test version.** Extra enemies, leaving enemies out, ranks, holding a difficulty, waves, special
enemies and ammo drops are seen working in the real game. The health bar too, and
enemies that come for you from outside their ground. Enemy health and gun strength worked only in tests before
0.11.3. They and the special enemies' toughness are seen working with the Lancer, and nanotech drops too. The
Bodyguard's charge and the Intern's dash are seen working on Oozla's Swamp Beasts, and the charge on Tabora. Their
timing of 0.14.2, which hits no longer stop, is played and liked. So is the Vendor's
flight of 0.15.0, straight on. Its way round corners of 0.16.0, all of 0.17.0 to 0.21.0 (Smarter navigation, below), all the moves on Maktar, the dash on Tabora and the
arena rounds everywhere still have to be played.

[How the director works](docs/DIRECTOR.md) explains the whole system, its numbers and its weak points, for
anyone reviewing or changing it.

## How it reads you

The difficulty runs from -1 (easiest) to +1 (hardest) and starts at 0, the original game.

- Each enemy killed raises it a little, half as much again after 6 kills without being hit.
- Losing health lowers it, by the share of your full health lost.
- Dying in a fight lowers it a lot, and dying again soon after lowers it more. A fall lowers it a little.

It is kept with your save. Ship levels are left alone.

## Your rank

The game tells you on screen how you are doing: a message when you start and each time your rank
changes, and with **Your rank: Always** its name in the corner too. From worst to best:

Wittle Lombax Baby, Crate Botherer, Clank's Backpack, Weekend Commando, Trigger-Happy Hotshot,
Megacorp's Best Customer, Planet-Slaying Psycho.

It follows how you play even while you hold one difficulty. The names are in `src/ranks.h`.

## Choosing a difficulty yourself

OpenRAC's menu over the game has a **Dynamic Difficulty** tab. **Difficulty** there is **Adapts to
you**, or one held from Very easy to Very hard whatever you do: through deaths, levels, saves and
restarts, until you change it. Very hard is the most the mod does at your **Strength**. Damage,
health and ammo change at once; enemy numbers at the next level load or respawn, so choose it at the
title screen, before loading, to have them from the start. The difficulty you had earned waits, and
comes back with **Adapts to you**.

## What it changes

| | Easiest | Hardest |
|---|---|---|
| Damage enemies do | x0.5 | x2 |
| Enemy health | x0.75 | x1.6 |
| Gun damage (not the wrench) | x1.35 | x0.8 |
| Ammo per shot | x0.6 | x1.3 |
| Ammo from pickups | x1.75 | x0.75 |
| Enemies | up to 40% fewer | about 1.5 extra each |
| Health of a lone enemy that can't be copied | same as the rest | x2 on top |

Under a quarter of your total ammo, pickups give up to half as much again, whatever the difficulty.

These numbers are set when a level loads and when you respawn. With
**Which enemies** on **Tested only**, that is the enemies whose copies NG++'s authors tested. **All
possible** adds every other enemy OpenRAC allows: one extra each at most, and none for those whose
copies failed NG++'s tests, which can only be left out.

## Waves

While you play, groups of enemies turn up near you, paced like Left 4 Dead 2's director: a build-up, a
wave, a rest.

| | Easing off | Middle | Hardest |
|---|---|---|---|
| Play before a wave, a quarter more or less | none come | 90 s | 45 s |
| Enemies in it, at Strength 1, about | none | 3 | 7 (10 at most, at Strength 2) |

The time before a wave slows down while an enemy or two are after you and stops while three or more are,
and no wave starts on top of such a fight. The rest after one lasts until things are calm: 10 seconds
after an easy wave, up to a minute after a bad one.

A wave also waits while you are nearly dead, and none comes in an arena
challenge, on ship levels or while you play as Clank. The enemies are copies made as the level loads,
held out of the game until they are needed: 48 in a level, two of each enemy or up to eight where few
kinds can be copied. New ones are made at each load or respawn, and between
waves from the level's own enemies that are alive, unhurt and not fighting (since 0.26.0, not played yet). Kinds that are let go of their ground (below) come from anywhere in the level, others
only if their own ground is within 80 units of you. They appear 9 to 18 units
from you, over open floor and behind the camera where there is room.

Many enemies can only see and fight inside their own part of the level. Swamp Beasts, the Thugs-4-Less
Brutes, the Megacorp Chickenbots, Tabora's Crawlers, the Protopets, Joba's Tribesmen and Todano's Chickenbots and Robot Guards are let go of theirs when they come, and the mod keeps
them after you while you are within 40 units (the Protopets since 0.22.0). The others come only while you are
within 30 units of where the level put them, and come no farther than that from it themselves. A few kinds
whose code is not understood yet never come, unless **Which enemies** is All possible; Tabora, Joba,
Boldan, Snivelak and Grelbin need that for most of theirs. Siberius has none. This list, in
`src/reinforcements.h`, is from reading the game's code and still has to be checked in play: a kind that
turns up four times without ever joining the fight is not sent again until you start the game anew.

**Waves** sets how often, or Off. **Send a wave** in the mod's tab of OpenRAC's menu brings one at
once, from anywhere in the level if nobody near can come, and says on screen when none can. The log tells where each enemy came and what it did in its first ten seconds, a count for
each kind, why a wave that is due does not come, and
each change of pace. The pacing is at
the top of `src/pacer.cpp`, the distances at the top of `src/mod.cpp`.

## Smarter navigation

On by default, in the mod's settings. With it, the Runaway Vendor flees by a map of the floor round you, and the mod
remembers where you have walked in the level: a point every two units. It keeps the trail of each level in a small file in its own folder beside the memory cards,
written as you pause and as you leave a level, so quitting without pausing loses the last stretch. Each way is looked at again just before it is used: one found shut is
left alone, and forgotten after three visits. A file that is spoilt or of another disc is begun anew.

On Harder and Very hard, every other enemy of a wave comes up behind you: 15 to 28 units back along your trail, out of
the picture, where it can walk straight at you. **WATCH YOUR BACK!** on screen says so a second before it is there, as it does for a special
enemy that comes from behind you, and for one that starts its charge or dash there. Where there is no
such place it comes as the others do. On Normal and easier none is sent there on purpose.

A Swamp Beast, Thugs-4-Less Brute, Chickenbot or Crawler of a wave with a wall between you, or that comes no nearer for two seconds, is led to you: round the
walls by the map, or by your trail where the map does not reach. The mod only changes the place it walks to, and the game's own code takes
it there; hits stop it as ever. So on Harder and Very hard it may also start round a corner, out of your sight, and one at a time goes round to your
side before it comes at you. None of this has been played in the real game yet.

Off: no map, no trail, and the Vendor runs straight away from you as in 0.15.0. Turn it off if
the game stutters or enemies move oddly, and say so.

The trail needs OpenRAC to say what Ratchet does (`hero_pose`). Only his steps on his own feet on the level's own
floor count: no jumps, lifts, rails, swings or swimming, and not Clank. Jumps are bridged only where the floor under them can be walked.
The log's line "nav: trail of ..." says what it got.

## Special enemies

Some waves bring one glowing enemy, announced on screen: about one in three in the middle, three in
four at the hardest. When you are low on health or ammo, the one with supplies turns up more.

| | Health | Lasts at least | Its hits | Size | Bolts | Drops |
|---|---|---|---|---|---|---|
| Overpaid Bodyguard (red) | x3 | 11 s | x1.5 | x1.3 | x3 | ammo, and nanotech if you are hurt |
| Caffeinated Intern (purple) | x1.5 | 5 s | x2 | x0.8 | x2 | the same |
| Runaway Vendor (gold) | x2 | 6 s | x1 | x1.1 | x5 | three lots of ammo, two of nanotech |

While one is near, its name and health show in a bar under your own at the top of the screen: the one you hit last,
if there are more. An enemy whose health can't be read shows its name alone. The look is in
`src/health_bar.h`.

On Oozla, Maktar and Tabora the Bodyguard **charges**: it rears back and blinks white, then runs at where you were. Step aside or jump.
The Intern **dashes**: hops in from side to side, jitters on the spot, blinks white, and
darts at you. Hits hurt them during a move but no longer stop it, short of the one that kills them.
The Vendor **flees** when you come within 10 units: short runs away from you, round walls and
out of dead ends, with a stop for breath after each. Corner it where there is no way out, or catch it as it stops.

However big the gun, it can only take so much off one in a second: the time in the table is under constant
fire. The health and hits come on top of the difficulty. **Send a special enemy** in OpenRAC's menu brings each in turn.
The names and numbers are in `src/relief.h`.

## Health and ammo drops

Enemies drop nanotech once you are under 75% health, and ammo once your guns are under 60% on average:
the lower, the more often. Twice as often at the easiest, half as often at the hardest. Ammo is
mostly for your emptiest guns, never for the RYNO II. Nothing drops in arena challenges on a clock or
with counted shots. The log tells what dropped and why.

## Arena rounds

The rounds of the Maktar and Joba arenas follow the difficulty too, except the one being fought. A
kind of enemy never goes past the number the arena keeps of it, so rounds that were full already do
not grow. Challenges on a clock or with counted shots, and Joba's cage matches, are left alone.

## Lone enemies

An ordinary enemy that stands alone and can't be copied, because a script uses it or there is no clear
spot beside it, gets more health as the game gets harder. The log names each one.

The number of these never changes, because OpenRAC refuses to copy them:

- enemies a wave, an arena, a door or a script counts or names
- bosses, turrets and spawners
- Tabora's and Grelbin's creatures that drop crystals and moonstones, Grelbin's Y.E.T.I.s, and the
  riders on Siberius's cart

The game's log has a line for each level loaded with how many enemies are in each group.

## Settings

**Challenge**, **Adapts** and **Strength** set how it follows you, **Can get easier** and **Can get
harder** hold it to one side, and each change has its own switch. **Difficulty details: Live numbers**
prints every value while you play.

It stacks with NG++ and Difficulty if they are on. It does not work in multiplayer parties.

## Building

```sh
python3 tools/fetch_sdk.py
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
python3 .sdk/openrac-mod-sdk-*/tools/package_mod.py build/package/dynamic_difficulty -o dist
```

The numbers to tune are at the top of `src/director.cpp`.

## Credits and license

GPL-3.0-or-later. The game addresses, the list of enemies safe to copy and the ammo rule come from
OpenRAC's [NG++ and Difficulty](https://git.openrac.dev/OpenRAC/openrac-mods) mods.
How Brutes and Chickenbots are let go of their ground comes from the OpenRAC fork of
[OpenRAC Commando](https://github.com/mikedesigns101-cell/OpenRAC-Commando) (GPL-3.0-or-later).
