# Changelog

Each entry says what was seen in the real game and what only in tests against a pretend one.

## 0.26.0

Tested against a pretend game only. That OpenRAC copies an enemy in the middle of a visit is from reading its source; nobody has seen it do so yet.

- **Waves no longer run out while there are enemies left.** The enemies held back were made only as the level loads or you respawn, so on a long
  visit they were used up. Now, between waves and with nobody fighting you, up to eight at a time are copied from the level's own enemies that are
  alive, unhurt and at rest, until 48 are held again. Once all those are dead there is nobody left to copy, and waves stop until a respawn or the
  next level. Asking for a wave with none held copies some at once.
- The log's "top-up:" lines tell how many were copied, and how long it took.

## 0.25.0

From a log and play of 0.24.0 on Tabora, Joba and Todano. The causes are from the log and the decompiled code; the fixes are tested against a
pretend game only.

- **Todano's Chickenbots v2.0 no longer hang in a hit.** Their code ends a hit only inside their own area. Sent to you, one shot left
  them where they stood, playing the hit and its sound over and over. They are now let go of their area, come at you, and are brought out
  of a hit after three quarters of a second. As specials they have the charge and the dash.
- **Joba's Tribesmen come at you.** They saw you only from their own ground, and were told to taunt, so they stood there. They are
  let go of their ground and go for you. Those riding a beast or flyer are not taken.
- **Todano's Robot Guards stay and fight.** With no clear line to you, or you close, they went off along their own path, 150 units away and up
  into the sky. They now keep shooting from where they are and come over the ground to about 9 units from you. Their own code does not walk, so the mod moves
  them; how that looks nobody has seen yet.
- **More enemies for waves where few kinds can be copied.** Todano held 17, which two or three waves used up. Those that can be copied are now
  copied up to eight times instead of two, until 48 are held. When they are all used the menu says so, in place of "This level has no enemies".
- A flying shot on Joba (3616) is no longer taken for an enemy; 22 of the places for waves went to it.
- Seen in the real game with 0.24.0: waves above ground on Tabora.

## 0.24.0

From a log of 0.22.0 on Tabora. The cause is from that log, OpenRAC's source and the decompiled code; the fix is tested against a
pretend game only.

- **Waves above ground on Tabora.** The level has parts with the ground of only one loaded. The enemies that can be copied belong to the
  underground part, and OpenRAC copies an enemy only on ground. So when you started above ground (a continue point, a death), all
  120 tries failed and no enemy was held for the whole visit. An enemy with no ground under it is now copied as if it stood where you start.
  Dobbo and Todano are built from parts too, so this may help there.
- Such a copy no longer keeps the mark that hides the enemies of the other parts. It may be what made some Crawlers invisible in 0.13.2.

## 0.23.0

From a crash report and play of 0.22.0. The fixes are tested against a pretend game only.

- **The crash on Grelbin.** It was the nanotech that an enemy drops, not the Protopets. As a blue orb reaches you the game plays a sound of
  the blue nanotech crate, without a look at whether the level has one. Grelbin, Joba, Aranos Prison, Smolg, Damosel and Yeedil
  have only purple crates, so there the mod now drops purple orbs, worth four each and fewer of them; none in a level with neither.
  The cause is from the report's addresses in the game's program and the decompiled code.
- **WATCH YOUR BACK! comes first.** It is on screen for a second before an enemy from behind is there, and comes up at once instead
  of fading in. Also for a special enemy that comes from behind you, on any difficulty, and for one that starts a charge or dash out of your sight.
- Seen in the real game with 0.22.0: Protopets on Grelbin come and can be fought.

## 0.22.0

From a log of 0.21.0 on Tabora and Grelbin. The causes are from that log and the decompiled code; the fixes are tested against a
pretend game only.

- **Grelbin's waves were only a puff of sparkles.** A Protopet away from its own area ends itself at once, so all
  that were sent vanished. They are now let go of their area, routes and group, and kept after you within 40 units, with their own chase, bite and turn
  from walls.
