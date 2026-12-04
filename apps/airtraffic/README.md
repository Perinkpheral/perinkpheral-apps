# AirTraffic

AirTraffic shows airborne aircraft around a city you choose. Perinkpheral OS
0.3.0 or later draws the map. At widths of 200 and 400 km it shows relief, rivers
and lakes. At 600 and 800 km it shows land, sea and coastlines. In settings, pick
the city, a map width (200, 400, 600 or 800 km) and a refresh interval
(1, 5 or 15 minutes). The defaults are 800 km and one minute.

## Using the frame

- **Map.** A house marks the selected city. All aircraft in the visible
  rectangle have a marker. Five flights per page are highlighted. Aircraft
  within 18 pixels of a marker share it. Under one crosshair the frame shows
  up to two callsigns and the number of remaining flights for a larger group.
- **List.** Press OK, Up or Down on the map to open the list, ordered by distance
  from the city. Each row shows the callsign, route and distance. A tilde
  marks an estimated position on the map and an estimated distance in the
  list. A flight with coordinates and no reported distance still appears,
  with its distance left blank. Airport codes appear until city names are
  available. A question mark means one endpoint is unknown.
- **Flight details.** Select a row and press OK for the registration, route,
  altitude (m), ground speed (km/h), track (degrees clockwise from north),
  airline ICAO code and aircraft model. Missing measurements appear as a dash.
  If the flight leaves the map or updates stop, the card keeps its last sample
  and shows its status in the header. Back returns to the selected row, then
  to the map page containing that flight.

## Data and privacy

The firmware's city picker sends the typed city name from the browser to
Photon (Komoot). The frame sends the **selected city's coordinates** and a
search radius directly to map.flights over HTTPS. Airport lookups include an
airport code and the selected language. Model lookups include the aircraft
type code. The services see the IP address of their respective caller.
AirTraffic uses no GPS, device identifier, analytics or API key.
[Photon](https://photon.komoot.io/) · [map.flights privacy](https://map.flights/privacy)

The search radius covers the corners of the map. The provider returns up to
500 aircraft, nearest first. The frame keeps airborne aircraft in the visible
rectangle. It drops positions whose last real observation was more than one
hour old when the source produced the reply (`ageS > 3600`), including
estimated positions. If the source omits `ageS`, the frame uses the position.
Malformed rows are skipped. If every returned row is malformed, the frame
keeps its previous map. A valid empty list or a list containing only filtered
aircraft clears the markers. An interrupted or malformed document leaves the
last complete map on screen. The map, list and card show the last received
state without network, age or partial-list notices.

Complete samples update the map in memory, on and off the screen. The newest
changed snapshot is saved once when the instance terminates. Off the screen,
names are requested only for a list that was left open.
An unreadable store is checked again before saving; it is never overwritten
while unreadable. A failed save is logged, and reopening restores the last
complete snapshot. Two alternating files protect that snapshot during a write.
Opening the application requests a sample at once. Each sample keeps the details of
24 aircraft around the list position in memory, so a card opens complete.
The credit line stands below the map on a 16 px paper strip.
Airport and model names are cached on the frame. Changing the city or scale
starts a new view. A successful empty response clears the markers.
The firmware handles rate limiting and Retry-After.

## Data terms

Anonymous access has per-IP limits and no availability guarantee.
The provider offers commercial use on a paid tariff. The anonymous feed
includes adsb.fi data for personal, non-commercial use. The provider requires
attribution wherever data is displayed. AirTraffic currently uses a shortened
credit on the list and flight card. The map has no credit. The short on-device
credit and these links do not satisfy the full display requirement.
[API specification](https://map.flights/api/v1/openapi.json) ·
[map.flights terms](https://map.flights/api-terms) ·
[adsb.fi terms](https://github.com/adsbfi/opendata#terms)

Flight data (c) map.flights, adsb.fi; attribution required.
[map.flights](https://map.flights/) · [adsb.fi](https://adsb.fi/)

Contains information from Mictronics Aircraft Database, which is made available
under the ODC Attribution License (ODC-BY 1.0).
[ODC-BY 1.0](https://opendatacommons.org/licenses/by/1-0/)

Contains information from plane-alert-db (sdr-enthusiasts), which is made
available under the Open Database License (ODbL 1.0).
[ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/)

The application icon is drawn after the Font Awesome Free icon "plane"
(Fonticons, Inc., CC BY 4.0) on the 11-cell grid of the device's icons.
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
