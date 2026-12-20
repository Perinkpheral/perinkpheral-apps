<img src="https://raw.githubusercontent.com/Perinkpheral/perinkpheral-os/main/assets/mark/mark-on-paper-512.png" width="96" alt="The perINKpheral mark">

# perINKpheral applications

Official applications and the static catalog for [perINKpheral](https://perinkpheral.dev).
A device installs applications from `catalog/` through its web page.

[Installing applications](https://perinkpheral.dev/setup#apps) -
[Developer documentation](https://perinkpheral.dev/sdk) -
[Catalog files](https://github.com/Perinkpheral/perinkpheral-apps/tree/main/catalog)

Application guide (PDF):
[English](https://github.com/Perinkpheral/perinkpheral-os/releases/latest/download/perinkpheral-app-guide.pdf),
[Russian](https://github.com/Perinkpheral/perinkpheral-os/releases/latest/download/perinkpheral-app-guide.ru.pdf).

## Applications

| Application | Description |
|---|---|
| [`air`](apps/air/) | Harmful particles, UV and the strongest irritants |
| [`airtraffic`](apps/airtraffic/) | Nearby aircraft on a map with flight callsigns |
| [`calendar`](apps/calendar/) | Calendar events |
| [`clock`](apps/clock/) | Large clock with the date |
| [`trex-runner`](apps/trex-runner/) | Endless runner for the E-Ink panel |
| [`donut`](apps/donut/) | The famous spinning torus |
| [`earthquakes`](apps/earthquakes/) | Recent earthquakes worldwide, with optional nearby notices |
| [`ha`](apps/ha/) | Home Assistant dashboard |
| [`iss`](apps/iss/) | International Space Station over a world map |
| [`keenetic`](apps/keenetic/) | Router traffic, system, network and devices |
| [`kit`](apps/kit/) | Interface elements for app developers |
| [`life`](apps/life/) | Conway's Game of Life |
| [`metals`](apps/metals/) | Bank of Russia prices of precious metals |
| [`pomodoro`](apps/pomodoro/) | Work and breaks in turns |
| [`rates`](apps/rates/) | Exchange rates of the Bank of Russia |
| [`space-launch`](apps/space-launch/) | Space launches, upcoming and past |
| [`stocks`](apps/stocks/) | Stock prices |
| [`stopwatch`](apps/stopwatch/) | Stopwatch |
| [`sun`](apps/sun/) | Sunrise, sunset and the moon's phase |
| [`timer`](apps/timer/) | Countdown |
| [`weather`](apps/weather/) | Weather now and for three days |

## Build

Requirements: Java 21 or later, wasi-sdk, a C compiler, Make, and a
`../perinkpheral-os` checkout beside this one. `PERINKPHERAL` selects another
checkout.

```sh
export WASI_SDK_PATH=/path/to/wasi-sdk
./build.sh
../perinkpheral-os/tools/perinkpheral app-check apps
../perinkpheral-os/tools/perinkpheral sim-test tests
```

- `build.sh` rebuilds `catalog/` from `apps/` and copies the glyph packs.
- `app-check` runs the capability checks and each application's own tests.
- `sim-test` runs the simulator scenarios against reviewed pictures.

CI builds and tests every push and checks that the committed catalog matches the
build byte for byte. Each successful push to `main` releases a catalog archive.

## Repository

- `apps/` - application sources, one folder each.
- `catalog/` - built packages and `catalog.json`, committed; devices install from it.
- [tests/](tests/README.md) - simulator scenarios, network fixtures, reference
  pictures. Native tests of an application are in `apps/<name>/test/`.
- `glyphs/` - glyph packs copied into the catalog.

## Application authors

- The catalog URL is
  `https://raw.githubusercontent.com/Perinkpheral/perinkpheral-apps/HEAD/catalog`.
- Every application has a simulator scenario in `tests/`.
- Source layout, checks and catalog delivery: [CONTRIBUTING.md](CONTRIBUTING.md).
- Original briefs of shipped applications: [design archive](docs/archive/app-briefs/README.md).

## Related repositories

- [perinkpheral-os](https://github.com/Perinkpheral/perinkpheral-os) - firmware, SDK and tools.
- [perinkpheral-clion-plugin](https://github.com/Perinkpheral/perinkpheral-clion-plugin) - CLion plugin.
- [perinkpheral-hacs](https://github.com/Perinkpheral/perinkpheral-hacs) - Home Assistant
  integration for [HA Companion](apps/ha/README.md).
- [perinkpheral-dev-portal](https://github.com/Perinkpheral/perinkpheral-dev-portal) - site
  and installation guide.

## License

[MIT](LICENSE).