- **Waves no longer wait for you to walk near the right spot.** An enemy that is let go of its ground (Swamp Beasts, Brutes, Chickenbots,
  Crawlers, guards, Protopets) comes from anywhere in the level; before, its ground had to be within 80 units, and on Tabora a
  wave was due for about two minutes. In that log Crawlers sent 170 units from theirs fought as usual. The 48 held in a level are used up sooner this way;
  they are made again as you start again or come back.
- **An ordinary enemy no longer wears a special's colour.** After a death OpenRAC keeps the look on the same place in memory, and the
  next enemy there was a plain Crawler in the Caffeinated Intern's purple. The mod takes the look off as you start again.
- Seen in the real game with 0.21.0: enemies from behind on your trail, Crawlers led round walls and to your side, the floor map
  (1.2 ms in its slowest tick).

## 0.21.0

Tested against a pretend game only. The states and places of each kind are from the decompiled code.

- **Brutes, Chickenbots and Tabora's Crawlers find their way round walls too**, as the Swamp Beasts do since 0.20.0. They are held in
  the state in which their own code walks to a place, and then go on fighting. Not Chickenbots on Jamming Array's
  small planet. Brutes stand and shoot, so for them it means walking to where they can see you.
- **Some come from the side**, on Harder and Very hard only: one at a time, with four seconds between, goes round to your left or right
  before it comes at you. "route: ... led round to your side" in the log.

## 0.20.0

Tested against a pretend game only. Where a Swamp Beast keeps the places it walks to is from the decompiled code.

- **Swamp Beasts find their way round walls.** One of a wave that has a wall between you and it, or has come no nearer for two
  seconds, walks to the next corner of the way instead, by the map round you (from 24 units) or along your trail. Its own code still
  does the walking, and hits throw it as before. It is let go once nothing is in its way, and left alone for a
  while if being led gets it nowhere. Only those that came in a wave, not the level's own.
- On Harder and Very hard they may also start round a corner along your trail, 15 to 35 units of walking away.
- New in the log: "route: class ... led / let go / given up / found no way", 40 lines a level at most.

## 0.19.0

Tested against a pretend game only.

- **Trails are kept between visits**, one small file (70 KB at most) for each level in the mod's own folder, written as
  you pause and as you leave the level. Only places and which lead to each other.
- **Checked before use.** A way on the trail is looked at just before an enemy is sent by it. A wall or a crate in it:
  not used, and forgotten after three visits. Floor that is missing does not count against it, as levels like Tabora load in
  parts. A file cut short, spoilt, or of another disc or version is begun anew.
- New in the log: "nav: trail of level ... from the last visit".

## 0.18.0

Tested against a pretend game only.

- **Some come up behind you**, on Harder and Very hard only: every other enemy of a wave, 15 to 28 units back along
  where you walked, with "WATCH YOUR BACK!" on screen as it comes. Only where the floor, the walls and the room there
  are checked just before and it can walk straight at you; else it comes as before. Needs Smarter navigation. In the
  log those lines end with "(behind you, on your trail)".

## 0.17.0

Tested against a pretend game only. It looks and plays like 0.16.0.

- **Smarter navigation**, a switch in the settings, on by default. Off: no map of the floor and no trail, and the
  Vendor runs straight away from you as in 0.15.0.
- **The mod remembers where you walk** in a level, until the game closes. Nothing uses it yet. It needs OpenRAC to say
  what Ratchet does; without that it keeps nothing, and the log says so. The log's line "nav: trail of ... points" comes
  every two minutes and at each load.

## 0.16.0

Seen in the real game with 0.15.0: the Runaway Vendor's flight works. What follows is tested against a pretend game only.

- **The Vendor finds its way.** The mod maps the floor round you while a Vendor is near, a little each tick, and the
  Vendor runs up to 12 units by it: round walls and corners, to where it gets before you, and not into a dead end
  if there is another way. It is cornered only where there really is no way out. Without a map it runs as in 0.15.0.
- The log says how long the map takes: "nav: map of ... squares in ... ticks, the slowest ... ms".

## 0.15.0

Seen in the real game with 0.14.2: glawks likes how hard the moves hit and their new timing, with three charges, almost
four, from a Bodyguard under fire of the RYNO. What follows is tested against a pretend game only.

