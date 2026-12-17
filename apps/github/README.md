# GitHub

The owner's contribution streak and last 26 Sunday-first weeks. Set Token to a
GitHub personal access token. The query uses the authenticated `viewer`; no login
setting is needed. Refresh offers 1 h, 6 h (default), 12 h and 24 h. The token is a required setting: without it Perinkpheral OS shows "Not set up".
English and Russian interface text and settings are included.

## Request and answer

The initial POST goes directly to `https://api.github.com/graphql`:

```graphql
query {
  viewer {
    login
    contributionsCollection(from: "2025-11-17T00:00:00Z") {
      contributionCalendar {
        totalContributions
        weeks {
          contributionDays { date contributionCount contributionLevel }
        }
      }
    }
  }
}
```

The request reuses the removed catalog application's GraphQL path and token
header, with `viewer` in place of `user(login:)`. Perinkpheral OS substitutes
`Authorization: bearer {{token}}` at dispatch. The other headers are
`User-Agent: perinkpheral` and `Content-Type: application/json`. Request bodies
contain UTC date bounds.
Bodies contain no settings or token. No live token is used by the tests.

The current collection starts at UTC midnight 364 days ago and ends at now
(GitHub's default `to`). This includes 365 UTC dates without exceeding one year;
an explicit midnight avoids excluding morning contributions on the oldest day.
The example above is for November 16, 2026. The parser accepts at most 378
date slots, allowing partial calendar weeks and leap years. Days are indexed
by date; missing dates within the span have count 0 and level 0, even if
the answer arrives out of order. A typical
answer with these fields is around 30 KiB compact; the readable synthetic fixture
is about 66 KiB. Raw streaming avoids the complete-document and extracted-list limits.
The removed application's bounded selector follows the nested weeks, while the
SDK validates the entire JSON document. Counts are nonnegative 32-bit integers;
levels NONE, FIRST_QUARTILE, SECOND_QUARTILE, THIRD_QUARTILE and FOURTH_QUARTILE map
to 0 through 4. Missing, duplicate or invalid daily fields, inconsistent empty
levels, duplicate dates, spans exceeding 378 days, GraphQL errors and interrupted streams cannot
replace the last complete calendar.

Schema and scope reference: [GitHub Users](https://docs.github.com/en/graphql/reference/users).
Private and internal contributions depend on the token's permissions and GitHub's
contribution visibility rules. The application uses the dates and counts GitHub
returns, interpreted against the current UTC date, as in
[GitHub contribution graphs](https://docs.github.com/en/account-and-profile/concepts/contributions-on-your-profile).

The streak ends today when today's count is positive, or yesterday while today
is still empty. Older gaps end it. If it reaches the first returned date, a
later POST requests the preceding year with explicit `from` and `to` UTC bounds,
ending at 23:59:59 of the day before that date. Preceding years are fetched
sequentially until a gap or missing date establishes the beginning, never
requesting before GitHub's start on 2008-01-01. A failed answer or server cooldown
pauses continuation until the next refresh. Historical collections are
reduced to a count of older consecutive days; their daily counts never replace
the current grid or daily counts. The request bounds and progress survive
unloading. A later refresh starts again with the current collection. One refresh is one round of
requests at the chosen interval: the current year, then preceding years up to the
number of years the streak spans.

While history is incomplete, the streak shows its known lower bound with a plus
sign, such as `365+`. The plus is part of the number in the same font, and the
font step for long numbers applies to the whole value. Each successful older
year extends that lower bound; once the beginning is known, the exact number
replaces it. Incomplete history remains marked in the cache after failures and
restarts, and the next refresh requests history again.

Today's count, the Sunday-first week's sum, streak, last grid column and month
labels all use UTC. The grid leaves future UTC days empty. Month labels use the
application's translated short month names.

## Persistence and scheduling

`calendar.bin` contains a version, a token fingerprint, the first day, day count,
calendar total, 378 exact daily counts, 378 three-bit levels and an FNV checksum.
It also stores the snapshot's UTC date, older streak count, incomplete flags,
continuation bounds and a replacement calendar. The last complete snapshot stays visible
until a new current calendar succeeds. Each successful current calendar immediately
updates today's count, the week and the grid, including while history is pending.
Connected cached history keeps the streak exact when its beginning is known;
otherwise the known lower bound keeps its plus. Fresh history can revise the
streak without rolling back the current calendar. Failures and restarts retain
the latest published calendar and its known history.
It occupies 3388 bytes, charged as one 4 KiB file block. The checksum rejects a
torn write after a restart. Confirmed incompatible or damaged files are removed
before replacement because overwriting cannot truncate an oversized file.
Failed removals are retried before requests can resume. These caches are fetched again;
a failed read is retried at the next refresh.
Unchanged snapshots cause no file writes. A failed save remains dirty and retryable.

The versioned `pace` KV record stores the request tag and token fingerprint, the
status of the last answer and a server's delay. Token and Refresh remain the only
settings. A token change hides the old account's cached calendar and changes the
request tag, so its outstanding answer is ignored. Fingerprints identify cached
credentials; only the declared secret contains the token itself. A request writes
nothing to the store.

When to ask is Perinkpheral OS's. The manifest declares one refresh poll paced by
the Refresh setting. When it is due the application sends the year's query, then
sequential older-year requests until the streak's beginning is known. The poll is
asked at the pace, at once after the settings are saved, on reconnection and after
a failure (60 seconds, 5 minutes, 15 minutes). The application keeps no pace, alarm
or retry of its own; OK asks for the poll with `poll_run()`. Unknown clock time
defers requests. While the clock is unknown, a cached snapshot is drawn using its
saved UTC date. A foreground timer changes the date-dependent values at UTC
midnight. The one delay the application keeps is the server's: positive Retry-After
and exhausted X-RateLimit-Reset deadlines hold a due refresh back. HTTP 429 and
GraphQL RATE_LIMITED errors use the catalog's standard request reason.
See [GitHub rate limits](https://docs.github.com/en/graphql/overview/rate-limits-and-query-limits-for-the-graphql-api).

With a token and no calendar for it yet the screen shows "Loading", or what became
of the last request: 401, no network, rate limiting. A later failure preserves the
last complete cached screen. A successful empty calendar shows zero streak, today
and week counts and the 26-week grid of empty days. The published token records
success independently of the number of returned days and restores that screen
after a restart. Storage failures use the catalog notice style. A token read
failure asks nothing and does not invalidate the credential fingerprint.

## Pictures and checks

The drawing functions, dimensions and pictures come from the accepted prototype:
88 px flame, display-size streak (stepping through large, medium and text until
the whole value leaves at least 24 px before the details), right-aligned details and 26 columns of 10 px
squares at 14 px pitch. The five contribution levels are filled squares of dithered greys,
lightest for an empty day, as in the github.com contribution graph; with the user's dithering
disabled the greys fall to paper (levels 0, 1) and ink (levels 2 to 4). The flame follows Phosphor's
[fire](https://github.com/phosphor-icons/core/blob/main/assets/regular/fire.svg)
(MIT, copyright Phosphor Icons). The calendar is drawn in code. The commit picture
and the 11-cell menu flame were drawn for this application.

`test/calendar.c` checks hand-calculated dates, streaks, counts and level mappings,
a Sunday week crossing December/January, split and invalid streams, a 365-day
streak, an empty today, persistent caching, token changes, failed saves, refreshes
after failures and server cooldowns. `utc.c` checks UTC midnight, opposite
time zones, a Sunday/month boundary and hand-calculated counts.
`missing_dates.c` checks sparse, unordered dates. `token_read.c` verifies that a
failed token read asks nothing and the next refresh asks.
`storage_read.c` checks recovery in the same instance after a transient cache read
failure: the next refresh restores the calendar and asks.
`cache_recovery.c` checks oversized, short, empty and incompatible caches, exact-size
replacement and restart restoration, refused-removal retry and preservation after
a failed read. `current_boundary.c` models 400 days of morning contributions fetched
at 12:30 UTC, checks midnight bounds across leap years, history continuation and restart.
`history.c` checks continuation, persistence
and lower bounds. `history_depth.c` checks a hand-counted 2194-day streak beyond
five collections and all 6895 days back to 2008-01-01. `incomplete.c` checks
`365+` and `730+`, the whole value's font, failure and restart persistence, and
recovery to exact 368- and 1000-day streaks at the next refresh.
`unknown_clock.c` checks a cached cold boot without time;
`replacement_history.c` checks failed and successful history replacements across
restarts. `fresh_current.c` checks immediate daily counts and grid updates through
November 18, an exact 370-day streak from connected cached history, and lower
bounds when the beginning or intervening dates are unknown.
`long_number.c` checks a hand-counted 1000-day streak and its font size.
`plus.c` checks the 1096-day lower bound, its plus and 24 px gap, further font
steps for wider details, and restart restoration.
`empty.c` checks empty weeks and all-zero days, zero counts and the empty grid,
restart restoration, later failures, token changes and pending history replacements.
Simulator scenarios cover both languages
and fonts, restart restoration, setup, credentials, empty data and network failures.
