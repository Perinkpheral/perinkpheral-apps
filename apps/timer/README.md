# Timer

Countdown from 1 to 180 minutes.

## Controls

- UP and DOWN set the minutes; a long press changes five minutes.
- OK starts or stops the countdown.

## Behaviour

- The countdown continues off screen and keeps the remaining minutes in the header.
- At the end the application posts a notice.
- A device restart resets the countdown.

## Storage failures

- If saved state cannot be read, Timer shows the default duration and blocks changes.
  The saved countdown and its pending notice are not overwritten.
- Reopening the application retries the read. Controls work again after a successful
  restore or after confirming that no compatible state exists.
- A write that reports an error counts only if reading it back confirms the intended
  state. Otherwise the edit stays unacknowledged and can be retried.