- **The Runaway Vendor runs away**, on Oozla, Tabora and Maktar. Come within 10 units and it runs up to 10 away from
  you, over safe floor only and short of edges and walls. It stops for breath after each run, so you can catch it, and
  stays when cornered. As with the other moves, hits hurt it but don't stop it. Log lines: "flee: ran ...".

## 0.14.2

From glawks's log of 0.14.1 and what they said of it. The changes are from the decompiled code and tested against a
pretend game only.

Seen in the real game with 0.14.1: seven waves on Tabora and five on Oozla with no crash, no pose to mend and every
Crawler set up. Two charges ran to their end on Tabora, both missed. All the other moves were broken off, and the
Intern on Tabora never dashed.

- **Hits no longer stop a charge or a dash**, from its start to its end. They still take health, and one that kills
  it ends the move.
- **Quicker, and more of them.** The charge: first after 1 s (was 2.5), 2.5 s between two (was 6), 0.75 s of warning
  (was 0.9), 22 units a second (was 16). The dash: first after 1 s (was 2), 2.5 s between two (was 4), 0.7 s of
  jitter (was 1). Both from 4 units off (were 6 and 5), and the wait runs on while a hit throws the enemy.
- **Crawlers start moves as they circle you too.** They could only in the moment they ran in, mostly over before the
  first move was due: why Tabora's Intern never dashed.
- "broken off" in the log now says why.

## 0.14.1

From glawks's crash report and log of 0.13.2 on Tabora. The fixes are tested against a pretend game only.

- **The Tabora crash again.** 0.13.2 did not cure it. Both reports stop at the same call: a sent Crawler blending into
  its very first attack, from a pose whose joints are not its own. How the pose goes bad is not known. So one that
  comes now starts an animation of its own class with no blend, and a Crawler already in the one it attacks with,
  so that the game skips that call. Copies also drop poses the game had lent their originals.
- **Every sent enemy's pose is checked each tick**, and one that can't be its class's is replaced before the game uses
  it. The log says so: "pose: class ... had a broken one, mended".
- **Unseen enemies.** The last two Crawlers sent had never been set up by the game: they belong to another part of
  Tabora. Enemies like that are no longer held for waves, of any kind, unless they are set up anew as they come.

## 0.14.0

Seen in the real game: the Bodyguard's charge and the Intern's dash on Oozla's Swamp Beasts. What follows is from the
decompiled code and tested against a pretend game only.

- **The charge and the dash on Tabora and Maktar**: Spitting Dune Crawlers, Chickenbots and Brutes make them too, with
  the same timing as on Oozla. A Brute stops shooting for it and runs; a hit that throws any of them ends the move.
- A special Crawler keeps its size. The game's own code brought it back to that of the others.

## 0.13.2

- **Fixed: a crash as a sent Crawler attacked on Tabora** (seen in the real game with 0.13.1). The crash report's
  addresses lie in the game's code that keeps a moby's pose as it starts an animation, called by the Crawler's own
  code. The game lends out 16 such poses, and the copies were made while their originals were in one: by the time a
  copy came, the pose was another enemy's. Copies now end that blend as they are made, extra enemies too. The fix
  is from the code and tested against a pretend game only.

## 0.13.1

From a log of 0.13.0 on Maktar and Tabora. The fixes are tested against a pretend game only.

Seen in the real game with 0.13.0: Spitting Dune Crawlers are held, wake and move on Tabora, and the Intern there took
29 hits in 6.1 s. On Maktar the enemies sent ignored the player.

- **Sent Chickenbots and Brutes go for you.** Let go of their own area, they look for you with a height limit of 0
  in the game's code, which nothing can pass, so they were blind until hit. The mod now keeps them after you while
  you are within 40 units and 10 up or down.
- The same for the Elite Henchmen and Brutes, Class II of Boldan and Snivelak, which had the same fault in 0.13.0.
  They shoot from where they come; they do not run at you.
- The log no longer calls an enemy that was only shot "fought", and says how far below its arrival an enemy or a
  special one was, so that a fall off an edge can be told from a kill.

## 0.13.0

Tested against a pretend game only, like 0.12.0.

