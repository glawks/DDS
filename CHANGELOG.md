# Changelog

Each entry says what was seen in the real game and what only in tests against a pretend one.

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
