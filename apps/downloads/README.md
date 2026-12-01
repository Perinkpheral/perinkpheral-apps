# Download Manager

The torrents of a client on the home network: a list with progress and state, a card per
torrent with speeds, size and time left, Pause and Resume on OK, and notices when a torrent
is downloaded or fails. English and Russian; the title is not translated.

The package uses ABI 3 and requires Perinkpheral OS 0.2.0.

## Clients

The user gives only the address as the browser opens the client, a login and a password.
The application finds the client itself:

| Client | Interface | Authentication |
|---|---|---|
| qBittorrent 4.x and 5.x | Web API v2 (`pause`/`resume` or `stop`/`start`) | login form, session cookie |
| Transmission, and Vuze/BiglyBT through their Transmission-compatible remote | RPC | HTTP Basic, `X-Transmission-Session-Id` |
| Deluge | Web UI JSON-RPC | password, session cookie |

A path the browser shows after the client's root (`/transmission/web/`, `/web/index.html`)
is tried with and without that suffix, so a client behind a reverse proxy under a prefix is
found too. Cookies and session tokens are kept by the application and never shown.

## Screens and notices

- List: up to 20 torrents in display order, each with name, state or time left and percent.
- Card: name, percent, download and upload speed, progress bar, size, time left or state;
  the time left is shortened when it does not fit beside the size.
- Notices: Downloaded and Error, each switched on or off in the settings.
- Status screens: no network, client offline, wrong login, no client at this address, no
  downloads.

## Settings

Address, Login, Password, Refresh (1, 5 or 15 minutes), Show download notification, Show
error notification.

## Storage

The torrent snapshot and the notice queue are kept in alternate files with a checksum, so a
failed write keeps the last complete copy. Settings and the connection state use the store.

## Tests

`test/` holds the logic and protocol checks run by `app-check`; `tests/downloads-*` are the
simulator scenarios in both languages and both fonts; `tests/fixtures/downloads` holds the
recorded answers of the three clients.
