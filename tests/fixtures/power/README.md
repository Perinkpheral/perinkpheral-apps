# Power price responses

`2026-11-29-30-de-lu.json` is the unmodified response fetched once on 2026-11-29
from <https://api.energy-charts.info/price?bzn=DE-LU&start=2026-11-29&end=2026-11-30>.
It contains 192 quarter-hour intervals for two Berlin local dates. Its
`license_info` attributes CC BY 4.0 data to Bundesnetzagentur / SMARD.de.

- `today-only.json` keeps the first 96 intervals of that response. It represents
  an evening before tomorrow's data is published and exercises shortened averages.
- `negative.json` changes local hours 11:00 through 14:45 of that response to
  synthetic negative prices, from -75 to -105 EUR/MWh in steps of -2.
- `autumn.json` is synthetic: 100 quarter-hours on 2026-10-25 and 96 on the next
  Berlin date, including both occurrences of 02:00.
- `spring.json` is synthetic: 92 quarter-hours on 2026-03-29 and 96 on the next
  Berlin date, skipping the nonexistent 02:00 hour.

The synthetic clock-change prices use the accepted prototype's hourly values.
They are offline test data, not historical market observations.
