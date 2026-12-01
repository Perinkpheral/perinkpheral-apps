# HA Companion

A Home Assistant dashboard for perINKpheral. The
[Home Assistant integration](https://github.com/Perinkpheral/perinkpheral-hacs)
chooses the layout and entities; this application draws their values.

## Setup

1. Install **HA Companion** from the catalog on the device page.
2. Install the perINKpheral integration through HACS and restart Home Assistant.
3. In Home Assistant open **Settings - Devices & services - Add integration -
   perINKpheral**. Enter the display address and the Home Assistant address as the
   display reaches it, for example `http://homeassistant.local:8123`, without a
   dashboard path, query or fragment.
4. Add up to four screens in the integration options; choose each screen's layout and
   entities.
5. Open HA Companion on the display.

- The integration writes the server address and its own pairing secret into the
  application. Both fields are hidden on the device page. No long-lived Home
  Assistant token or template sensor is needed.
- The only visible setting is the refresh interval.

## Controls

- Held UP or DOWN switches screens, wrapping at the ends. Outside lists, short UP and
  DOWN switch screens too.
- In a list, short presses scroll and stop at the ends. With one screen, held presses
  scroll as well.
- OK requests a refresh when no server cooldown is active.
- Returning from another scene keeps the selected screen. Opening from the menu or a
  restart uses the screen of the cached picture.
- The previous picture stays until the reply arrives.

## Refresh

- Perinkpheral OS schedules refreshes, with a five-minute minimum while power saving
  is active, and enforces server cooldowns without changing the refresh setting.
- Button-driven raw requests have a service-wide cooldown of the application's own,
  fed by refusals of either request type.

## Screen format

- The integration serves one rendered screen at
  `/api/perinkpheral/screen?page=<n>`, 1-based. An absent page means screen 1; a page
  past the end returns the last screen.
- The application sends the pairing secret as `Authorization: Bearer <secret>`.
- The first line is `page|<n>|<count>`: the actual page and a count from 1 to 4.
  A response without this line is one screen.
- Each further line is a place on the screen, its parts separated by `|`:

```text
hero|21°|cloudy
detail|54|%|drop
detail|1013|hPa|gauge
column|Room|thermometer|22.5°
column|Fridge|thermometer|4°
column|CO2|co2|650
```

| Place | Parts | Meaning |
|---|---|---|
| `page` | page, count | selected screen and number of screens |
| `hero` | value, picture | the main value; up to two UTF-8 bytes before an optional degree sign use the larger hero font |
| `detail` | value, unit, picture | up to two, beside the hero |
| `column` | name, picture, value | up to four, below the rule |

## Layouts

The default layout uses the places above. Other layouts start with `layout|<name>`
and use `item|name|picture|value` lines:

| Layout | Shows |
|---|---|
| `tiles` | up to four items: one fills the screen, two take halves, three or four take quarters |
| `single` | the first item, as large as it fits |
| `list` | up to twelve rows; short UP and DOWN scroll; held presses switch screens, or scroll with one screen |

```text
layout|tiles
item|Living room|thermometer|22.5°
item|CO2|co2|650
item|Input|plug|5V
item|Network|network|100
```

Pictures: weather states (`sunny`, `cloudy`, `rainy`, `snowy`, `lightning`,
`partlycloudy`, `clear-night`) and `drop`, `co2`, `gauge`, `thermometer`, `battery`,
`bulb`, `door`, `home`, `moon`, `plug`, `bolt`, `chip`, `network`, `umbrella`,
`wind`, `bell`, `clock`, `check`, `warning`, `info`, `play`. A picture may be empty
(`item|Door||Closed`).

## Rules

- Text is UTF-8; character coverage depends on the selected font and installed glyph
  packs.
- A response fits in 512 UTF-8 bytes. The integration removes whole trailing lines to
  fit; values are never cut.
- A response has at least one drawable element of the selected layout. Well-formed
  content outside the layout or beyond its limits is ignored.
- A list needs at least one row within twelve with a nonempty name or value. The
  single layout uses only the first item.
- An oversized, malformed or undrawable response is refused, and the last valid screen
  stays.
- Without a cached screen, a request failure shows the standard reason; an unusable
  successful response shows "No screen".
- A failed state restore shows "Storage error." and leaves saved screens, request
  identities, status and cooldowns untouched until a later load reads the store. A
  pending failed save also shows "Storage error."
