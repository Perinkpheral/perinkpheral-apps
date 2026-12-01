# Exchange rates

Bank of Russia exchange rates and history for up to eight currencies.

## Controls

- UP and DOWN switch currencies.
- OK turns rotation on or off.

## Settings

- Refresh: the update interval.
- Rotation: the interval between currencies.

## Behaviour

- On HTTP 429 the application keeps the Retry-After cooldown of the history request,
  HTTP dates included (normalized by Perinkpheral OS). Without a usable value, and
  after any other completion, the retry delay per currency is 60 seconds.
- A failed state restore keeps the saved quotes, preferences and request deadlines
  until a later load reads them.
- A failed history read skips the update; only an absent file starts empty.
- A failed size query never permits overwriting or extending the history file.
