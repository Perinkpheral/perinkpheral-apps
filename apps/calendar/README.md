# Calendar

Upcoming events from up to four iCalendar (ICS) subscriptions. The device downloads
each feed directly from its provider. Reminders appear over other applications.

## Setup

Paste the calendar's ICS subscription or publishing address into **Calendar 1** on the
device page (Installed apps, Calendar settings). **Calendar 2**, **Calendar 3** and
**Calendar 4** take more subscriptions; unused fields stay empty.

| Provider | Where the address is |
|---|---|
| Google Calendar | Settings, the calendar, "Secret address in iCal format" |
| iCloud | share the calendar as a public calendar, copy its link |
| Outlook | Settings, Calendar, Shared calendars, Publish a calendar, the ICS link |
| Nextcloud and others | the calendar's subscription or export link |

- The device page converts `webcal://` and `webcals://` to `https://`.
- A private subscription address is a secret: anyone with it can read the feed.

## Settings

- **Refresh**: the download interval.
- **Reminder**: how long before a timed event the notice appears; Off disables
  reminders. All-day events have no reminders.

## On the device

- The list shows the next two weeks: one event per line, name and time.
- Times: "15:00" today, "Tmrw 09:30", "Sat 12:00", "21 Nov" beyond a week, "Now"
  during an event.
- UP and DOWN select an event. OK opens its details; BACK returns to the list.
- With several sources, a caption at the bottom names the event's calendar
  (`X-WR-CALNAME`, or Calendar 1-4 when unnamed).
- A long OK refreshes all feeds.
- A reminder shows the event's time and name. OK or BACK dismisses it and restores
  the previous screen.
- A reminder is delivered at most once. Accepted limitation: a refused queue together
  with both receipt stores refusing the rollback through termination can lose a
  reminder.

## Supported ICS

- Timed and all-day events; UTC, floating times and time zones defined in the feed,
  daylight-saving rules included.
- Recurrence: `FREQ` (daily, weekly, monthly, yearly), `INTERVAL`, `COUNT`, `UNTIL`,
  `BYDAY` with ordinal weekdays (second Tuesday), a single `BYMONTHDAY`, exclusions,
  moved and cancelled occurrences.
- Not implemented: `BYMONTH`, `BYWEEKNO`, `BYYEARDAY`, `BYHOUR`, `BYMINUTE`,
  `BYSECOND`, `WKST`, `BYSETPOS`. Most are ignored; `BYSETPOS` disables non-ordinal
  `BYDAY` expansion in monthly and yearly rules.
- Responses are parsed as they arrive.
- Floating times use Perinkpheral OS's recurring POSIX rules, without historical
  time-zone data. Conversions accept 1970-01-01 00:00:00 to 2100-01-01 00:00:00 UTC;
  on failure, earlier floating dates included, the current UTC offset is used.

## Limits

- Six embedded time zones, 24 relevant exclusions per event, 32 occurrence overrides.
- 200 bytes per unfolded line, 127 bytes per title; longer ones are truncated.
- Expansion: 40,000 daily or weekly periods, 4,000 monthly or yearly. `COUNT` is
  clamped to 280,000, `INTERVAL` to 3,660,000; expansion stops at year 9999.
- Invalid dates, times and selectors are ignored, as are durations beyond signed
  32-bit seconds.
- Each source keeps its 24 nearest events; the merged list shows the nearest 24.
- Events with the same UID and start appear once, from the first source in setting
  order, which also gives the title and caption. Reminder suppression uses the
  furthest reminder watermark of the duplicates.
- Calendar names: 127 UTF-8 bytes, truncated between characters.

## Text

Text uses the selected font and the installed glyph packs. Without a pack, letters
follow Perinkpheral OS's spelling rules; install the Cyrillic or Greek pack for those
scripts.

## Storage failures

If the saved event cache cannot be read, Calendar shows Storage error and keeps every
source on disk. Snapshots and reminders wait for a successful restore.

## Tests

`test/test_ics.c` tests the parser on the computer.
