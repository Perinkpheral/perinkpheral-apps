# AirTraffic

Airborne aircraft around a chosen place, from map.flights. Requires Perinkpheral OS
0.3.0 or later.

## Settings

- Place.
- Map width: 200, 400, 600 or 800 km. Default 800 km.
- Refresh interval: 1, 5 or 15 minutes. Default 1 minute.

## Behaviour

- Map: a house marks the place; every aircraft in view has a marker and the nearest
  have a callsign. Widths of 200 and 400 km show relief, rivers and lakes.
- OK, UP or DOWN opens the list, ordered by distance. A tilde marks an estimated
  position.
- OK on a row opens the flight: registration, route, altitude, ground speed, track,
  airline and aircraft model. A missing value is a dash.
- Every screen shows the last received state. A failed update changes nothing.
- The device sends the place's coordinates and a radius to map.flights, and airport
  and aircraft type codes for names. No GPS, identifier or API key.

## Credits

- Flight data (c) [map.flights](https://map.flights/), [adsb.fi](https://adsb.fi/);
  personal, non-commercial use ([terms](https://map.flights/api-terms),
  [adsb.fi terms](https://github.com/adsbfi/opendata#terms)).
- Mictronics Aircraft Database, [ODC-BY 1.0](https://opendatacommons.org/licenses/by/1-0/).
- plane-alert-db (sdr-enthusiasts), [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
- Icon after Font Awesome Free "plane" (Fonticons, Inc.),
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