- **The Caffeinated Intern dashes.** Up to three quick hops in from side to side, a second of jittering on the spot
  (the time to hit it), two white blinks, and a fast dart at you. Every 4 s at most, from 5 to 16 units off, with
  a clear way and safe floor. As with the Bodyguard: Swamp Beasts only, a hit that knocks it down stops it.

From a log of 0.11.3 on Maktar, Tabora, Todano, Barlow and Grelbin (the fixes themselves are not played yet):

- **Waves on fuller planets.** Todano held no enemies back: the extras were made first, and most likely took all
  the room. 16 of those for the waves now come first, and the log counts copies that OpenRAC refuses.
- **Waves on Tabora, Boldan, Snivelak and Grelbin, with Which enemies on All possible.** Their enemies were left
  out because a copy did not wake beside its original. Spitting Dune Crawlers, Elite Henchmen and Brutes, Class II
  are now let go of their ground and woken as they come; Grelbin's Protopets and Receiver Bots, which work on
  other planets, are tried. A kind that only stands there four times is given up.
- **Sent enemies no longer die of their first hit.** A hit kills an enemy that is below the height of its own
  ground, and that height did not move along with it. Most likely why a Bodyguard on Maktar fell after 2 hits.

Still none: Siberius, whose two robots OpenRAC never copies, and the ship levels.

## 0.12.0

Seen in the real game with 0.11.3 (Oozla, Lancer): hits on ordinary and special enemies take what they should, and
special enemies last (Bodyguard 53 hits in 14.8 s). The Minirocket Tube was not in that log. What is below is
tested against a pretend game only.

- **The Overpaid Bodyguard charges.** It rears back and blinks white for 0.9 s, then runs at where you were, 4
  units past it. Step aside or jump over it. It hits as hard as its bite, and only once. Every 6 s at most, from
  6 to 16 units off, with a clear way and safe floor. A hit that knocks it down stops it.
- Only for Swamp Beasts so far, so on Oozla: each kind of enemy has to be read first.
- No newer OpenRAC needed: the whole body leans, not its joints.

## 0.11.3

Seen in the real game with 0.11.2 (Oozla): nanotech drops. A special enemy died to the Minirocket Tube with no
hit counted. What is below is tested against a pretend game only.

