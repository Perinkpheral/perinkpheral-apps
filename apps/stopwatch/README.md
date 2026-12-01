# Stopwatch

## Controls

- OK starts, stops or resumes.
- A long OK resets a stopped stopwatch.

## Behaviour

- The stopwatch continues off screen and shows elapsed hours and minutes in the
  header.
- Uptime measures runs within one boot. A saved wall-clock reference recovers a run
  after a restart when the clock is known.
- A run without a saved wall-clock reference stops on restart and keeps the time of
  earlier runs.

## Storage failures

- If saved state cannot be read, Stopwatch shows zero and blocks controls. The saved
  run is not overwritten.
- Reopening retries the read. Controls work again after a successful restore or after
  confirming that no compatible state exists.
- A write that reports an error counts only if reading it back confirms the intended
  state. Otherwise the edit stays unacknowledged and can be retried.
