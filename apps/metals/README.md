# Bank of Russia metals

Latest published prices and a month of history for gold, silver, platinum and
palladium.

## Controls

- UP and DOWN switch metals.
- OK refreshes.

## Behaviour

- Background updates run every six hours.
- On HTTP 429 the application keeps the Retry-After cooldown of its raw request,
  HTTP dates included (normalized by Perinkpheral OS). Without a usable value the
  delay is 60 seconds.
- A failed restore of the month or the request state keeps the saved value.
  Downloads may be shown while the month is unreadable, but replace it only after a
  later load restores the storage.