- Fixed: hits by rockets were not changed. The mod now changes the hit an enemy reads, whatever put it there
  (`rac2.combat.get_hit`, as OpenRAC's own Difficulty mod does), not the hit as a gun posts it.
- What a special enemy loses in any other way is held to the same limit: most of it is given back.
- The Caffeinated Intern was made weaker than an ordinary enemy on purpose (x0.7 health). It has x1.5 now, and
  lasts at least 5 s under fire.
- The log tells the first 20 hits on enemies in a level, before and after the change, and for each special
  enemy beaten what its hits were made into.

## 0.11.2

Seen in the real game with 0.11.1: beaten Swamp Beasts no longer sink. Special enemies were no tougher than
others. The cause is from reading the code of OpenRAC and the game; the fix is tested against a pretend game only,
which now puts a hit where OpenRAC does.

- Fixed: the mod did not change hits that OpenRAC keeps on its own stack, outside the game's memory. So guns
  and enemies kept their usual strength at every difficulty, lone enemies were not tougher, and special enemies
  had neither more health nor the limit on how fast they lose it.
- **Enemies take more hits than before at the harder difficulties, and fewer at the easier ones.** At Very
  hard with Strength 1, about twice the original.
- The pacing now sees which enemies you are fighting when you hit them, not only when they die.
- Fixed: nanotech never dropped ("0 health orbs of 2" in the log of 0.11.1). An orb has no model, and OpenRAC's
  call to make things refuses what has none; the game's own function makes it now. The log says why when one
  can't come.
- The log says how many hits and seconds each special enemy took.

## 0.11.1

From the first log and picture of 0.11.0 (Oozla): the health bar works and is clear of the game's panel. The
cause below is from reading the game's code, and the fix is tested against a pretend game only.

- Fixed: a beaten Bodyguard sank into the ground and never counted as dead. The Swamp Beasts sent had never
  been set up by the game, and 0.11.0 skipped that step. Now the game sets them up where they come.
- Any enemy of a wave left with no health for 5 seconds is taken away and counts as a kill. The log says so.
- The log tells the state in which each enemy came.

## 0.11.0

From the first session in which waves came (0.10.1, Oozla): they do come, get fought, and drop ammo. What is
new here is tested against a pretend game only, which now keeps the copies' data where OpenRAC does.

- Fixed: the mod could not read or change the data of the enemies it sends, which OpenRAC keeps outside the
  game's own memory. So special enemies had no health bar and no harder hits, every enemy was taken to be
  tied to its ground, and each had its home where the level put it and walked back there, walls or not.
- Special enemies last: at least about 11 s (Bodyguard), 3 s (Intern) or 6 s (Vendor) under constant fire,
  whatever the gun.
- Swamp Beasts, Brutes and Chickenbots are let go of their part of the level when they come and hunt you
  anywhere. Swamp Beasts that wait under water get up on land first, and walk to you when they see nobody.
- Enemies only come where there is room for them: no wall, door or crate close by, and nothing overhead.
- The special enemy's name and bar are under the game's health panel instead of on it. Rank messages move
  out of their way.

## 0.10.1

From the first log of the real game (0.10.0, Maktar and Oozla), where no wave came. Tested against a pretend
game only, whose collision now answers as OpenRAC's does for this game.

- Fixed: no wave, special enemy or drop could ever come. They asked OpenRAC for the floor with a call that
  only Ratchet & Clank 1 has. The mod now reads the collision's triangles and tests the lines itself.
- Any safe ground will do. A spot used to need the very kind of ground that Ratchet stood on.
- **Send a wave** and **Send a special enemy** take enemies from anywhere in the level when nobody near can
  come, and say on screen why when nobody can at all.
- Waves take free roamers from 80 units (was 35), and those that keep to their ground from 30 (was 20).
- The log says what keeps each kind to its ground, why enemies can't be held, and why no spot was good.

## 0.10.0

Tested against a pretend game and a simple model of players only.

- A death with no hit (a fall, a crusher) lowers the difficulty a quarter as much as one in a fight, and does
  not make the next death cost more.
- Kills and damage taken count for less where this mod added enemies and for more where it left some out,
  so its own enemies don't hurry the difficulty along.
- The tests now play modelled players through 1200 fights each: every one settles at one difficulty from
  either end, and better ones higher.
- The log says of each death whether it was by a hit.

## 0.9.0

Tested against a pretend game only.

- The pacing follows the fight. Twice a second the mod counts the enemies engaged with Ratchet, its own and
  the level's (`src/engaged.h`). A build-up slows in a skirmish and stands still with three or more
  engaged, and no wave starts on top of such a fight.
- The rest lasts until things are calm, 10 to 60 s, instead of always 20.
- A wave that nobody fights ends after 12 s, and one that is fought may last 90 s. It was 45 s for both.
- The build-up, the size of a wave and the gaps between its enemies vary by chance.
- The log tells each change of phase and why; the live numbers show the enemies engaged and the tension.

## 0.8.0

Tested against a pretend game only. Which enemy keeps to its ground is from reading the decompiled game,
and not seen in play.

- A registry of which enemies work as reinforcements (`src/reinforcements.h`). Those that can only see and
  fight in their own part of the level are sent only near it. Dobbo's beam emitters are never sent; Joba's
  Tribesmen and the prison's climbing enemy only with All possible.
- A kind that came four times and never joined a fight is not sent again until the game is restarted.
- Held enemies wait far outside the level, so that a squad doesn't pick one as its attacker.
- The log judges each arrival, counts by kind, and says why a wave that is due does not come.

## 0.7.2

Tested against a pretend game only, now with enemies laid out in memory as the real ones are.

- A held copy's data is read in full. Only its first 128 bytes were, so the home most enemies keep
  further in was not moved with them, and some of their parts were not found.
- An enemy that can't be held is no longer copied for the waves. Such copies stayed in the level as
  extra enemies.
- Extras and held copies together never go past the number tested for each enemy.
- A held enemy that lost a part is taken away whole, and what now uses the part's slot is left alone.
- A wave waits while Ratchet is over a gap or on a lift. It used to end there.
- An enemy that runs its death twice counts as one kill.
- The log tells how many of an enemy's places were moved with it, and how many enemies can't be held.
