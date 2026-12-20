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

A top-five finish opens records automatically five seconds after Game Over.
DOWN opens them immediately. OK cancels the pending transition and restarts.
Other Game Over results and victory wait for input. A new high score shows
`NEW HIGH SCORE` for five seconds before the table. Equal scores use the
older timestamp first, falling back to entry order when a date is missing
or both dates are the same. The five best scores and dates persist under
`records`.

The score reaches a maximum of **99999**, where the victory screen appears.
The scoreboard spans the top of the panel: the high score at the left edge,
the current score at the right, both padded to five digits.

## E-Ink behaviour

Game logic uses fixed-point Q16 values and a 16.667 ms logical frame.
The timer advances five frames per callback (83, 83, 84 ms). Buttons can
change the next step three times per display interval. A late callback
advances the same five frames, preserving each opportunity to act.
Every 15 frames (250 ms nominal) the game publishes a picture. Intervening
draws and session restores reuse the last published picture. The session
includes both simulation and display state. Updating from session version 2
discards an unfinished run and preserves the separate records store.

Running refreshes use NO_BLINK, including night transitions. Pause, Game
Over and records request clean refreshes. The five-second transition delay
allows for the documented 2-3 second clean refresh. Verify inversion and
ghosting on a physical panel.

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

The native tests cover mechanics, hitboxes, records, controls, session
restoration and the display cadence. The long-run check sends short UP
taps through the button handler on seeds 1 through 1000. Each run must
reach 500 without a collision. This checks reachability under scripted
input. Human reaction time and panel latency still need device testing.

The simulator runs the ordinary application for victory and records.
Two unseeded runs exercise the automatic high-score screen, the table,
an equal score in second place and restart. Seeded and debug runs leave
the table empty. For moving scenes, `tests/fixtures/trex-runner` links
the production sources and holds a specified frame for pixel comparison.
Only the long scenario enables the same test player as the native check.
It runs from zero on seed 123 to frame 3945 (519 points). The test player
and frame hold are excluded from the catalog package.

## Differences from the reference

The mechanics, hitboxes and sprites follow `arnellebalane/trex-runner`, with
deliberate differences for the 400 x 300 panel: speeds and acceleration are
retuned so reaction time matches the reference on the narrower field, the
ducking outer hitbox is 59 px wide where the reference uses 44, and the
timer always processes five logical frames per callback.

## License

See `LICENSE` and `NOTICE`. Mechanics and reference sprites are derived from
`arnellebalane/trex-runner`; the Chromium copyright and BSD-3-Clause terms are
preserved. The cake and party hat are original pixel art.
