# EU Power Price

Hourly day-ahead prices from [Energy-Charts](https://api.energy-charts.info/), in
EUR/kWh. The screen shows the current hour, the averages starting at that hour
over three and six available hours, and today's local hours. Prices exclude
retailer charges, taxes and grid fees.

The English-only package uses ABI 3 and requires Perinkpheral OS 0.2.0. The euro
sign is U+20AC; its appearance follows the installed firmware's fonts.

## Data and storage

One raw GET requests `price?bzn=<code>&start=<today>&end=<tomorrow>`, using the
device's local calendar dates. The SDK's streaming `json_pick` reads
`unix_seconds[*]` and `price[*]` into an application-owned 8192-byte list buffer.
It validates the complete document, equal array lengths, regular 15-minute or
hourly timestamps, and bounded numeric prices before replacing the cache.
Manifest picks would also fit the current 8 KiB host list buffer; the raw path
makes its capacity explicit and needs no newer host limits or calls.

The `prices` KV record retains up to 200 original intervals with hundredths of
EUR/MWh precision. Local midnight boundaries are converted separately, so the
chart has 23, 24 or 25 bars. The repeated autumn hour has separate bars and the
correct one is filled. Complete intervals in each hour are averaged before
rounding EUR/MWh / 1000 to two decimal places in EUR/kWh, half away from zero.
Negative values that round to zero retain their minus sign.

The `pace` record saves a server's delay across unloads and restarts.
The two records and the maximum-length Zone setting use 1088 bytes including
64-byte key overhead and 32-byte value rounding, within the original 2 KiB store.
Unchanged records are not written. Failed reads preserve durable data; failed
writes show the standard storage error and remain retryable.

## Timing and zones

A foreground timer aligns to the next local hour and redraws. When to ask is
Perinkpheral OS's: the manifest declares one hourly refresh poll, asked also at
once after the settings are saved, on reconnection and after a failure. When it is
due the application fetches only missing prices: the current day, and tomorrow from
13:00 CET until it arrives. With published data this normally needs one request a
day after the initial fetch. The application keeps no pace, alarm or retry of its
own. A positive Retry-After, or a minute for HTTP 429 without one, holds a due
refresh back; uptime protects it against clock corrections, and a wall-clock
deadline carries it across restarts. Prices not fetched yet show "Loading".

The eight choices were confirmed with live responses on 2026-11-29: Germany
(DE-LU), Austria (AT), Netherlands (NL), Belgium (BE), France (FR), Denmark West
(DK1), Sweden Stockholm (SE3), and Finland (FI). Each returned 192 intervals.
Initial probes were four seconds apart; DK1 and SE3 returned HTTP 429 and
succeeded after a longer cooldown, with the final probes twenty seconds apart.

Energy-Charts supplies `license_info` in every captured response. The DE-LU
fixture is CC BY 4.0 from Bundesnetzagentur / SMARD.de, distributed through
Energy-Charts. Other zones can have different terms; see the API's zone-specific
license information. This application is intended for a private desk device.

## Checks

`test/prices.c` contains hand-calculated hourly and 3h/6h averages, local-day
splits for both clock changes, cross-midnight averages, restart persistence,
raw-stream failure/recovery, publication and cooldown checks, and malformed
streams.

Simulator fixtures and their provenance are in `tests/fixtures/power/`.

## Picture

`pictures/bill.txt` is drawn after the Material Symbols icon "energy_program_time_used"
(Google, Apache License 2.0) on the 44-cell grid of the device's icons.
