# Pomodoro

Work and breaks in turns.

## Controls

- OK starts or pauses a phase.
- UP stops the cycle.
- DOWN skips a phase.
- A long OK resets the cycle.

## Settings

- Work: 15, 25, 45 or 50 minutes.
- Short break: 5 or 10 minutes.
- Long break: 15, 20 or 30 minutes.
- Rounds before a long break: 2, 3 or 4.

## Behaviour

- Work and breaks continue off screen, with a header status and a notice at each
  phase change.
- Active and paused phases keep the duration set at their start.
- A device restart resets the cycle, paused phases included.

## Storage failures

- If saved state cannot be read, Pomodoro shows a stopped preview and blocks changes.
  The saved phase and pending notice are not overwritten.
- Reopening retries the read. Controls work again after a successful restore or after
  confirming that no compatible state exists.
- A write that reports an error counts only if reading it back confirms the intended
  state. Otherwise the edit stays unacknowledged and can be retried.
