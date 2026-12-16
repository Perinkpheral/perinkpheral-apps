# AirTraffic

Airborne aircraft around a chosen place, from map.flights. Requires Perinkpheral OS
0.3.0 or later.

## Settings

- Place.
- Map width: 200, 400, 600 or 800 km. Default 800 km.
- Refresh interval: 1, 5 or 15 minutes. Default 5 minutes.

## Behaviour

- Map: aircraft around the place, the nearest with callsigns. Each marker is a
  plane turned to the direction the aircraft flies, where the provider gives a
  track; without one a ring marks its position.
- Aircraft whose position the provider marks as low accuracy (`posLowAcc`) are left
  off the map and the list: such positions gather at one point, several aircraft
  together, far from where the aircraft fly.
- OK, UP or DOWN opens the list, ordered by distance.
- OK on a row opens the flight.
- The device sends the place's coordinates to map.flights.

## Credits

- Flight data (c) [map.flights](https://map.flights/), [adsb.fi](https://adsb.fi/);
  personal, non-commercial use ([terms](https://map.flights/api-terms),
  [adsb.fi terms](https://github.com/adsbfi/opendata#terms)).
- Mictronics Aircraft Database, [ODC-BY 1.0](https://opendatacommons.org/licenses/by/1-0/).
- plane-alert-db (sdr-enthusiasts), [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
- Icon after Font Awesome Free "plane" (Fonticons, Inc.),
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
