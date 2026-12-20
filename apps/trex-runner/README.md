# T-Rex Runner

An offline, Chrome Dino-style endless runner for the 400 × 300 E-Ink panel.
The interface is English and uses a pixel font. There is no network access,
telemetry, or sound.

## Controls

- **UP** starts from the waiting screen and jumps while running. Releasing UP
  ends a jump early when the reference fast-fall rule applies.
- **OK** starts, pauses, or resumes. It restarts from Game Over, victory, or
  the records screen.
- **DOWN** is held to duck, or pressed in the air for a fast fall.
- **DOWN** opens records from waiting, Game Over, or victory. On the
  high-score accent, DOWN shows the top-5 table immediately.

Game Over and victory remain on screen until the player chooses an action.
A new high score gets a `NEW HIGH SCORE` accent; the table then appears after
five seconds or on DOWN. Records are ordered by score, then by the older
timestamp and record ID. The five best scores and their dates persist in the
application store under `records`.

The score reaches a maximum of **99999**, where the victory screen appears.
The scoreboard spans the top of the panel: the high score at the left edge,
the current score at the right, both padded to five digits.

## E-Ink behaviour

Game logic uses fixed-point Q16 values and a 16.667 ms logical frame. The
panel timer fires every 250 ms and every tick advances exactly 15 logical
frames; there is no wall-clock catch-up, so a panel that refreshes more
slowly makes the game run slower in step with it instead of bursting.
Button presses never redraw the panel between ticks; the timer owns the
running refreshes and they are non-blinking. Pause, records, and other state
changes request clean refreshes. The high-score accent stays five seconds,
longer than the documented 2-3 second clean panel refresh.

Running and paused screens are preserved through stack unload/focus through
the application session. A run that was going comes back frozen on its last
frame: the panel keeps the picture and the world moves again on OK, so
returning never drops obstacles into the player's lap. Persistent records are
saved when they change and again during blur/termination. If saved records
cannot be restored, the app shows a storage error in the table, does not
overwrite the unreadable saved value and does not award a new high score from
a table it cannot trust; a later load retries the restore. Failed writes
remain retryable. Runs made with a hidden debug setting are never recorded.

## September 2 cake

On September 2, a cake appears during a run. Collecting it gives the dinosaur
a party hat. The hidden `debug_cake` setting makes the cake appear immediately
for testing; it does not require the date.

## Sky

Clouds drift right to left at a fifth of the ground speed, spawning at random
gaps while the screen holds up to six. When the score crosses 700 a night
falls for twelve seconds: the panel inverts, the moon drifts through its
seven phases and two stars cross the sky with it. The current score flashes
briefly at every multiple of 100, and the waiting screen's dinosaur blinks
three times before settling.

## Hidden debug settings

- `seed`: a numeric seed for repeatable obstacle generation.
- `debug_score`: start at a numeric score, clamped to 0-99999.
- `debug_cake`: show the cake immediately.
- `debug_duck`: hold the ducking pose, for the duck sprites and their hat.
- `debug_win`: start ten points before victory.

These settings are hidden in the application settings UI and are intended for
tests and demonstrations.

## Tests

From the repository root:

```sh
../perinkpheral-os/tools/perinkpheral app-check apps --app trex-runner
../perinkpheral-os/tools/perinkpheral sim-test tests/trex-runner --jobs 1
```

The native tests cover mechanics, hitboxes, seeded generation, scoring,
records, controls, sessions, dates, refresh requests, debug settings, and the
sky (cloud drift, night, score flash, blink). The simulator scenarios cover
the basic lifecycle, a deterministic 500-point run, the cake/party hat, the
duck pose with its hat, night, and victory/records.

## Differences from the reference

The mechanics, hitboxes and sprites follow `arnellebalane/trex-runner`, with
deliberate differences for the 400 x 300 panel: speeds and acceleration are
retuned so reaction time matches the reference on the narrower field, the
ducking outer hitbox is 59 px wide where the reference uses 44, and the
timing model is a fixed number of logical frames per panel tick instead of
wall-clock catch-up.

## License

See `LICENSE` and `NOTICE`. Mechanics and reference sprites are derived from
`arnellebalane/trex-runner`; the Chromium copyright and BSD-3-Clause terms are
preserved. The cake and party hat are original pixel art.
