# World clock

The application displays the four places chosen on the device page, in the order of
their settings. A place left unset takes no row. With nothing chosen the standard
not-configured notice is drawn.

## Time zones

A place is a name and the two numbers the page fills when it is chosen from the search.
For each chosen place the application asks
[timeapi.io](https://timeapi.io/api/TimeZone/coordinate?latitude=51.5074&longitude=-0.1278)
for the zone at those numbers: the standard offset, whether it saves daylight, the saving
offset and the next two changes. The changes become a recurring rule, read in the local
time before each change as tzdata writes them: a weekday of a month (first to fourth, or
the month's last) at a minute of the day. The rule is kept under `zone1` to `zone4`
together with the numbers it was asked for, so a place moved elsewhere asks again.

The polls are manual and run only for a place without a rule for where it is: when the
settings are saved, when the application is installed or updated, and when it takes the
screen. Afterwards no request is made; the time comes from the kept rule. A row whose
place has no rule yet shows `?`.

## Layout and timing

The surface is 400 x 260 below the status bar. Margins and the grid gap are 16 px;
capital-to-capital gaps are 12 px. One place uses the Huge font, two use Display
in stacked rows, and three or four use Large in a two-column grid. The third of
three places is centered on the lower row. Digits are tabular. Labels are Text;
weekdays are Medium for one place and Small otherwise. Each group is centered by
its measured capital height. Names fit to the available width.

The time uses 24-hour `HH:MM`, as Clock does. One-shot timers align to UTC minute
boundaries and are restored on focus and the `time_changed` intent.

## Settings

Four `place` settings, `city1` to `city4`, each naming the hidden numbers `lat1`/`lon1`
to `lat4`/`lon4`. Twelve settings need firmware 0.2.3.
