# AirTraffic

AirTraffic shows airborne aircraft around a city you choose. In settings, pick
the city, a map width (200, 400, 600 or 800 km) and a refresh interval
(30 seconds, 1, 5 or 15 minutes). The defaults are 800 km and one minute.

## Using the frame

- **Map.** A house marks the selected city. All aircraft in the visible
  rectangle have a marker. Five flights per page are highlighted. Aircraft
  within 18 pixels of a marker share it. Under one crosshair the frame shows
  up to two callsigns, followed by `N more` for a larger group.
- **List.** Press Up or Down on the map to open the list, ordered by distance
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
500 aircraft, nearest first. The frame filters them to the visible rectangle.
Two alternating local snapshots preserve the last complete map if a refresh
fails. Airport and model names are cached on the frame. Changing the city or
scale starts a new view. A successful empty response clears the markers.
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

## Offline map

The packaged lake layer uses public-domain Natural Earth 1:50m lakes
from [release v5.1.2](https://github.com/nvkelso/natural-earth-vector/tree/v5.1.2/geojson).
To rebuild it, install Shapely 2.1.2 and run
`python3 assets/make_water.py ne_50m_lakes.geojson`
from this directory using the lake data from the release.
