# Exchange rates tests

Run these commands from the application repository root with the sibling
firmware SDK and WASI toolchain configured.

```sh
../perinkpheral-os/tools/perinkpheral app-check apps --app rates
../perinkpheral-os/tools/perinkpheral sim-test apps/rates/test/simulator
```

The native checks exercise the CSV contract, pair direction, precision, old
settings, list edits during delivery, interrupted reads, cache writes, HTTP
cooldowns, navigation and rotation. On a device without a valid clock, the
latest observation supplies the end date for the history request.

The simulator runs the built WebAssembly module. The six-pair scenario uses a
fixed clock and CSV responses captured from Frankfurter for 3 November through
2 December 2026 with the ECB and MNB provider filter. The request URLs and exact
response bodies are in [mocks.json](mocks.json). Additional scenarios cover
both languages and both fonts. The PNGs beside each scenario are the expected
400 × 300 simulator frames.

The repository's CI also runs the `tests/rates*` scenarios. They cover a fresh
installation with default settings, old single-code settings, all eight screens,
an unsupported pair, a failed request and full storage. The storage frames
show the warning alongside the received quote in both languages and fonts.

For an intentional rendering change, add `--update` to the simulator command,
inspect the PNGs, then repeat the command without that flag to compare frames.
