# World clock

The application displays the four places chosen on the device page, in the order of
their settings. A place left unset takes no row. Names are English and match without
regard to case. Unknown names retain their row and show `?`. With nothing chosen the
standard not-configured notice is drawn.

## Zone data

The 117-city table and rule computation are pure C. The source is
[IANA tzdata 2026f](https://data.iana.org/time-zones/releases/tzdata2026f.tar.gz),
published October 27, 2026: `europe`, `northamerica`, `southamerica`, `africa`,
`asia` and `australasia`. City spellings are maintained in `zones.c`.
`test/zones.c` transcribes transition dates, UTC instants and offsets from those
published Rule and Zone lines, including the 2026 Canadian and Moroccan changes.

These are current rules from 2026 onward, not a historical time-zone database.
Future zone rule changes require an application update. The device's own zone
and date still come from Perinkpheral OS.

## Layout and timing

The surface is 400 x 260 below the status bar. Margins and the grid gap are 16 px;
capital-to-capital gaps are 12 px. One place uses the Huge font, two use Display
in stacked rows, and three or four use Large in a two-column grid. The third of
three places is centered on the lower row. Digits are tabular. Labels are Text;
weekdays are Medium for one place and Small otherwise. Each group is centered by
its measured capital height. Names fit to the available width.

The time uses 24-hour `HH:MM`, as Clock does. One-shot timers align to UTC minute
boundaries and are restored on focus and the `time_changed` intent. No network
polls or persistent application writes are required.

## Settings

Cities is a list setting: items are printable ASCII, so names are typed in English.
The list has no item-count constraint; the application takes at most four items and
handles an empty list.
