# GitHub calendar fixtures

These are authored synthetic answers in the documented
[GitHub GraphQL Users schema](https://docs.github.com/en/graphql/reference/users).
They were constructed offline; no account or live token was contacted.

Each answer contains `data.viewer.login`, `contributionsCollection`,
`contributionCalendar.totalContributions` and Sunday-first `weeks` containing
`contributionDays` with `date`, `contributionCount` and `contributionLevel`.
The 365 dates run from 2025-11-17 through 2026-11-16. The first and last weeks are
partial. Counts 0, 1, 3, 6 and 15 correspond to levels 0, 1, 2, 3 and 4.

The base calendar alternates four authored weekly patterns (Sunday first):

- 0, 1, 3, 6, 15, 1, 0
- 0, 3, 6, 1, 3, 15, 0
- 1, 0, 1, 3, 6, 3, 0
- 0, 6, 15, 3, 1, 6, 1

November 4 is empty. November 5-16 have three contributions each, except Sunday
November 15 with fifteen. On Monday November 16 the streak is 12, today is 03 and
this week is 18. `broken-today.json` changes November 16 to zero: the streak is
11 through yesterday, today is 00 and this week is 15. `long-streak.json` gives
every day one contribution. `previous-streak.json` supplies the preceding
Nov 13-16: Nov 13 is empty, then three days with one contribution.
The two sequential requests produce streak 368, today 01 and this week 02.
`github-incomplete-en-departure` instead returns HTTP 503 for the preceding-year
request: only the 365 current-year days are known, so it shows `365+`, today 01
and this week 02, including after a restart.
The long-streak scenarios match both GraphQL request bodies and verify restart
restoration. `long-number-previous.json` adds 365 consecutive dates from
2024-11-17 through 2025-11-16. `long-number-oldest.json` has an empty 2024-02-20,
then contributions from February 21 through November 16: 9 + 31 + 30 + 31 + 30 +
31 + 31 + 30 + 31 + 16 = 270 days. Together with `long-streak.json` these produce
365 + 365 + 270 = 1000, today 01 and this week 02. The long-number scenario
matches all three request bodies and checks the smaller streak font and restart.
`plus-previous.json` supplies all 366 dates from 2023-11-17 through 2024-11-16,
including February 29. In `github-plus-en-departure`, a fourth request for the
preceding year fails with HTTP 503, leaving 365 + 365 + 366 = `1096+` known days,
today 01 and this week 02. The scenario checks the whole streak's smaller font
and restart restoration; its reference pictures are rendered separately.
UTC scenarios cross Saturday/Sunday while Moscow is already Sunday. At
2026-11-14 23:59:50 UTC the hand-calculated values are streak 10, today 03,
week 21 (Nov 8-14, seven days with three contributions). After UTC midnight
they become streak 11, today 15, week 15 (Sunday Nov 15 starts a new week).

`mocks.json` supplies the base answer to native capability checks. Simulator
scenario files supply each answer or a small authored failure/empty answer.
