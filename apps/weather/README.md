# Weather

Current weather and a three-day forecast from Open-Meteo.

## Settings

- City.
- Celsius or Fahrenheit.
- Refresh interval: 15 minutes, 30 minutes, one hour or three hours.
- City in the header: on or off.

## Behaviour

- Perinkpheral OS schedules the polls and enforces server cooldowns. OK queues a
  refresh, which waits for an active cooldown to expire. The application keeps no
  cooldown of its own; the configured interval does not change.
- Cached forecasts use the date of the forecast city and keep the last valid data
  after a network failure. Expired days are left blank.
- A failed cache write shows a storage error until a save succeeds.
