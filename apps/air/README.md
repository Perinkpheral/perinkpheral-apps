# Air quality

Air quality from Open-Meteo and CAMS: European or US AQI, particles, UV and the three
strongest available irritants.

## Settings

- City; optionally shown in the header.
- Index scale: European or US.
- Refresh interval: 15 minutes, 30 minutes or one hour.

## Behaviour

- Perinkpheral OS schedules the polls and enforces server cooldowns. OK queues a
  refresh, which waits for an active cooldown to expire. Cooldowns need no storage or
  session state and do not change the refresh setting.
- A changed index scale uses the cached data.
- Missing optional pollen readings leave the other readings in place.
- The last valid readings stay on screen after a network failure.
- A failed cache write shows a storage error until a save succeeds.
