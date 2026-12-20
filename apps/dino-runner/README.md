# Dino Runner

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
The running score line uses the format `HI 00420  00137`: high score first,
then the current score.

## E-Ink behaviour

Game logic uses fixed-point Q16 values and a 16.667 ms logical frame. Drawing
is requested every 250 ms, with at most 12 logical frames caught up per timer
so a slow panel produces slow motion rather than an unbounded catch-up burst.
Running frames use non-blinking redraws, with a clean refresh every ten
seconds. Pause, records, and other state changes request clean refreshes.
The high-score accent stays long enough for the documented 2-3 second clean
panel refresh.

Running and paused screens are preserved through stack unload/focus through
the application session. Persistent records are saved when they change and
again during blur/termination. If saved records cannot be restored, the app
shows a storage error in the table and does not overwrite the unreadable
saved value; a later load retries the restore. Failed writes remain retryable.

## September 2 cake

On September 2, a cake appears during a run. Collecting it gives the dinosaur
a party hat. The hidden `debug_cake` setting makes the cake appear immediately
for testing; it does not require the date.

## Hidden debug settings

- `seed`: a numeric seed for repeatable obstacle generation.
- `debug_score`: start at a numeric score, clamped to 0-99999.
- `debug_cake`: show the cake immediately.
- `debug_win`: start ten points before victory.

These settings are hidden in the application settings UI and are intended for
tests and demonstrations.

## Tests

From the repository root:

```sh
../perinkpheral-os/tools/perinkpheral app-check apps --app dino-runner
../perinkpheral-os/tools/perinkpheral sim-test tests/dino-runner --jobs 1
```

The native tests cover mechanics, hitboxes, seeded generation, scoring,
records, controls, sessions, dates, refresh requests, and debug settings. The
simulator scenarios cover the basic lifecycle, a deterministic 500-point run,
the cake/party hat, and victory/records. See `REVIEW.md` for the review rounds
and known qualification limits.

## License

See `LICENSE` and `NOTICE`. Mechanics and reference sprites are derived from
`arnellebalane/trex-runner`; the Chromium copyright and BSD-3-Clause terms are
preserved. The cake and party hat are original pixel art.
