# ISS

The International Space Station's current position and up to 90 minutes of observed
track over a world map.

## Settings

- Refresh interval: 1, 5 or 15 minutes. Default 1 minute.

## Updates

- The poll interval follows the Refresh interval setting, with a five-minute floor while
  power saving is active, and subject to server cooldowns.
- OK requests an update; Perinkpheral OS queues it until a server cooldown expires.

## Screen

- A 400x200 equirectangular map drawn by Perinkpheral OS's map service: stippled land
  with an ink coastline, paper sea; with dithering off, the coastline only. Day and
  night are not shown.
- Below the map: altitude on the left in whole metres (converted from the API's
  kilometres), speed on the right in km/h, 64 pixels apart.
- Coordinates in two small inverted badges, rounded to tenths of a degree with at
  least two integer digits (`04.2°`). They stand 12 pixels below the map's top and
  8 pixels from the outer edge: on the left for western longitudes, on the right for
  eastern longitudes and the prime meridian. Their size is fixed for the selected font
  and language, hemisphere labels included (`N`, `S`, `E`, `W`; `С.Ш`, `Ю.Ш`, `В.Д`,
  `З.Д`).
- A crosshair with dashed axes marks the position.
- The track is sampled every five minutes and drawn with four-pixel dashes and gaps.
  It breaks at the date line and over gaps longer than ten minutes; old points expire
  by age.

## State

- The visible position follows each good fix and survives temporary unloads in the
  session.
- While loaded, readings and track are saved every five minutes or when the request
  status changes. Termination saves the remaining changes, background replies
  included. Blur also saves to the store if session storage fails.
- A failed read of saved state blocks these writes until a later load restores the
  state or finds it absent or incompatible.
- Saved version 1 readings are migrated from kilometres to metres and keep their
  track.
