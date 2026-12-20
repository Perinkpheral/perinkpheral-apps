# Dino Runner review

## Round 1 - reference mechanics and deterministic logic

Reviewed `dino_logic.c` against `arnellebalane/trex-runner`, including the
jump/update code, obstacle definitions, collision boxes, gap calculation,
score conversion, and sprite sheet.

Findings and fixes:

- The reference ends a jump at its absolute maximum-height Y coordinate, not
  at the minimum-height threshold. With ground Y=93, the equivalent relative
  threshold is -63 pixels. The implementation now uses that separate value;
  the regression test checks the lowest jump position.
- Obstacle spawn X uses the base type width, while a grouped obstacle's gap
  uses its full grouped width. Gap rounding uses the combined reference
  expression, including the 0.6 coefficient and 1.5 maximum multiplier.
- Seeded generation, pterodactyl speed/height selection, original collision
  boxes, distance scoring, acceleration, and the 99999 limit have deterministic
  native coverage.
- The reference license contains three clauses. `NOTICE`, `LICENSE`, and the
  source attribution therefore identify BSD-3-Clause and preserve both
  Chromium copyright notices.

The jump regression was checked against the old threshold and failed before
the correction; the corrected logic tests pass.

## Round 2 - lifecycle, records, and E-Ink refresh

Reviewed the host screen contract, window-manager redraw policy, simulator
button settling, and the actual scenario frames.

Findings and fixes:

- An automatic 750 ms Game Over-to-records transition and a 1500 ms accent
  timeout could change state while the simulator or panel was settling. Game
  Over and victory now wait for input. DOWN opens records and DOWN on the
  accent shows the table. The accent timeout is five seconds, longer than the
  documented clean-refresh interval.
- Native tests cover the no-automatic-Game Over transition, explicit table
  navigation, and the accent timeout boundary. The records regression was also
  checked against the old timer behavior and failed before the fix.
- Running redraws use `HOST_REDRAW_NO_BLINK`, with `HOST_REDRAW_CLEAN` every
  ten seconds. Pause, records, and non-running focus use clean refreshes.
  Session restoration preserves the current screen instead of silently
  pausing it.
- The basic, long-run, cake, and victory simulator scenarios were reviewed as
  PNGs. The final run passed all 4 scenarios and 16 pictures without
  `--update`.

## Verification and limits

- `app-check apps --app dino-runner`: 1 application, 7 checks, 0 failed.
- `app-check apps`: 26 applications, 314 checks, 0 failed.
- `sim-test tests/dino-runner --jobs 1`: 4 scenarios, 16 pictures, 0 failed.
- `sim-test tests --jobs 1`: 350 scenarios, 1009 pictures, 0 failed.
- The generic clock check notes that no `clock_probes` are declared. This UI
  intentionally shows record dates rather than local `HH:MM`; native tests
  cover date formatting and persistence instead.
- Simulator pictures and native tests do not qualify real panel timing,
  ghosting, battery use, or physical button behavior. Those require on-device
  qualification. No network, telemetry, or sound paths are included.
