# Keenetic

Four screens for a Keenetic router (KeeneticOS 5.01): Traffic, System, Network and
Devices. English and Russian, with Departure Mono and Jersey.

## Settings

- **Router address**, **Username**, **Password**.
- **Refresh**: 1, 5 or 15 minutes.
- **WAN interface**: default `PPPoE0`.
- **WAN port and radios**: one to three interface names, the WAN carrier first, then
  radio interfaces. Defaults: `GigabitEthernet1`, `WifiMaster0`, `WifiMaster1`. A name
  is 1-31 ASCII letters, digits, underscores, hyphens or dots.

Choose the WAN and carrier of the router's selected route. PPPoE and IPoE are
supported; IPoE uses the batch gateway when the interface has no PPP peer.

## Controls

- Short UP/DOWN changes the screen, except on Devices, where it scrolls one device
  and stops at the ends.
- Held UP/DOWN switches screens from any screen, wrapping at the ends.
- OK refreshes.
- BACK follows Perinkpheral OS navigation.

## Screens

- **Traffic**: the router's `rxspeed` and `txspeed` in Mbit/s and occupied conntrack
  slots, with a chart of up to 30 observations.
- **System**: CPU, RAM, uptime in hours, the higher available radio temperature.
- **Network**: interface, Internet reachability, WAN address, gateway, DNS, WAN uptime
  in hours, speed, carrier. DNS stays available when the configured WAN is not the
  selected route.
- **Devices**: the first 32 active rows with an address, in router order, three
  two-line devices per screen. A missing name falls back to the hostname, then to
  Unknown / Без имени. A caption shows retained rows / active rows parsed.

Pending fields show Loading; completed missing fields show `-`.

The header reports login and the main batch: Access denied when the router refused the
name and password, No contact on any other login or batch failure, No Internet when the
batch succeeds but the Internet is down, Keenetic otherwise. A failed detail request
affects its own screen only, a forbidden one (403) included. A failed device refresh
shows No contact / Нет связи even with cached devices visible.

## Traffic chart

- A rate appears with the first successful answer. Reopening shows the cached rate and
  recent points while refreshing. A missing rate shows `-`.
- The history belongs to the configured router, username and WAN, and includes the
  15-minute background reads.
- Adjacent valid samples are joined with a common-scale fill; an isolated sample is a
  dot. Horizontal spacing is observation order.
- Failed or substantially late observations and restarts break the line. Foreground
  gaps use 2.5 times the selected interval; consecutive background reads at the
  15-minute cadence join.
- Page changes and repeated OK presses update the numbers without compressing the
  sample spacing.

## Network and sessions

- Login is the only raw request: GET/POST `/auth` through `http_send`. Reads use four
  manifest polls: the system/stat/Internet/DNS batch, the selected WAN,
  carrier/radios, and the hotspot list.
- Background refresh runs every 15 minutes. The router may expire its session after
  about five idle minutes, so the 5- and 15-minute choices can need a login on each
  refresh.
- After 401 the application logs in again, once per refresh. A read still refused after
  that login, or a login that did not finish, is No contact and is retried at the next
  refresh; an unfinished login's session is not kept.
- Only a refused login blocks. The first refusal gets one fresh challenge, as a
  challenge can go stale while the request waits; the second one shows Access denied,
  and so does a first one that comes with Retry-After.
- A blocked application tries the login again every 15 minutes or after a longer
  Retry-After, after a restart or an update, on OK and on a settings change: two attempts
  each time. Changing the screen or reopening asks nothing. Interrupted logins recover
  after a restart.
- An unconfigured application schedules no recurring refresh.
- Retry-After gates login and reads across OK, settings changes and new instances. The
  deadline is kept in uptime, so a clock change cannot waive it. Perinkpheral OS
  normalizes Retry-After seconds and HTTP dates; the login cooldown belongs to the
  application.
- Login request tags use the full SDK tag range, sixteen tags per generation. A
  settings change or a timed-out request starts a new generation; after 134217726 it
  wraps to zero. Late replies of older generations are ignored.
- HTTPS uses the SDK's certificate validation.

## Storage

- The cookie is stored only when it changes.
- Readings and history share a checkpoint: at the first reading, every 15 minutes of
  successful reads, and when leaving a screen with unsaved chart changes. Very long
  settings leave room for fewer history points; the newest are kept.
- Checkpoint write failures show no storage notice. Refused session saves are logged.
- Passwords, cookies and login bodies are never logged.

## Device list

- Hotspot columns share the SDK's 8192-byte list buffer. The application stops before
  a possibly partial last row, so names and addresses stay matched for complete
  fields.
- At most 32 rows are kept. The caption's total may exceed 32 and may still be lower
  than the router's full count.
- Arbitrarily sparse columns cannot be joined safely; complete columns, as captured
  in the fixtures, are the supported shape.
- Names keep up to 63 UTF-8 bytes before fitting to the width.

[Offline tests and fixtures](../../tests/keenetic/README.md).
